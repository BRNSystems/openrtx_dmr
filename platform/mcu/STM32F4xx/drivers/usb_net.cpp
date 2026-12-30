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

extern "C" {
#include "usbd_core.h"
#include "usbd_desc.h"
#include "usbd_ioreq.h"
#include "usbd_req.h"
#include "usbd_usr.h"
#include "usb_dcd.h"
}

#include "core/log.h"
#include "core/memory_profiling.h"
#include "core/ncm.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "interfaces/delays.h"
#include "interfaces/usb_net.h"
#include "stm32f4xx.h"

using namespace miosix;

/*
 * USB network card, on the ST USB device library: CDC Network Control Model
 * (USB CDC NCM subclass 1.0; class requests 6.2, notifications CDC PSTN 6.3
 * and NCM 6.3). The frames are core/ncm.c's and core/netbridge.c's; here the
 * endpoints and a thread moving the blocks. The port is either this, MTP or
 * the serial port, never two of them.
 */

#define NET_IN_EP 0x81    ///< Endpoint 1, as the serial port's data.
#define NET_OUT_EP 0x01
#define NET_EVENT_EP 0x82 ///< Endpoint 2, as the serial port's notification.
#define DATA_PACKET 64
#define EVENT_PACKET 16
#define NOTIFICATION_HEADER 8
#define EVENT_INTERVAL 10   ///< ms between polls of the event endpoint.
#define BCD_DEVICE_NET 0x03 ///< bcdDevice low byte while a network card: 2.03.
#define BUS_BIT_RATE 12000000
#define MAC_DIGITS 12
#define TX_TIMEOUT_MS 500 ///< The PC does not take a block: drop it.
#define POLL_MS 2
#define NET_THREAD_STKSIZE 2048

enum netInterface {
    ITF_CONTROL = 0,
    ITF_DATA = 1,
};

/// Class requests, NCM table 6-2.
enum netRequest {
    REQ_SET_PACKET_FILTER = 0x43,
    REQ_GET_NTB_PARAMETERS = 0x80,
    REQ_GET_NTB_INPUT_SIZE = 0x85,
    REQ_SET_NTB_INPUT_SIZE = 0x86,
};

/// Notifications, NCM table 6-9.
enum netNotification {
    NOTIFY_CONNECTION = 0x00,
    NOTIFY_SPEED = 0x2A,
};

enum netEvent {
    EVENT_UP = 0x01,          ///< The PC opened the data interface.
    EVENT_DOWN = 0x02,        ///< ... or closed it.
    EVENT_IN_DONE = 0x04,     ///< A block to the PC left.
    EVENT_OUT_DONE = 0x08,    ///< A block of the PC came.
    EVENT_NOTIFY_DONE = 0x10, ///< A notification left.
    EVENT_STOP = 0x20,        ///< usbNet_stop().
};

#define EVENT_ABORT (EVENT_UP | EVENT_DOWN | EVENT_STOP)

extern USB_OTG_CORE_HANDLE USB_OTG_dev;
extern USBD_Class_cb_TypeDef USBD_CDC_cb;

// Descriptors: one field group per line
// clang-format off
static uint8_t deviceDesc[USB_SIZ_DEVICE_DESC] = {
    0x12, USB_DEVICE_DESCRIPTOR_TYPE, 0x00, 0x02, // USB 2.0
    0xEF, 0x02, 0x01, USB_OTG_MAX_EP0_SIZE, // Interface associations
    0x83, 0x04, 0x40, 0x57, // VID 0x0483, PID 0x5740, as the serial port
    BCD_DEVICE_NET, 0x02, USBD_IDX_MFC_STR, USBD_IDX_PRODUCT_STR,
    USBD_IDX_SERIAL_STR, 0x01,
};

static uint8_t cfgDesc[] = {
    // Configuration: 94 bytes in all, two interfaces
    0x09, USB_CONFIGURATION_DESCRIPTOR_TYPE, 94, 0x00,
    0x02, 0x01, 0x00, 0xC0, 0x32,
    // Interface association: CDC, NCM
    0x08, 0x0B, ITF_CONTROL, 0x02, 0x02, 0x0D, 0x00, 0x00,
    // Control interface: CDC, NCM
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, ITF_CONTROL, 0x00, 0x01,
    0x02, 0x0D, 0x00, 0x00,
    // CDC header 1.10
    0x05, 0x24, 0x00, 0x10, 0x01,
    // Union
    0x05, 0x24, 0x06, ITF_CONTROL, ITF_DATA,
    // Ethernet: the PC's MAC address is the interface string
    0x0D, 0x24, 0x0F, USBD_IDX_INTERFACE_STR, 0x00, 0x00, 0x00, 0x00,
    LOBYTE(NETCARD_FRAME_MAX), HIBYTE(NETCARD_FRAME_MAX), 0x00, 0x00, 0x00,
    // NCM 1.0, packet filter request
    0x06, 0x24, 0x1A, 0x00, 0x01, 0x01,
    // Interrupt IN, notifications
    0x07, USB_ENDPOINT_DESCRIPTOR_TYPE, NET_EVENT_EP, 0x03, EVENT_PACKET,
    0x00, EVENT_INTERVAL,
    // Data interface, closed
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, ITF_DATA, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x00,
    // Data interface, open
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, ITF_DATA, 0x01, 0x02,
    0x0A, 0x00, 0x01, 0x00,
    // Bulk IN
    0x07, USB_ENDPOINT_DESCRIPTOR_TYPE, NET_IN_EP, 0x02, DATA_PACKET, 0x00,
    0x00,
    // Bulk OUT
    0x07, USB_ENDPOINT_DESCRIPTOR_TYPE, NET_OUT_EP, 0x02, DATA_PACKET, 0x00,
    0x00,
};
// clang-format on

static_assert(sizeof(cfgDesc) == 94, "Total length in the descriptor");

/*
 * Buffers, on the heap while the card is shown.
 */
struct netBuffers {
    uint8_t in[NCM_BLOCK_MAX];                         ///< From the PC.
    uint8_t out[NCM_FRAME_OFFSET + NETCARD_FRAME_MAX]; ///< To the PC.
};

static pthread_t netThread;
static struct netBuffers *buffers;
static volatile uint32_t events;   ///< enum netEvent, set by the interrupt.
static volatile uint32_t outCount; ///< Bytes of the last block of the PC.
static uint8_t dataAlt;            ///< Setting of the data interface.
static uint8_t ep0Buf[NCM_PARAMETER_BYTES];
static uint8_t notification[EVENT_PACKET];
static uint16_t sequence;
static bool connected; ///< The last notification was NOTIFY_CONNECTION.
static char pcMac[MAC_DIGITS + 1];
static bool active;

static bool pending(const uint32_t mask)
{
    return (events & mask) != 0;
}

static void take(const uint32_t mask)
{
    FastInterruptDisableLock dLock;

    events &= ~mask;
}

/*
 * Class callbacks, from the USB interrupt.
 */

static void closeData(USB_OTG_CORE_HANDLE *dev)
{
    if (dataAlt != 0) {
        DCD_EP_Close(dev, NET_IN_EP);
        DCD_EP_Close(dev, NET_OUT_EP);
    }
    dataAlt = 0;
}

static uint8_t netInit(void *pdev, uint8_t cfgidx)
{
    (void)cfgidx;

    dataAlt = 0;
    DCD_EP_Open((USB_OTG_CORE_HANDLE *)pdev, NET_EVENT_EP, EVENT_PACKET,
                USB_OTG_EP_INT);
    events |= EVENT_DOWN;
    return USBD_OK;
}

static uint8_t netDeInit(void *pdev, uint8_t cfgidx)
{
    USB_OTG_CORE_HANDLE *dev = (USB_OTG_CORE_HANDLE *)pdev;
    (void)cfgidx;

    closeData(dev);
    DCD_EP_Close(dev, NET_EVENT_EP);
    events |= EVENT_DOWN;
    return USBD_OK;
}

static uint8_t setInterface(USB_OTG_CORE_HANDLE *dev, USB_SETUP_REQ *req)
{
    const uint8_t alt = LOBYTE(req->wValue);

    if ((LOBYTE(req->wIndex) != ITF_DATA) || (alt > 1)) {
        if (alt == 0)
            return USBD_OK;
        USBD_CtlError(dev, req);
        return USBD_FAIL;
    }

    closeData(dev);
    dataAlt = alt;
    if (alt == 1) {
        DCD_EP_Open(dev, NET_IN_EP, DATA_PACKET, USB_OTG_EP_BULK);
        DCD_EP_Open(dev, NET_OUT_EP, DATA_PACKET, USB_OTG_EP_BULK);
        events = (events & ~EVENT_DOWN) | EVENT_UP;
    } else {
        events = (events & ~EVENT_UP) | EVENT_DOWN;
    }

    return USBD_OK;
}

static uint8_t standardRequest(USB_OTG_CORE_HANDLE *dev, USB_SETUP_REQ *req)
{
    memset(ep0Buf, 0x00, 2);

    switch (req->bRequest) {
        case USB_REQ_SET_INTERFACE:
            return setInterface(dev, req);
        case USB_REQ_GET_INTERFACE:
            ep0Buf[0] = (LOBYTE(req->wIndex) == ITF_DATA) ? dataAlt : 0;
            USBD_CtlSendData(dev, ep0Buf, 1);
            break;
        case USB_REQ_GET_STATUS:
            USBD_CtlSendData(dev, ep0Buf, 2);
            break;
        default:
            break;
    }

    return USBD_OK;
}

static uint16_t atMost(const uint16_t len, const uint16_t max)
{
    return (len < max) ? len : max;
}

static uint8_t netSetup(void *pdev, USB_SETUP_REQ *req)
{
    USB_OTG_CORE_HANDLE *dev = (USB_OTG_CORE_HANDLE *)pdev;

    if ((req->bmRequest & USB_REQ_TYPE_MASK) != USB_REQ_TYPE_CLASS)
        return standardRequest(dev, req);

    switch (req->bRequest) {
        case REQ_SET_PACKET_FILTER:
            break; // The PC filters by itself
        case REQ_GET_NTB_PARAMETERS:
            ncm_parameters(ep0Buf);
            USBD_CtlSendData(dev, ep0Buf,
                             atMost(req->wLength, NCM_PARAMETER_BYTES));
            break;
        case REQ_GET_NTB_INPUT_SIZE:
            memset(ep0Buf, 0x00, 4);
            ep0Buf[0] = LOBYTE(NCM_BLOCK_MAX);
            ep0Buf[1] = HIBYTE(NCM_BLOCK_MAX);
            USBD_CtlSendData(dev, ep0Buf, atMost(req->wLength, 4));
            break;
        case REQ_SET_NTB_INPUT_SIZE:
            // At least 2048 (NCM 6.2.7), more than any block we send
            USBD_CtlPrepareRx(dev, ep0Buf,
                              atMost(req->wLength, sizeof(ep0Buf)));
            break;
        default:
            USBD_CtlError(dev, req);
            return USBD_FAIL;
    }

    return USBD_OK;
}

static uint8_t netDataIn(void *pdev, uint8_t epnum)
{
    (void)pdev;

    events |= ((epnum | 0x80) == NET_IN_EP) ? EVENT_IN_DONE : EVENT_NOTIFY_DONE;
    return USBD_OK;
}

static uint8_t netDataOut(void *pdev, uint8_t epnum)
{
    outCount = ((USB_OTG_CORE_HANDLE *)pdev)->dev.out_ep[epnum].xfer_count;
    events |= EVENT_OUT_DONE;
    return USBD_OK;
}

static uint8_t *netGetCfgDesc(uint8_t speed, uint16_t *length)
{
    (void)speed;

    *length = sizeof(cfgDesc);
    return cfgDesc;
}

static USBD_Class_cb_TypeDef netCb = {
    netInit,    netDeInit, netSetup, nullptr, nullptr,       netDataIn,
    netDataOut, nullptr,   nullptr,  nullptr, netGetCfgDesc,
};

static uint8_t *deviceDescriptor(uint8_t speed, uint16_t *length)
{
    (void)speed;

    *length = sizeof(deviceDesc);
    return deviceDesc;
}

static uint8_t *macString(uint8_t speed, uint16_t *length)
{
    (void)speed;

    USBD_GetString((uint8_t *)pcMac, USBD_StrDesc, length);
    return USBD_StrDesc;
}

static USBD_DEVICE netDesc = {
    deviceDescriptor,
    USBD_USR_LangIDStrDescriptor,
    USBD_USR_ManufacturerStrDescriptor,
    USBD_USR_ProductStrDescriptor,
    USBD_USR_SerialStrDescriptor,
    USBD_USR_ConfigStrDescriptor,
    macString,
};

/*
 * The network thread.
 */

/*
 * Send len bytes on the data endpoint and wait until they left.
 */
static bool send(uint8_t *data, const size_t len)
{
    take(EVENT_IN_DONE);
    DCD_EP_Tx(&USB_OTG_dev, NET_IN_EP, data, len);
    for (int waited = 0; waited < TX_TIMEOUT_MS; waited++) {
        if (pending(EVENT_IN_DONE))
            return true;
        if (pending(EVENT_ABORT))
            return false;
        sleepFor(0, 1);
    }

    DCD_EP_Flush(&USB_OTG_dev, NET_IN_EP);
    return false;
}

static void sendFrame(const size_t len)
{
    const size_t total = ncm_close(buffers->out, len, sequence++);

    // A block of whole packets ends with a zero-length one (NCM 3.2.1)
    if (send(buffers->out, total) && ((total % DATA_PACKET) == 0))
        send(buffers->out, 0);
}

/*
 * Tell the PC that the cable is plugged in: the speed, and once it has that,
 * the connection. Not waited for: Linux reads the notifications only when
 * the interface is brought up, which may be much later.
 */
static void notify(const enum netNotification what)
{
    size_t len = NOTIFICATION_HEADER;

    memset(notification, 0x00, sizeof(notification));
    notification[0] = 0xA1; // To the PC, class, interface
    notification[1] = what;
    notification[4] = ITF_CONTROL;
    if (what == NOTIFY_CONNECTION) {
        notification[2] = 1;
    } else {
        notification[6] = 8;
        for (size_t i = 0; i < 4; i++) {
            notification[8 + i] = (BUS_BIT_RATE >> (8 * i)) & 0xFF;
            notification[12 + i] = notification[8 + i];
        }
        len += 8;
    }

    take(EVENT_NOTIFY_DONE);
    connected = (what == NOTIFY_CONNECTION);
    DCD_EP_Tx(&USB_OTG_dev, NET_EVENT_EP, notification, len);
}

static void receiveBlock(void)
{
    take(EVENT_OUT_DONE);
    DCD_EP_PrepareRx(&USB_OTG_dev, NET_OUT_EP, buffers->in, NCM_BLOCK_MAX);
}

static void handleBlock(void)
{
    uint8_t *answer = buffers->out + NCM_FRAME_OFFSET;
    struct ncmReader reader;
    const uint8_t *frame;
    size_t len;

    ncm_open(&reader, buffers->in, outCount);
    while ((frame = ncm_next(&reader, &len)) != nullptr) {
        const size_t answerLen = netbridge_fromPc(frame, len, answer);
        if (answerLen != 0)
            sendFrame(answerLen);
        if (pending(EVENT_ABORT))
            return;
    }

    receiveBlock();
}

static void *netThreadFunc(void *arg)
{
    bool up = false;
    (void)arg;

    memprof_registerThread("usb net");

    while (pending(EVENT_STOP) == false) {
        if (pending(EVENT_DOWN)) {
            take(EVENT_DOWN);
            up = false;
        }
        if (pending(EVENT_UP)) {
            take(EVENT_UP);
            up = true;
            receiveBlock();
            DCD_EP_Flush(&USB_OTG_dev, NET_EVENT_EP);
            notify(NOTIFY_SPEED);
        }
        if (up && (connected == false) && pending(EVENT_NOTIFY_DONE))
            notify(NOTIFY_CONNECTION);

        if (up && pending(EVENT_OUT_DONE))
            handleBlock();

        // Without a PC the packets for it are lost
        size_t len;
        while (
            (len = netbridge_poll(buffers->out + NCM_FRAME_OFFSET, ::getTick()))
            != 0) {
            if (up && (pending(EVENT_ABORT) == false))
                sendFrame(len);
        }

        if (pending(EVENT_OUT_DONE) == false)
            sleepFor(0, POLL_MS);
    }

    log_write(LOG_LEVEL_INFO, "usbnet", "lowest free stack %u of %u B",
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
 * MAC addresses of both ends, locally administered, from the 96-bit unique
 * ID (RM0090 39.1), so that the PC knows the card again. They differ in the
 * last bit.
 *
 * @param radio: filled with the radio's address.
 */
static void makeMacs(uint8_t *radio)
{
    static const char hex[] = "0123456789ABCDEF";
    const uint8_t *uid = (const uint8_t *)UID_BASE;
    uint32_t hash = 0x811C9DC5; // FNV-1a

    for (size_t i = 0; i < 12; i++)
        hash = (hash ^ uid[i]) * 0x01000193;

    radio[0] = 0x02;
    radio[1] = 0x4F; // "O"
    for (size_t i = 0; i < 4; i++)
        radio[2 + i] = (hash >> (8 * i)) & 0xFF;
    radio[5] |= 0x01;

    for (size_t i = 0; i < NETCARD_MAC_BYTES; i++) {
        const uint8_t byte = radio[i] ^ ((i == 5) ? 0x01 : 0x00);
        pcMac[2 * i] = hex[byte >> 4];
        pcMac[2 * i + 1] = hex[byte & 0x0F];
    }
    pcMac[MAC_DIGITS] = '\0';
}

int usbNet_start(const uint32_t ownId)
{
    uint8_t mac[NETCARD_MAC_BYTES];

    if (active || (USB_OTG_dev.dev.class_cb != &USBD_CDC_cb))
        return -EBUSY;

    buffers = (struct netBuffers *)malloc(sizeof(struct netBuffers));
    if (buffers == nullptr)
        return -ENOMEM;

    makeMacs(mac);
    int ret = netbridge_start(ownId, mac);
    if (ret == 0) {
        events = 0;
        sequence = 0;

        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, NET_THREAD_STKSIZE);
        ret = -pthread_create(&netThread, &attr, netThreadFunc, nullptr);
        pthread_attr_destroy(&attr);
        if (ret != 0)
            netbridge_stop();
    }

    if (ret != 0) {
        free(buffers);
        buffers = nullptr;
        return ret;
    }

    active = true;
    attach(&netDesc, &netCb);
    return 0;
}

void usbNet_stop(void)
{
    if (!active)
        return;

    {
        FastInterruptDisableLock dLock;
        events |= EVENT_STOP;
    }
    pthread_join(netThread, nullptr);
    netbridge_stop();

    // Detached first, so no transfer completes into the freed buffer
    USBD_DeviceDesc[4] = 0x00; // As at boot: the class comes at configuration
    USBD_DeviceDesc[5] = 0x00;
    attach(&USR_desc, &USBD_CDC_cb);

    free(buffers);
    buffers = nullptr;
    active = false;
}

bool usbNet_active(void)
{
    return active;
}
