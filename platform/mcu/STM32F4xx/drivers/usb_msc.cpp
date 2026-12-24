/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include <string.h>
#include <miosix.h>

extern "C" {
#include "usbd_core.h"
#include "usbd_desc.h"
#include "usbd_ioreq.h"
#include "usbd_req.h"
#include "usbd_usr.h"
#include "usb_dcd.h"
}

#include "core/memory_profiling.h"
#include "core/msc.h"
#include "interfaces/delays.h"
#include "interfaces/usb_disk.h"
#include "usb_vcom.h"

using namespace miosix;

/*
 * USB mass storage class on the ST USB device library, Bulk-Only Transport
 * (USB Mass Storage Class Bulk-Only Transport 1.0, 3 and 4: interface
 * class 0x08, subclass 0x06 SCSI transparent, protocol 0x50; class requests
 * 0xFF reset and 0xFE Get Max LUN). The transport and SCSI are in
 * core/msc.c; here the endpoints and a thread moving the data, woken by the
 * USB interrupt. The port is either this or the serial port, never both.
 */

#define MSC_IN_EP 0x81  ///< Endpoint 1, as the serial port's data
#define MSC_OUT_EP 0x01
#define MSC_PACKET 64   ///< Full speed bulk packet.
#define XFER_SIZE 512   ///< Bytes of one transfer, a multiple of a packet.
#define REQ_RESET 0xFF  ///< Bulk-Only Mass Storage Reset.
#define REQ_MAX_LUN 0xFE ///< Get Max LUN.
#define BCD_DEVICE_DISK 0x01 ///< bcdDevice low byte while a disk: 2.01.

/*
 * The deepest path, a WRITE making a chunk directory (msc_dataOut ->
 * fs_mkdir -> directory compact -> SPI), is 1916 B of Cortex-M4 frames,
 * measured with -fstack-usage and the objdump call graph (see
 * docs/progress/m11-littlefs.md). With the thread entry, the saved context
 * (CTXSAVE_ON_STACK, 100 B) and the watermark, about 2 KB; 3 KB leaves half
 * of that again as margin, as for the log thread.
 */
#define DISK_THREAD_STKSIZE 3072

extern USB_OTG_CORE_HANDLE USB_OTG_dev;
extern USBD_Class_cb_TypeDef USBD_CDC_cb;

enum diskEvent {
    EVENT_IN_DONE = 0x01,  ///< A data-in transfer completed.
    EVENT_OUT_DONE = 0x02, ///< A data-out transfer completed.
    EVENT_RESET = 0x04,    ///< Bulk-Only Mass Storage Reset.
    EVENT_STOP = 0x08,     ///< usbDisk_stop().
};

static uint8_t cfgDesc[] = {
    // Configuration
    0x09, USB_CONFIGURATION_DESCRIPTOR_TYPE, 32, 0x00,
    0x01, // One interface
    0x01, 0x00, 0xC0, 0x32,
    // Interface: mass storage, SCSI transparent, Bulk-Only
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, 0x00, 0x00, 0x02, 0x08, 0x06, 0x50,
    0x00,
    // Bulk IN
    0x07, USB_ENDPOINT_DESCRIPTOR_TYPE, MSC_IN_EP, 0x02, MSC_PACKET, 0x00,
    0x00,
    // Bulk OUT
    0x07, USB_ENDPOINT_DESCRIPTOR_TYPE, MSC_OUT_EP, 0x02, MSC_PACKET, 0x00,
    0x00,
};

static pthread_t diskThread;
static Thread *waiting;          ///< The disk thread while it waits.
static volatile uint32_t events; ///< enum diskEvent, set by the interrupt.
static volatile uint32_t outCount; ///< Bytes of the last data-out transfer.
static uint8_t xfer[XFER_SIZE];
static uint8_t maxLun;
static bool active;
static bool ejected;

/*
 * From the USB interrupt: record the event and wake the disk thread. It runs
 * at the next reschedule, as usb_vcom.c's writer does after its 1 ms sleep.
 */
static void post(const uint32_t event)
{
    events |= event;
    if (waiting != nullptr) {
        waiting->IRQwakeup();
        waiting = nullptr;
    }
}

/*
 * Sleep until an event of mask is posted. The transfer events returned are
 * taken; a reset or a stop stays posted for the caller up the loop.
 */
static uint32_t waitFor(const uint32_t mask)
{
    FastInterruptDisableLock dLock;

    while ((events & mask) == 0) {
        waiting = Thread::IRQgetCurrentThread();
        Thread::IRQwait();
        {
            FastInterruptEnableLock eLock(dLock);
            Thread::yield();
        }
    }

    uint32_t got = events & mask;
    events &= ~(got & (EVENT_IN_DONE | EVENT_OUT_DONE));
    return got;
}

static void take(const uint32_t event)
{
    FastInterruptDisableLock dLock;

    events &= ~event;
}

static uint8_t mscInit(void *pdev, uint8_t cfgidx)
{
    (void)cfgidx;

    DCD_EP_Open((USB_OTG_CORE_HANDLE *)pdev, MSC_IN_EP, MSC_PACKET,
                USB_OTG_EP_BULK);
    DCD_EP_Open((USB_OTG_CORE_HANDLE *)pdev, MSC_OUT_EP, MSC_PACKET,
                USB_OTG_EP_BULK);
    post(EVENT_RESET); // A new configuration starts with a CBW
    return USBD_OK;
}

static uint8_t mscDeInit(void *pdev, uint8_t cfgidx)
{
    (void)cfgidx;

    DCD_EP_Close((USB_OTG_CORE_HANDLE *)pdev, MSC_IN_EP);
    DCD_EP_Close((USB_OTG_CORE_HANDLE *)pdev, MSC_OUT_EP);
    return USBD_OK;
}

static uint8_t mscSetup(void *pdev, USB_SETUP_REQ *req)
{
    USB_OTG_CORE_HANDLE *dev = (USB_OTG_CORE_HANDLE *)pdev;

    if ((req->bmRequest & USB_REQ_TYPE_MASK) != USB_REQ_TYPE_CLASS)
        return USBD_OK; // Standard requests, as CLEAR_FEATURE

    switch (req->bRequest) {
        case REQ_MAX_LUN:
            maxLun = 0;
            USBD_CtlSendData(dev, &maxLun, 1);
            break;
        case REQ_RESET:
            DCD_EP_ClrStall(dev, MSC_IN_EP);
            DCD_EP_ClrStall(dev, MSC_OUT_EP);
            post(EVENT_RESET);
            break;
        default:
            USBD_CtlError(dev, req);
            return USBD_FAIL;
    }

    return USBD_OK;
}

static uint8_t mscDataIn(void *pdev, uint8_t epnum)
{
    (void)pdev;
    (void)epnum;

    post(EVENT_IN_DONE);
    return USBD_OK;
}

static uint8_t mscDataOut(void *pdev, uint8_t epnum)
{
    outCount = ((USB_OTG_CORE_HANDLE *)pdev)->dev.out_ep[epnum].xfer_count;
    post(EVENT_OUT_DONE);
    return USBD_OK;
}

static uint8_t *mscGetCfgDesc(uint8_t speed, uint16_t *length)
{
    (void)speed;

    *length = sizeof(cfgDesc);
    return cfgDesc;
}

static USBD_Class_cb_TypeDef mscCb = {
    mscInit,   mscDeInit, mscSetup, nullptr,       nullptr,
    mscDataIn, mscDataOut, nullptr, nullptr, nullptr,
    mscGetCfgDesc,
};

/*
 * Send len bytes from xfer; false when stopped or reset meanwhile.
 */
static bool send(const size_t len)
{
    DCD_EP_Tx(&USB_OTG_dev, MSC_IN_EP, xfer, len);
    return waitFor(EVENT_IN_DONE | EVENT_RESET | EVENT_STOP)
        == EVENT_IN_DONE;
}

static bool receive(const size_t len)
{
    DCD_EP_PrepareRx(&USB_OTG_dev, MSC_OUT_EP, xfer, len);
    return waitFor(EVENT_OUT_DONE | EVENT_RESET | EVENT_STOP)
        == EVENT_OUT_DONE;
}

/*
 * One command: CBW, data, CSW. False when interrupted by a reset or a stop,
 * or after an invalid CBW, which stalls both endpoints until the reset.
 */
static bool transport(void)
{
    if (!receive(MSC_PACKET))
        return false;

    // bmCBWFlags: the PC reads a data phase (checked by msc_command())
    bool hostIn = (xfer[12] & 0x80) != 0;
    if (msc_command(xfer, outCount) < 0) {
        DCD_EP_Stall(&USB_OTG_dev, MSC_IN_EP);
        DCD_EP_Stall(&USB_OTG_dev, MSC_OUT_EP);
        return false;
    }

    size_t last = 0;
    while (msc_phase() == MSC_PHASE_DATA_IN) {
        last = 0;
        while ((last < XFER_SIZE) && (msc_phase() == MSC_PHASE_DATA_IN))
            last += msc_dataIn(&xfer[last], XFER_SIZE - last);
        if ((last > 0) && !send(last))
            return false;
    }

    // A short data-in phase ends with a short packet, or a zero-length one
    if (hostIn && (msc_residue() > 0) && ((last % MSC_PACKET) == 0)
        && !send(0))
        return false;

    while (msc_phase() == MSC_PHASE_DATA_OUT) {
        uint32_t left = msc_dataLeft();
        if (!receive((left < XFER_SIZE) ? left : XFER_SIZE))
            return false;
        msc_dataOut(xfer, outCount);
    }

    msc_status(xfer);
    return send(MSC_CSW_SIZE);
}

/*
 * Commands from each configuration or reset on, until a stop. After an
 * invalid CBW, nothing until the PC resets.
 */
static void *diskThreadFunc(void *arg)
{
    (void)arg;

    memprof_registerThread("disk");

    while ((waitFor(EVENT_RESET | EVENT_STOP) & EVENT_STOP) == 0) {
        take(EVENT_RESET);
        DCD_EP_Flush(&USB_OTG_dev, MSC_IN_EP);
        msc_reset();
        while (transport()) {
            if (msc_ejected())
                ejected = true;
        }
    }

    return nullptr;
}

/*
 * Detach, then come back with another class: the PC sees a new device.
 */
static void attach(USBD_Class_cb_TypeDef *cb, const uint8_t bcdDevice)
{
    DCD_DevDisconnect(&USB_OTG_dev);
    delayMs(50);
    USBD_DeviceDesc[4] = 0x00; // Class in the interface descriptors
    USBD_DeviceDesc[5] = 0x00;
    USBD_DeviceDesc[12] = bcdDevice;
    USBD_Init(&USB_OTG_dev, USB_OTG_FS_CORE_ID, &USR_desc, cb, &USR_cb);
}

int usbDisk_start(const uint32_t sectors)
{
    if (active)
        return -EBUSY;

    int ret = msc_open(sectors);
    if (ret < 0)
        return ret;

    events = 0;
    ejected = false;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, DISK_THREAD_STKSIZE);
    ret = pthread_create(&diskThread, &attr, diskThreadFunc, nullptr);
    pthread_attr_destroy(&attr);
    if (ret != 0) {
        msc_close();
        return -ret;
    }

    active = true;
    attach(&mscCb, BCD_DEVICE_DISK);
    return 0;
}

void usbDisk_stop(void)
{
    if (!active)
        return;

    {
        FastInterruptDisableLock dLock;
        post(EVENT_STOP);
    }
    pthread_join(diskThread, nullptr);
    msc_close();
    active = false;

    attach(&USBD_CDC_cb, 0x00);
}

bool usbDisk_active(void)
{
    return active;
}

bool usbDisk_ejected(void)
{
    return ejected;
}
