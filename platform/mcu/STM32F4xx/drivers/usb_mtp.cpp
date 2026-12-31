/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <miosix.h>
#include "hwconfig.h"

extern "C" {
#include "usbd_core.h"
#include "usbd_desc.h"
#include "usbd_ioreq.h"
#include "usbd_req.h"
#include "usbd_usr.h"
#include "usb_dcd.h"
}

#include "core/fs.h"
#include "core/log.h"
#include "core/memory_profiling.h"
#include "core/mtp.h"
#include "interfaces/delays.h"
#include "interfaces/usb_files.h"
#include "stm32f4xx.h"

using namespace miosix;

/*
 * USB still image class (USB Still Image Capture Device Definition 1.0:
 * interface class 6, subclass 1, protocol 1; bulk IN, bulk OUT and
 * interrupt IN endpoints; class requests 0x64 Cancel, 0x66 Device Reset,
 * 0x67 Get Device Status) carrying MTP, on the ST USB device library. The
 * protocol is in core/mtp.c; here the endpoints and a thread moving the
 * containers, woken by the USB interrupt. The port is either this or the
 * serial port, never both (docs/specs/mtp.md, "USB").
 */

#define MTP_IN_EP 0x81      ///< Endpoint 1, as the serial port's data
#define MTP_OUT_EP 0x01
#define MTP_EVENT_EP 0x82   ///< Endpoint 2, as the serial port's notification
#define EVENT_PACKET 64
#define EVENT_INTERVAL 10   ///< ms between polls of the event endpoint.
#define XFER_SIZE 2048      ///< Bytes of one transfer, a multiple of a packet.
#define BCD_DEVICE_MTP 0x02 ///< bcdDevice low byte while MTP: 2.02.
#define UID_DIGITS 24       ///< Hex digits of the 96-bit unique ID.

enum classRequest {
    REQ_CANCEL = 0x64,
    REQ_EXTENDED_EVENT = 0x65,
    REQ_DEVICE_RESET = 0x66,
    REQ_DEVICE_STATUS = 0x67,
};

enum stillImageCode {
    CANCEL_CODE = 0x4001, ///< Cancel request data: the cancellation code.
    STATUS_OK = 0x2001,   ///< MTP response OK.
    STATUS_BUSY = 0x2019, ///< MTP response Device Busy.
};

/*
 * The deepest path, 2092 B, is a rename (mtp_command -> moveTo -> fs_rename
 * -> littlefs deorphan, directory compact -> SPI), measured with
 * -fstack-usage and the objdump call graph (docs/progress/mtp.md). With the
 * saved context (CTXSAVE_ON_STACK, 100 B), an exception frame and the
 * watermark, 3 KB leaves about 800 B of margin.
 */
#define MTP_THREAD_STKSIZE 3072

extern USB_OTG_CORE_HANDLE USB_OTG_dev;
extern USBD_Class_cb_TypeDef USBD_CDC_cb;

enum mtpEvent {
    EVENT_IN_DONE = 0x01,  ///< A data-in transfer completed.
    EVENT_OUT_DONE = 0x02, ///< A data-out transfer completed.
    EVENT_RESET = 0x04,    ///< New configuration or Device Reset.
    EVENT_STOP = 0x08,     ///< usbFiles_stop().
    EVENT_CANCEL = 0x10,   ///< Cancel request.
};

#define EVENT_ABORT (EVENT_RESET | EVENT_STOP | EVENT_CANCEL)

// Descriptors: one field group per line
// clang-format off
static uint8_t deviceDesc[USB_SIZ_DEVICE_DESC] = {
    0x12, USB_DEVICE_DESCRIPTOR_TYPE, 0x00, 0x02, // USB 2.0
    0x00, 0x00, 0x00, USB_OTG_MAX_EP0_SIZE, // Class in the interface
    0x83, 0x04, 0x40, 0x57, // VID 0x0483, PID 0x5740, as the serial port
    BCD_DEVICE_MTP, 0x02, USBD_IDX_MFC_STR, USBD_IDX_PRODUCT_STR,
    USBD_IDX_SERIAL_STR, 0x01,
};

static uint8_t cfgDesc[] = {
    // Configuration
    0x09, USB_CONFIGURATION_DESCRIPTOR_TYPE, 39, 0x00, // 39 bytes in all
    0x01, // One interface
    0x01, 0x00, 0xC0, 0x32,
    // Interface: still image, MTP
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, 0x00, 0x00, 0x03, 0x06, 0x01, 0x01,
    USBD_IDX_INTERFACE_STR,
    // Bulk IN
    0x07, USB_ENDPOINT_DESCRIPTOR_TYPE, MTP_IN_EP, 0x02, MTP_PACKET, 0x00,
    0x00,
    // Bulk OUT
    0x07, USB_ENDPOINT_DESCRIPTOR_TYPE, MTP_OUT_EP, 0x02, MTP_PACKET, 0x00,
    0x00,
    // Interrupt IN, events
    0x07, USB_ENDPOINT_DESCRIPTOR_TYPE, MTP_EVENT_EP, 0x03, EVENT_PACKET,
    0x00, EVENT_INTERVAL,
};
// clang-format on

static pthread_t mtpThread;
static Thread *waiting;            ///< The MTP thread while it waits.
static volatile uint32_t events;   ///< enum mtpEvent, set by the interrupt.
static volatile uint32_t outCount; ///< Bytes of the last data-out transfer.
static volatile bool busy;         ///< A cancel is being handled.
static bool closed;                ///< The PC closed its session.
static uint8_t *xfer;              ///< XFER_SIZE bytes, while shown.
static uint8_t ep0Buf[6];          ///< Class request data.
static char serial[UID_DIGITS + 1];
static bool active;

/*
 * From the USB interrupt: record the event and wake the MTP thread. It runs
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
 * taken; the others stay posted for the caller up the loop.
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

/*
 * Class callbacks, from the USB interrupt.
 */

static uint8_t mtpInit(void *pdev, uint8_t cfgidx)
{
    USB_OTG_CORE_HANDLE *dev = (USB_OTG_CORE_HANDLE *)pdev;
    (void)cfgidx;

    DCD_EP_Open(dev, MTP_IN_EP, MTP_PACKET, USB_OTG_EP_BULK);
    DCD_EP_Open(dev, MTP_OUT_EP, MTP_PACKET, USB_OTG_EP_BULK);
    DCD_EP_Open(dev, MTP_EVENT_EP, EVENT_PACKET, USB_OTG_EP_INT);
    post(EVENT_RESET); // A new configuration starts without a session
    return USBD_OK;
}

static uint8_t mtpDeInit(void *pdev, uint8_t cfgidx)
{
    USB_OTG_CORE_HANDLE *dev = (USB_OTG_CORE_HANDLE *)pdev;
    (void)cfgidx;

    DCD_EP_Close(dev, MTP_IN_EP);
    DCD_EP_Close(dev, MTP_OUT_EP);
    DCD_EP_Close(dev, MTP_EVENT_EP);
    return USBD_OK;
}

/*
 * Standard requests to the interface: one alternate setting, no status.
 */
static void standardRequest(USB_OTG_CORE_HANDLE *dev, USB_SETUP_REQ *req)
{
    static uint8_t zeros[2];

    if (req->bRequest == USB_REQ_GET_INTERFACE)
        USBD_CtlSendData(dev, zeros, 1);
    else if (req->bRequest == USB_REQ_GET_STATUS)
        USBD_CtlSendData(dev, zeros, 2);
}

static uint8_t mtpSetup(void *pdev, USB_SETUP_REQ *req)
{
    USB_OTG_CORE_HANDLE *dev = (USB_OTG_CORE_HANDLE *)pdev;
    static uint8_t status[4];

    if ((req->bmRequest & USB_REQ_TYPE_MASK) != USB_REQ_TYPE_CLASS) {
        standardRequest(dev, req);
        return USBD_OK;
    }

    switch (req->bRequest) {
        case REQ_CANCEL:
            USBD_CtlPrepareRx(dev, ep0Buf, sizeof(ep0Buf));
            break;
        case REQ_DEVICE_RESET:
            post(EVENT_RESET);
            break;
        case REQ_DEVICE_STATUS: {
            const uint16_t code = busy ? STATUS_BUSY : STATUS_OK;
            status[0] = sizeof(status);
            status[1] = 0;
            status[2] = code & 0xFF;
            status[3] = code >> 8;
            USBD_CtlSendData(dev, status, sizeof(status));
            break;
        }
        default: // Get Extended Event Data: not supported
            USBD_CtlError(dev, req);
            return USBD_FAIL;
    }

    return USBD_OK;
}

static uint8_t mtpEp0RxReady(void *pdev)
{
    (void)pdev;

    // Cancel request data: the cancellation code, then the transaction ID
    if ((ep0Buf[0] | (ep0Buf[1] << 8)) == CANCEL_CODE) {
        busy = true;
        post(EVENT_CANCEL);
    }

    return USBD_OK;
}

static uint8_t mtpDataIn(void *pdev, uint8_t epnum)
{
    (void)pdev;

    if ((epnum | 0x80) == MTP_IN_EP)
        post(EVENT_IN_DONE);
    return USBD_OK;
}

static uint8_t mtpDataOut(void *pdev, uint8_t epnum)
{
    outCount = ((USB_OTG_CORE_HANDLE *)pdev)->dev.out_ep[epnum].xfer_count;
    post(EVENT_OUT_DONE);
    return USBD_OK;
}

static uint8_t *mtpGetCfgDesc(uint8_t speed, uint16_t *length)
{
    (void)speed;

    *length = sizeof(cfgDesc);
    return cfgDesc;
}

static USBD_Class_cb_TypeDef mtpCb = {
    mtpInit,    mtpDeInit, mtpSetup, nullptr, mtpEp0RxReady, mtpDataIn,
    mtpDataOut, nullptr,   nullptr,  nullptr, mtpGetCfgDesc,
};

/*
 * Device and string descriptors while MTP.
 */

static uint8_t *deviceDescriptor(uint8_t speed, uint16_t *length)
{
    (void)speed;

    *length = sizeof(deviceDesc);
    return deviceDesc;
}

static uint8_t *stringDescriptor(const char *text, uint16_t *length)
{
    USBD_GetString((uint8_t *)text, USBD_StrDesc, length);
    return USBD_StrDesc;
}

static uint8_t *manufacturerString(uint8_t speed, uint16_t *length)
{
    (void)speed;
    return stringDescriptor("OpenRTX", length);
}

static uint8_t *productString(uint8_t speed, uint16_t *length)
{
    (void)speed;
    return stringDescriptor(CONFIG_USB_PRODUCT, length);
}

static uint8_t *serialString(uint8_t speed, uint16_t *length)
{
    (void)speed;
    return stringDescriptor(serial, length);
}

static uint8_t *configString(uint8_t speed, uint16_t *length)
{
    (void)speed;
    return stringDescriptor("MTP", length);
}

static USBD_DEVICE mtpDesc = {
    deviceDescriptor,   USBD_USR_LangIDStrDescriptor,
    manufacturerString, productString,
    serialString,       configString,
    configString,
};

/*
 * The MTP thread.
 */

/*
 * Send len bytes from xfer.
 *
 * @return 0, or the events that stopped the transfer.
 */
static uint32_t send(const size_t len)
{
    DCD_EP_Tx(&USB_OTG_dev, MTP_IN_EP, xfer, len);
    return waitFor(EVENT_IN_DONE | EVENT_ABORT) & EVENT_ABORT;
}

static uint32_t receive(const size_t len)
{
    DCD_EP_PrepareRx(&USB_OTG_dev, MTP_OUT_EP, xfer, len);
    return waitFor(EVENT_OUT_DONE | EVENT_ABORT) & EVENT_ABORT;
}

static uint32_t dataIn(void)
{
    size_t last = 0;
    uint32_t stop = 0;

    while ((stop == 0) && (mtp_phase() == MTP_PHASE_DATA_IN)) {
        last = mtp_dataIn(xfer, XFER_SIZE);
        stop = send(last);
    }

    // A container of whole packets ends with a zero-length one
    if ((stop == 0) && ((last % MTP_PACKET) == 0))
        stop = send(0);

    return stop;
}

static uint32_t dataOut(void)
{
    uint32_t stop = 0;

    while ((stop == 0) && (mtp_phase() == MTP_PHASE_DATA_OUT)) {
        uint32_t want = mtp_dataLeft();
        if (want > XFER_SIZE)
            want = XFER_SIZE;

        stop = receive(want);
        if (stop != 0)
            break;

        mtp_dataOut(xfer, outCount);
        if ((mtp_phase() == MTP_PHASE_DATA_OUT) && (outCount < want))
            mtp_dataOutEnd();
    }

    return stop;
}

/*
 * One transaction: command, data, response.
 *
 * @return 0, or the events that interrupted it.
 */
static uint32_t transaction(void)
{
    uint32_t stop = receive(MTP_PACKET);
    if (stop != 0)
        return stop;

    // A zero-length packet after a data phase, or junk: wait for the next
    const bool hadSession = mtp_sessionOpen();
    if (mtp_command(xfer, outCount) < 0)
        return 0;

    if (mtp_phase() == MTP_PHASE_DATA_IN)
        stop = dataIn();
    else if (mtp_phase() == MTP_PHASE_DATA_OUT)
        stop = dataOut();
    if (stop != 0)
        return stop;

    if (hadSession && !mtp_sessionOpen())
        closed = true;

    return send(mtp_response(xfer));
}

static void *mtpThreadFunc(void *arg)
{
    (void)arg;

    memprof_registerThread("mtp");

    // Nothing moves before the PC configures the device
    uint32_t stop = waitFor(EVENT_RESET | EVENT_STOP);
    while ((stop & EVENT_STOP) == 0) {
        if ((stop & EVENT_RESET) != 0) {
            take(EVENT_RESET | EVENT_CANCEL);
            if (mtp_sessionOpen())
                closed = true;
            mtp_reset();
        } else if ((stop & EVENT_CANCEL) != 0) {
            take(EVENT_CANCEL);
            mtp_cancel();
        }
        DCD_EP_Flush(&USB_OTG_dev, MTP_IN_EP);
        busy = false;

        do {
            stop = transaction();
        } while (stop == 0);
    }

    // Here, not in the UI thread: removing an upload goes deep in littlefs
    mtp_close();

    // Its stack is freed at the join: the log keeps the measurement
    log_write(LOG_LEVEL_INFO, "mtp", "lowest free stack %u of %u B",
              getAbsoluteFreeStack(), getStackSize());
    memprof_finishThread();
    return nullptr;
}

/*
 * Detach, then come back with another class: the PC sees a new device.
 */
static void attach(USBD_DEVICE *desc, USBD_Class_cb_TypeDef *cb)
{
    DCD_DevDisconnect(&USB_OTG_dev);
    delayMs(50);
    USBD_Init(&USB_OTG_dev, USB_OTG_FS_CORE_ID, desc, cb, &USR_cb);
}

/*
 * The serial number: the 96-bit unique ID (RM0090 39.1, at UID_BASE) in
 * hexadecimal.
 */
static void readSerial(void)
{
    static const char hex[] = "0123456789ABCDEF";
    const uint32_t *uid = (const uint32_t *)UID_BASE;

    for (size_t i = 0; i < UID_DIGITS; i++) {
        uint32_t word = uid[i / 8];
        serial[i] = hex[(word >> (28 - 4 * (i % 8))) & 0xF];
    }
    serial[UID_DIGITS] = '\0';
}

int usbFiles_start(void)
{
    if (active)
        return -EBUSY;
    if (!fs_isMounted())
        return -ENODEV;

    readSerial();
    xfer = (uint8_t *)malloc(XFER_SIZE);
    if (xfer == nullptr)
        return -ENOMEM;

    int ret = mtp_open(serial);
    if (ret < 0) {
        free(xfer);
        xfer = nullptr;
        return ret;
    }

    events = 0;
    busy = false;
    closed = false;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, MTP_THREAD_STKSIZE);
    ret = pthread_create(&mtpThread, &attr, mtpThreadFunc, nullptr);
    pthread_attr_destroy(&attr);
    if (ret != 0) {
        mtp_close();
        free(xfer);
        xfer = nullptr;
        return -ret;
    }

    active = true;
    attach(&mtpDesc, &mtpCb);
    return 0;
}

void usbFiles_stop(void)
{
    if (!active)
        return;

    {
        FastInterruptDisableLock dLock;
        post(EVENT_STOP);
    }
    pthread_join(mtpThread, nullptr);

    // Detached first, so no transfer completes into the freed buffer
    USBD_DeviceDesc[4] = 0x00; // As at boot: the class comes at configuration
    USBD_DeviceDesc[5] = 0x00;
    attach(&USR_desc, &USBD_CDC_cb);

    free(xfer);
    xfer = nullptr;
    active = false;
}

bool usbFiles_active(void)
{
    return active;
}

bool usbFiles_closed(void)
{
    return closed;
}
