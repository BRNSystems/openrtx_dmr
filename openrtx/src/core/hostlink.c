/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/converter.h"
#include "core/dmr_call.h"
#include "core/hostlink.h"
#include "core/trace.h"
#include "core/hostlink_foxhunt.h"
#include "core/hostlink_cps.h"
#include "core/hostlink_fs.h"
#include "core/hostlink_m17.h"
#include "core/hostlink_log.h"
#include "core/hostlink_nvm.h"
#include "core/hostlink_scope.h"
#include "core/hostlink_scan.h"
#include "core/hostlink_shift.h"
#include "core/hostlink_config.h"
#include "core/hostlink_kiss.h"
#include "core/hotspot.h"
#include "core/hostlink_ook.h"
#include "core/hostlink_sonde.h"
#ifdef CONFIG_FILE_TRANSFER
#include "core/hostlink_net.h"
#include "core/hostlink_xfer.h"
#endif
#ifdef CONFIG_VOICE_RECORDER
#include "core/hostlink_recorder.h"
#include "core/recorder.h"
#endif
#ifdef CONFIG_SCRIPT
#include "core/hostlink_script.h"
#include "core/script_run.h"
#endif
#include "core/slip.h"
#include "core/fs.h"
#include "core/sstv_image.h"
#include "core/crc.h"
#include "core/dualwatch.h"
#include "core/callsign_id.h"
#include "core/channel_save.h"
#include "core/cps.h"
#include "core/cps_edit.h"
#include "core/event.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/memory_profiling.h"
#include "core/mesh.h"
#include "core/rssi.h"
#include "core/scan.h"
#include "interfaces/cps_io.h"
#include "core/selcall.h"
#include "core/state.h"
#include "core/threads.h"
#include "core/ui.h"
#include "core/utils.h"
#include "protocols/data/cw.h"
#include "protocols/data/pocsag.h"
#include "protocols/data/aprs.h"
#include "protocols/data/rtty_sms.h"
#include "protocols/data/dtmf.h"
#include "rtx/rtx.h"
#ifdef CONFIG_SSTV_RX
#include "rtx/sstv_rx.h"
#endif
#ifdef CONFIG_SSTV_SAVE
#include "core/sstv_save.h"
#endif
#include "interfaces/delays.h"
#include "interfaces/chip_modem.h"
#include "interfaces/platform.h"
#include "core/net_guard.h"
#include "core/net_air.h"
#include "core/gateway.h"
#include "core/msg_crypt.h"
#include "core/parrot.h"
#include "core/relay_tx.h"
#include "core/net_hostlink.h"
#include "core/net_services.h"
#include "core/netbridge.h"
#include "drivers/usb_vcom.h"
#include <stdio.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

// Raw bursts are queued in the payload of a packet
#if (HOSTLINK_MAX_BURSTS * DMR_DATA_BLOCK_BYTES) > DMR_DATA_MTU
#error HOSTLINK_MAX_BURSTS does not fit in a DMR data packet
#endif

#ifndef CONFIG_FLASH_FS
#define THREAD_STKSIZE 3072
#else
// A CSV import through the web page reaches 3820 B (scripts/stack_depth.py)
#define THREAD_STKSIZE 4608
#endif
#define READ_CHUNK 64  ///< Bytes read from the port at a time.
#define POLL_BUSY_MS 1 ///< Sleep while bytes arrive.
#define POLL_IDLE_MS 5
#define MESSAGE_POLL_MS 100
#define SCAN_POLL_MS 100
#define RX_PACKETS 2           ///< Received DMR packets queued for the PC.
#define SPY_FRAMES 24          ///< Spied frames queued: eight voice bursts.
#define AUDIO_RX_FRAMES 4      ///< Received audio queued for the PC.
#define AUDIO_TX_FRAMES 6      ///< PC audio queued for the encoder.
#define SCREEN_PERIOD_MS 100   ///< Screen mirror: at most 10 updates a second.
#define SCREEN_PAYLOAD_MAX 480 ///< Pixel bytes of a screen event.
#define SCREEN_HEADER_BYTES 8
#define RUN_MAX 255
#define RESPONSE_MAX (HOSTLINK_FRAME_MAX + 32)
#define CRC_BYTES 2
#define HEADER_BYTES 2          ///< Type and sequence number.
#define KEYS_ACTIVE_MS 10000    ///< Keys of the PC count as recent.
#define BOOTLOADER_DELAY_MS 100 ///< The response leaves before the restart.
#define REFUSAL_BYTES 64 ///< An answer to a ping, the longest one.
/**
 * For functions with large local variables: inlined, those would take their
 * room in hostlinkThread() below every other command too.
 */
#define OWN_FRAME __attribute__((noinline))

#define SMS_HEADER 5             ///< Transport and number, before the text.

#define STACKS_MAX 16           ///< Threads in a stack report, 256 bytes.

#define STACK_NAME_BYTES 8      ///< Thread name in a stack report.
#define SSTV_MODE_BYTES 8       ///< Mode name in the SSTV status.

/**
 * One frame of audio of the PC.
 */
struct audioFrame {
    int16_t pcm[HOSTLINK_AUDIO_SAMPLES];
};

/**
 * A queue between the PC and another thread. Its items are on the heap, and
 * only while the PC wants them: see setQueues().
 */
struct pcQueue {
    void *items;   ///< NULL: not wanted, nothing is queued.
    uint8_t rd;    ///< Oldest item.
    uint8_t count; ///< Items waiting.
};

/*
 * Buffers of the link. The rtx, codec and host link threads share the
 * queues, under the mutex.
 */
struct hostlinkBuffers {
    struct dmrDataPacket txPkt; ///< From the PC, to send.
    struct pcQueue rxPkt;       ///< Received, struct dmrDataPacket.
    struct pcQueue spy;         ///< Spied, struct hostlinkSpy.
    struct pcQueue audioRx;     ///< Received, struct audioFrame.
    struct pcQueue audioTx;     ///< Of the PC, struct audioFrame.
    struct pcQueue rowCrc;      ///< Of the screen rows last sent, uint16_t.
    uint8_t rxFrame[HOSTLINK_FRAME_MAX];             ///< Frame from the PC.
    uint8_t frame[RESPONSE_MAX];                     ///< Frame to the PC.
    uint8_t encoded[SLIP_ENCODED_MAX(RESPONSE_MAX)]; ///< Frame, encoded.
    struct slipDecoder slip;
    bool screenAll;  ///< Send every row, changed or not.
    int8_t txResult; ///< Result of the PC's packet.
    bool txPending;  ///< txPkt waits for the rtx thread.
    bool txRaw;      ///< txPkt holds burst payloads.
    bool txDone;     ///< txResult waits for the PC.
};

#ifdef CONFIG_VOICE_RECORDER
static uint32_t recorderChanges; ///< recorder_changes() of the last event.
#endif
/*
 * Static rather than on the heap: used for as long as the firmware
 * runs anyway, and on STM32F4 .bss is the core-coupled RAM, which no DMA
 * reads (USB FS and the NVM SPI are not DMA driven), leaving the heap to
 * buffers that come and go, such as Codec2's.
 */
static struct hostlinkBuffers buffers;
static struct hostlinkBuffers *hl; ///< &buffers once started, else NULL.
#ifdef _MIOSIX
THREAD_MEMORY(threadMemory, THREAD_STKSIZE);
#endif
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t thread;
static volatile uint8_t eventMask;
static uint32_t messageGeneration;
static uint8_t dualGeneration; ///< Dual watch changes already sent.
static long long lastMessagePoll;
#if defined(CONFIG_SSTV_RX) && defined(CONFIG_PIX_FMT_RGB565)
static uint16_t sstvPictures; ///< SSTV pictures already announced.
static bool sstvReceiving;    ///< SSTV picture announced, its end not yet.
#endif
static long long lastScanPoll;
static long long lastScreen;
static volatile bool screenDirty;
static volatile bool pttOn;
static volatile long long keysUntil; ///< Keys of the PC are recent until then.
static volatile long long pttUntil; ///< PTT released at this tick.
static bool bootloaderRequested;    ///< Host link thread only.
#ifdef CONFIG_CHIP_MODEM
static uint8_t c6000Last[HOSTLINK_C6000_STATUS_BYTES]; ///< Last event sent.
static long long lastC6000Poll;
#endif

/*
 * The port of the PC: serial, or UDP while the radio is a network card. By
 * radio a program is served next to the serial port, which goes first: its
 * bytes are taken only while no frame is coming in there.
 */
#ifdef CONFIG_NET_SERVICES
static bool answersAir; ///< The bytes handled now came by radio.
static bool airInFrame; ///< A frame that came by radio is not complete.

static ssize_t airRead(void *buf, const size_t len)
{
    if (hl->slip.len == 0)
        airInFrame = false;
    else if (airInFrame == false)
        return 0;

    const ssize_t n = netHostlink_read(buf, len);
    answersAir = (n > 0);
    airInFrame = airInFrame || (n > 0);
    return n;
}
#endif

static ssize_t portWrite(const void *buf, const size_t len)
{
#ifdef CONFIG_NET_SERVICES
    if (answersAir) {
        // Lost is lost: the events of the serial port go on
        netHostlink_write(buf, len);
        return len;
    }
#endif
#if defined(CONFIG_USB_NET) || defined(CONFIG_NET_SERVICES)
    if (netbridge_active())
        return netHostlink_write(buf, len);
#endif
    return vcom_writeBlock(buf, len);
}

static ssize_t portRead(void *buf, const size_t len)
{
#if defined(CONFIG_USB_NET) || defined(CONFIG_NET_SERVICES)
    if (netbridge_active())
        return netHostlink_read(buf, len);
#endif
    const ssize_t n = vcom_readBlock(buf, len);
#ifdef CONFIG_NET_SERVICES
    if ((n <= 0) && netHostlink_active(true))
        return airRead(buf, len);
    if ((n > 0) && airInFrame) {
        slip_initDecoder(&hl->slip, hl->rxFrame, sizeof(hl->rxFrame));
        airInFrame = false;
    }
#endif
    return n;
}

/*
 * Write a frame of len bytes, in hl->frame, adding its CRC. One write for
 * the whole frame: debug text from printf, which shares the port, falls
 * between frames, never inside one. A failed write means no one reads the
 * port: the events stop.
 */
static bool writeFrame(size_t len)
{
    uint16_t crc = crc_ccitt(hl->frame, len);
    hl->frame[len++] = crc >> 8;
    hl->frame[len++] = crc & 0xFF;

    size_t encodedLen = slip_encode(hl->frame, len, hl->encoded);
    bool ok = portWrite(hl->encoded, encodedLen) >= 0;
    if (ok == false) {
        eventMask = 0;
        hostlink_scopeEventsOff();
        hostlink_foxEventsOff();
        hostlink_logEventsOff();
        hostlink_kissEventsOff();
#ifdef CONFIG_HOTSPOT
        hotspot_stop();
#endif
    }

    return ok;
}

int8_t hostlink_status(const int result)
{
    int8_t status;

    switch (-result) {
        case 0:
            status = HOSTLINK_OK;
            break;
        case EPERM:
            status = -HOSTLINK_EPERM;
            break;
        case ENOENT:
            status = -HOSTLINK_ENOENT;
            break;
        case EAGAIN:
            status = -HOSTLINK_EAGAIN;
            break;
        case ENOMEM:
            status = -HOSTLINK_ENOMEM;
            break;
        case EACCES:
            status = -HOSTLINK_EACCES;
            break;
        case EBUSY:
            status = -HOSTLINK_EBUSY;
            break;
        case EINVAL:
            status = -HOSTLINK_EINVAL;
            break;
        case ERANGE:
            status = -HOSTLINK_ERANGE;
            break;
        case ENOTSUP:
            status = -HOSTLINK_ENOTSUP;
            break;
        case ETIMEDOUT:
            status = -HOSTLINK_ETIMEDOUT;
            break;
        case ECANCELED:
            status = -HOSTLINK_ECANCELED;
            break;
#ifdef CONFIG_FLASH_FS
        case EBADF:
            status = -HOSTLINK_EBADF;
            break;
        case EEXIST:
            status = -HOSTLINK_EEXIST;
            break;
        case ENODEV:
            status = -HOSTLINK_ENODEV;
            break;
        case ENOTDIR:
            status = -HOSTLINK_ENOTDIR;
            break;
        case EISDIR:
            status = -HOSTLINK_EISDIR;
            break;
        case EFBIG:
            status = -HOSTLINK_EFBIG;
            break;
        case ENOSPC:
            status = -HOSTLINK_ENOSPC;
            break;
        case ENAMETOOLONG:
            status = -HOSTLINK_ENAMETOOLONG;
            break;
        case ENOTEMPTY:
            status = -HOSTLINK_ENOTEMPTY;
            break;
        case EBADMSG:
            status = -HOSTLINK_EBADMSG;
            break;
        case EMSGSIZE:
            status = -HOSTLINK_EMSGSIZE;
            break;
#endif
#ifdef CONFIG_NET_CLIENTS
        case EDESTADDRREQ:
            status = -HOSTLINK_EDESTADDRREQ;
            break;
        case EADDRNOTAVAIL:
            status = -HOSTLINK_EADDRNOTAVAIL;
            break;
        case ENETDOWN:
            status = -HOSTLINK_ENETDOWN;
            break;
        case ECONNRESET:
            status = -HOSTLINK_ECONNRESET;
            break;
        case ENOTCONN:
            status = -HOSTLINK_ENOTCONN;
            break;
        case ECONNREFUSED:
            status = -HOSTLINK_ECONNREFUSED;
            break;
        case EHOSTUNREACH:
            status = -HOSTLINK_EHOSTUNREACH;
            break;
#endif
        default:
            status = -HOSTLINK_EIO;
            break;
    }

    return status;
}

/*
 * Start an event frame: returns where its payload goes.
 */
static uint8_t *startEvent(const uint8_t type)
{
    hl->frame[0] = type;
    hl->frame[1] = 0;
    return hl->frame + HEADER_BYTES;
}

/*
 * The channel being changed, under the state mutex: the UI then pushes it to
 * the rtx thread.
 */
static void channelChanged(void)
{
    pthread_mutex_unlock(&state_mutex);
    ui_pushEvent(EVENT_HOST, 0);
}

/*
 * state_txAllowed(), under the mutex it needs.
 */
static bool sendingAllowed(void)
{
    pthread_mutex_lock(&state_mutex);
    const bool allowed = state_txAllowed();
    pthread_mutex_unlock(&state_mutex);

    return allowed;
}

int hostlink_uiRequest(const uint8_t request, const uint32_t freq)
{
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
    if (state.hostRequest != HOST_REQUEST_NONE) {
        pthread_mutex_unlock(&state_mutex);
        return -EBUSY;
    }

    state.hostRequest = request;
    state.hostRequestFreq = freq;
    channelChanged();
    return 0;
#else
    (void)request;
    (void)freq;
    pthread_mutex_unlock(&state_mutex);
    return -ENOTSUP;
#endif
}

bool hostlink_freqOk(const uint32_t freq)
{
    const hwInfo_t *hw = platform_getHwInfo();
    uint32_t mhz = freq / 1000000;
    bool vhf = hw->vhf_band && (mhz >= hw->vhf_minFreq)
            && (mhz < hw->vhf_maxFreq);
    bool uhf = hw->uhf_band && (mhz >= hw->uhf_minFreq)
            && (mhz < hw->uhf_maxFreq);

    return vhf || uhf;
}

static bool modeOk(const uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
#ifdef CONFIG_M17
        case OPMODE_M17:
#endif
#ifdef CONFIG_DMR
        case OPMODE_DMR:
        case OPMODE_DMR2:
#endif
#ifdef CONFIG_YSF
        case OPMODE_YSF:
#endif
#ifdef CONFIG_NXDN
        case OPMODE_NXDN:
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
#endif
#ifdef CONFIG_P25
        case OPMODE_P25:
#endif
#ifdef CONFIG_RTTY
        case OPMODE_RTTY:
#endif
#ifdef CONFIG_POCSAG
        case OPMODE_POCSAG:
#endif
#ifdef CONFIG_OOK
        case OPMODE_OOK:
#endif
#ifdef CONFIG_APRS
        case OPMODE_APRS:
#endif
#ifdef CONFIG_CW
        case OPMODE_CW:
#endif
#ifdef CONFIG_SSTV
        case OPMODE_SSTV:
#endif
#ifdef CONFIG_SONDE
        case OPMODE_SONDE:
#endif
            return true;
        default:
            return false;
    }
}

static int cmdPing(uint8_t *resp, size_t *respLen)
{
    const hwInfo_t *hw = platform_getHwInfo();

    resp[0] = HOSTLINK_VERSION;
    putLe16(resp + 1, HOSTLINK_FRAME_MAX - HEADER_BYTES - CRC_BYTES);
    memset(resp + 3, 0x00, sizeof(hw->name));
    memcpy(resp + 3, hw->name, strnlen(hw->name, sizeof(hw->name)));
    *respLen = 3 + sizeof(hw->name);
    return 0;
}

static int OWN_FRAME cmdStatus(uint8_t *resp, size_t *respLen)
{
    rtxStatus_t st = rtx_getCurrentStatus();
    rssi_t rssi = rtx_getRssi();
    size_t n = 0;

    resp[n++] = st.opMode;
    resp[n++] = st.opStatus;
    putLe32(resp + n, st.rxFrequency);
    n += 4;
    putLe32(resp + n, st.txFrequency);
    n += 4;
    putLe16(resp + n, (uint16_t)(int16_t)rssi);
    n += 2;
    putLe32(resp + n, st.txPower);
    n += 4;
    resp[n++] = st.bandwidth;
    memset(resp + n, 0x00, 15);
#ifdef CONFIG_DMR
    putLe32(resp + n, st.dmrOwnId);
    resp[n + 4] = st.dmrColorCode;
    resp[n + 5] = st.dmrTimeslot;
    putLe32(resp + n + 6, st.dmrCallId);
    resp[n + 10] = st.dmrRxActive;
    putLe32(resp + n + 11, st.dmrRxSrc);
#elif defined(CONFIG_M17_IP)
    putLe32(resp + n, state.settings.dmr_id);
#endif
    n += 15;
    resp[n++] = eventMask;
    putLe16(resp + n, (uint16_t)(int16_t)rtx_getRawRssi());
    n += 2;
    resp[n++] = (uint8_t)state.settings.sqlDbm;
    resp[n++] = (uint8_t)state.settings.rssiOffsetVhf;
    resp[n++] = (uint8_t)state.settings.rssiOffsetUhf;
    putLe32(resp + n, converter_active(&state.settings) ?
                          (uint32_t)state.settings.converterOffset :
                          0);
    n += 4;

    *respLen = n;
    return 0;
}

static int cmdMemory(uint8_t *resp, size_t *respLen)
{
    putLe32(resp, getHeapSize());
    putLe32(resp + 4, getCurrentFreeHeap());
    putLe32(resp + 8, getAbsoluteFreeHeap());
    *respLen = 12;
    return 0;
}

static int OWN_FRAME cmdStacks(uint8_t *resp, size_t *respLen)
{
    struct threadStack stacks[STACKS_MAX];
    const size_t count = memprof_threadStacks(stacks, ARRAY_SIZE(stacks));

    size_t n = 0;
    for (size_t i = 0; i < count; i++) {
        memset(resp + n, 0, STACK_NAME_BYTES);
        strncpy((char *)resp + n, stacks[i].name, STACK_NAME_BYTES);
        putLe32(resp + n + STACK_NAME_BYTES, stacks[i].size);
        putLe32(resp + n + STACK_NAME_BYTES + 4, stacks[i].minFree);
        n += STACK_NAME_BYTES + 8;
    }

    *respLen = n;
    return 0;
}

#if defined(CONFIG_SSTV_RX) && defined(CONFIG_PIX_FMT_RGB565)
static size_t putSstvStatus(uint8_t *p, const struct sstvRxStatus *st)
{
    uint8_t flags = 0;
    if (st->shown)
        flags |= HOSTLINK_SSTV_SHOWN;
    if (st->receiving)
        flags |= HOSTLINK_SSTV_RECEIVING;
    if (st->supported)
        flags |= HOSTLINK_SSTV_SUPPORTED;

    p[0] = flags;
    p[1] = st->vis;
    putLe16(p + 2, st->pictures);
    putLe16(p + 4, st->rows);
    putLe16(p + 6, st->lastRow);
    memset(p + 8, 0, SSTV_MODE_BYTES);
    if (st->mode != NULL)
        strncpy((char *)p + 8, st->mode, SSTV_MODE_BYTES);

    return HOSTLINK_SSTV_STATUS_BYTES;
}

/*
 * One row of the screen: the picture is read back from the framebuffer,
 * there is no picture buffer.
 */
static int sstvRow(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
    if ((len != 1) || (arg[0] >= CONFIG_SCREEN_HEIGHT))
        return -EINVAL;

    const uint16_t *row = (const uint16_t *)gfx_framebuffer()
                        + (arg[0] * CONFIG_SCREEN_WIDTH);
    for (size_t x = 0; x < CONFIG_SCREEN_WIDTH; x++)
        putLe16(resp + *respLen + (2 * x), row[x]);

    *respLen += CONFIG_SCREEN_WIDTH * sizeof(uint16_t);
    return 0;
}

static int sstvGetSettings(uint8_t *resp, size_t *respLen)
{
    resp[0] = state.settings.sstv_rx_speaker ? 1 : 0;
    resp[1] = state.sstvScreenshot ? 1 : 0;
    *respLen = 2;
#ifdef CONFIG_SSTV_SAVE
    resp[2] = state.settings.sstv_save;
    resp[3] = state.settings.sstv_keep;
    *respLen = 4;
#endif
    return 0;
}

#ifdef CONFIG_SSTV_SAVE
static int sstvSaveStatus(uint8_t *resp, size_t *respLen)
{
    struct sstvSaveStats stats;

    sstvSave_getStats(&stats);
    resp[0] = sstvSave_busy() ? 1 : 0;
    putLe16(resp + 1, stats.saved);
    putLe16(resp + 3, stats.discarded);
    putLe16(resp + 5, stats.failed);
    putLe16(resp + 7, stats.droppedRows);
    *respLen = HOSTLINK_SSTV_SAVE_STATUS_BYTES;
    return 0;
}
#endif

// Two bytes leave the saver settings as they are
static int sstvSetSettings(const uint8_t *arg, const size_t len)
{
    if (((len != 2) && (len != 4)) || (arg[0] > 1) || (arg[1] > 1))
        return -EINVAL;
#ifdef CONFIG_SSTV_SAVE
    if ((len == 4) && ((arg[2] >= SSTV_SAVE_MODES)
                       || (arg[3] >= SSTV_SAVE_KEEPS)))
        return -EINVAL;
#else
    if (len == 4)
        return -ENOTSUP;
#endif

    pthread_mutex_lock(&state_mutex);
    state.settings.sstv_rx_speaker = (arg[0] != 0);
    state.sstvScreenshot = (arg[1] != 0);
#ifdef CONFIG_SSTV_SAVE
    if (len == 4) {
        state.settings.sstv_save = arg[2];
        state.settings.sstv_keep = arg[3];
    }
#endif
    pthread_mutex_unlock(&state_mutex);

    // Redraws the menu; the OpMode reads the setting on its own
    ui_pushEvent(EVENT_HOST, 0);
    return 0;
}
#endif

#ifdef CONFIG_SSTV
/*
 * Send a bitmap over SSTV, as the messenger does.
 */
static int OWN_FRAME sstvSend(const uint8_t *arg, const size_t len)
{
    char path[FS_PATH_MAX + 1];
    struct fsInfo info;

    if ((len == 0U) || (len > FS_PATH_MAX))
        return -EINVAL;

    memcpy(path, arg, len);
    path[len] = '\0';
    const int ret = fs_stat(path, &info);
    if (ret < 0)
        return ret;

    if (sendingAllowed() == false)
        return -EPERM;

    if (sstvImage_queue(NULL, path) < 0)
        return -ENOMEM;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    state.smsReturnMode = state.channel.mode;
    state.channel.mode = OPMODE_SSTV;
    state.smsTxRequest = SMS_TX_REQUEST_SSTV;
    channelChanged();
    return 0;
}
#endif

static int cmdSstv(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
#ifdef CONFIG_SSTV
    if ((len >= 1) && (arg[0] == HOSTLINK_SSTV_SEND))
        return sstvSend(arg + 1, len - 1);
#endif
#if defined(CONFIG_SSTV_RX) && defined(CONFIG_PIX_FMT_RGB565)
    if (len < 1)
        return -EINVAL;

    struct sstvRxStatus st;
    switch (arg[0]) {
        case HOSTLINK_SSTV_STATUS:
            sstvRx_getStatus(&st);
            *respLen = putSstvStatus(resp, &st);
            return 0;
        case HOSTLINK_SSTV_ROW:
            sstvRx_getStatus(&st);
            *respLen = putSstvStatus(resp, &st);
            return sstvRow(arg + 1, len - 1, resp, respLen);
        case HOSTLINK_SSTV_GET_SETTINGS:
            return sstvGetSettings(resp, respLen);
        case HOSTLINK_SSTV_SET_SETTINGS:
            return sstvSetSettings(arg + 1, len - 1);
#ifdef CONFIG_SSTV_SAVE
        case HOSTLINK_SSTV_SAVE_STATUS:
            return sstvSaveStatus(resp, respLen);
#endif
        default:
            return -ENOTSUP;
    }
#else
    (void)arg;
    (void)len;
    (void)resp;
    (void)respLen;
    return -ENOTSUP;
#endif
}

static int cmdTrace(const uint8_t *arg, const size_t len, uint8_t *resp,
                    size_t *respLen)
{
    size_t count;

    if (len != 1)
        return -EINVAL;

    *respLen = trace_report((char *)resp, HOSTLINK_FRAME_MAX, arg[0], &count);
    return 0;
}

static int cmdCrashReport(uint8_t *resp, size_t *respLen)
{
#ifdef CONFIG_CRASH_LOG
    *respLen = platform_crashReport((char *)resp, HOSTLINK_FRAME_MAX);
    return 0;
#else
    (void)resp;
    (void)respLen;
    return -ENOTSUP;
#endif
}

static int cmdBootloader(void)
{
#ifdef CONFIG_BOOTLOADER_ENTRY
    if (rtx_isTransmitting())
        return -EBUSY;

    bootloaderRequested = true;
    return 0;
#else
    return -ENOTSUP;
#endif
}

/*
 * Once its response is sent: the PC sees the radio go, then its DFU device
 * appear. On failure the radio stays here, which the PC sees too.
 */
static void enterBootloader(void)
{
#ifdef CONFIG_BOOTLOADER_ENTRY
    bootloaderRequested = false;
    sleepFor(0, BOOTLOADER_DELAY_MS);
    platform_rebootToBootloader();
#endif
}

static int cmdSetFreq(const uint8_t *arg, const size_t len)
{
    if (len != 8)
        return -EINVAL;

    uint32_t rx = getLe32(arg);
    uint32_t tx = getLe32(arg + 4);
    if (tx == 0)
        tx = rx;

    if ((hostlink_freqOk(rx) == false)
        || (hostlink_freqOk(tx) == false))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    state.channel.rx_frequency = rx;
    state.channel.tx_frequency = tx;
    channelChanged();
    return 0;
}

/*
 * Store what is tuned as a new channel, core/channel_save.h.
 */
static int OWN_FRAME cmdSaveChannel(const uint8_t *arg, const size_t len,
                                    uint8_t *resp, size_t *respLen)
{
#ifdef CONFIG_CHANNEL_TOOLS
    channel_t channel;

    if ((len < 1) || (len > (1U + CPS_EDIT_NAME_MAX)))
        return -EINVAL;

    const bool wanted = (arg[0] & HOSTLINK_SAVE_ZONE) != 0;
    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    channelSave_tuned(&channel);
    const bool zoned = state.bank_enabled;
    const uint16_t zone = state.bank;
    pthread_mutex_unlock(&state_mutex);
    if (wanted && !zoned)
        return -ENOENT;

    if (len > 1) {
        memset(channel.name, 0, sizeof(channel.name));
        memcpy(channel.name, arg + 1, len - 1);
        const int ret = cpsEdit_checkName(channel.name);
        if (ret < 0)
            return ret;
    } else {
        channelSave_name(&channel);
    }

    const int position = channelSave_store(&channel);
    if (position < 0)
        return (position == -1) ? -EIO : position;

    // The channel is stored even if the zone does not take it
    putLe16(resp, (uint16_t)position);
    resp[2] = wanted && (channelSave_addToZone(zone, (uint16_t)position) == 0);
    *respLen = 3;
    return 0;
#else
    (void)arg;
    (void)len;
    (void)resp;
    (void)respLen;
    return -ENOTSUP;
#endif
}

/*
 * The UI tunes it, in the bank in use: the index is checked here, for the
 * status.
 */
static int OWN_FRAME cmdChannel(const uint8_t *arg, const size_t len)
{
#ifdef CONFIG_SCAN
    if (len != 2)
        return -EINVAL;

    const uint16_t index = getLe16(arg);
    int ret = 0;

    pthread_mutex_lock(&state_mutex);
    if ((state.scanReport.flags & SCAN_REPORT_MEM_OK) == 0) {
        ret = -EPERM;
    } else if (state.bank_enabled) {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        ret = (index < bank.ch_count) ? 0 : -ENOENT;
    } else {
        channel_t channel;
        ret = (cps_readChannel(&channel, index) == 0) ? 0 : -ENOENT;
    }
    pthread_mutex_unlock(&state_mutex);
    if (ret < 0)
        return ret;

    return ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_CHANNEL, index)) ?
               0 :
               -EBUSY;
#else
    (void)arg;
    (void)len;
    return -ENOTSUP;
#endif
}

static int cmdSetMode(const uint8_t *arg, const size_t len)
{
    if ((len != 1) || (modeOk(arg[0]) == false))
        return -EINVAL;

    uint8_t mode = arg[0];

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    uint8_t old = state.channel.mode;
    state.channel.mode = mode;

    // The mode-specific data is a union: start it from sane values
    if ((mode == OPMODE_FM) && (old != OPMODE_FM))
        memset(&state.channel.fm, 0x00, sizeof(state.channel.fm));
    if (rtx_isDmrMode(mode) && (rtx_isDmrMode(old) == false))
        cps_setDmrDefaults(&state.channel);
    if ((mode == OPMODE_NXDN) && (old != OPMODE_NXDN))
        memset(&state.channel.nxdn, 0x00, sizeof(state.channel.nxdn));

    channelChanged();
    return 0;
}

#ifdef CONFIG_DMR
/*
 * Whom PTT calls on the channel in use, enum hostlinkDmrTarget.
 */
static int setDmrTarget(const uint8_t kind, const uint32_t id)
{
    int ret = 0;

    if (kind > HOSTLINK_DMR_TARGET_PRIVATE)
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    if (rtx_isDmrMode(state.channel.mode) == false) {
        ret = -EPERM;
    } else if (kind == HOSTLINK_DMR_TARGET_CONTACT) {
        dmrCall_clearQuick();
    } else {
        const struct dmrCallTarget target = {
            .id = id,
            .privateCall = (kind == HOSTLINK_DMR_TARGET_PRIVATE),
        };
        ret = dmrCall_setQuick(&state.channel, &target);
    }

    if (ret < 0) {
        pthread_mutex_unlock(&state_mutex);
        return ret;
    }

    channelChanged();
    return 0;
}
#endif

static int cmdSetDmr(const uint8_t *arg, const size_t len)
{
#ifdef CONFIG_DMR
    if (len == 5)
        return setDmrTarget(arg[0], getLe32(arg + 1));
#endif
    if ((len != 2) || (arg[0] > 15) || (arg[1] < 1) || (arg[1] > 2))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    if (rtx_isDmrMode(state.channel.mode) == false) {
        pthread_mutex_unlock(&state_mutex);
        return -EPERM;
    }

    state.channel.dmr.rxColorCode = arg[0];
    state.channel.dmr.txColorCode = arg[0];
    state.channel.dmr.dmr_timeslot = arg[1];
#ifdef CONFIG_DMR
    dmrCall_clearSlot();
#endif
    channelChanged();
    return 0;
}

static int cmdSetPower(const uint8_t *arg, const size_t len)
{
    if (len != 4)
        return -EINVAL;

    uint32_t power = getLe32(arg);
    if (power == 0)
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    state.channel.power = power;
    channelChanged();
    return 0;
}

static int cmdSetBandwidth(const uint8_t *arg, const size_t len)
{
    if ((len != 1) || ((arg[0] != BW_12_5) && (arg[0] != BW_25)))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    state.channel.bandwidth = arg[0];
    channelChanged();
    return 0;
}

static int cmdSetRssiCal(const uint8_t *arg, const size_t len)
{
#ifdef CONFIG_RSSI_CAL
    if (len != 2)
        return -EINVAL;

    const int8_t vhf = (int8_t)arg[0];
    const int8_t uhf = (int8_t)arg[1];
    if ((rssi_offsetValid(vhf) == false) || (rssi_offsetValid(uhf) == false))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    state.settings.rssiOffsetVhf = vhf;
    state.settings.rssiOffsetUhf = uhf;
    channelChanged();
    return 0;
#else
    (void)arg;
    (void)len;
    return -ENOTSUP;
#endif
}

static int cmdSetSquelch(const uint8_t *arg, const size_t len)
{
#ifdef CONFIG_RSSI_CAL
    if (len != 1)
        return -EINVAL;

    const int8_t sql = (int8_t)arg[0];
    if (rssi_sqlValid(sql) == false)
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    state.settings.sqlDbm = sql;
    channelChanged();
    return 0;
#else
    (void)arg;
    (void)len;
    return -ENOTSUP;
#endif
}

/*
 * Take a queue off the threads that fill or empty it, then free it.
 */
static void freeQueue(struct pcQueue *queue)
{
    pthread_mutex_lock(&mutex);
    void *items = queue->items;
    memset(queue, 0x00, sizeof(*queue));
    pthread_mutex_unlock(&mutex);

    free(items);
}

/*
 * Give a queue its memory, unless it has it.
 */
static int allocQueue(struct pcQueue *queue, const size_t size)
{
    if (queue->items != NULL)
        return 0;

    void *items = calloc(1, size);
    if (items == NULL)
        return -ENOMEM;

    pthread_mutex_lock(&mutex);
    queue->items = items;
    pthread_mutex_unlock(&mutex);

    return 0;
}

/*
 * Put the queues of the events in a mask in place, and free the others. Host
 * link thread only, and not while it reads one.
 */
static int setQueues(const uint8_t mask)
{
    const struct {
        struct pcQueue *queue;
        size_t size;
        uint8_t event;
    } queues[] = {
        { &hl->rxPkt, RX_PACKETS * sizeof(struct dmrDataPacket),
          HOSTLINK_EVENTS_DMR_DATA },
        { &hl->spy, SPY_FRAMES * sizeof(struct hostlinkSpy),
          HOSTLINK_EVENTS_SPY },
        { &hl->audioRx, AUDIO_RX_FRAMES * sizeof(struct audioFrame),
          HOSTLINK_EVENTS_AUDIO },
        { &hl->rowCrc, CONFIG_SCREEN_HEIGHT * sizeof(uint16_t),
          HOSTLINK_EVENTS_SCREEN },
    };
    int ret = 0;

    for (size_t i = 0; (i < ARRAY_SIZE(queues)) && (ret == 0); i++) {
        if (mask & queues[i].event)
            ret = allocQueue(queues[i].queue, queues[i].size);
        else if (queues[i].queue->items != NULL)
            freeQueue(queues[i].queue);
    }

    return ret;
}

/*
 * Free the queues of a PC that went away or needs them no longer: the events
 * stop when no one reads the port, the audio when its PTT times out.
 */
static void freeOldQueues(void)
{
    setQueues(eventMask);
    if ((hl->audioTx.items != NULL) && ((getTick() - pttUntil) >= 0))
        freeQueue(&hl->audioTx);
}

/*
 * Place for a new item, in the queue of a capacity, or NULL. Under mutex.
 */
static void *pushItem(struct pcQueue *queue, const size_t itemSize,
                      const uint8_t capacity)
{
    if ((queue->items == NULL) || (queue->count >= capacity))
        return NULL;

    const uint8_t wr = (queue->rd + queue->count) % capacity;
    queue->count++;
    return (uint8_t *)queue->items + (wr * itemSize);
}

/*
 * Take the oldest item, to be copied before the mutex is released, or NULL.
 */
static const void *popItem(struct pcQueue *queue, const size_t itemSize,
                           const uint8_t capacity)
{
    if (queue->count == 0)
        return NULL;

    const uint8_t rd = queue->rd;
    queue->rd = (rd + 1) % capacity;
    queue->count--;
    return (const uint8_t *)queue->items + (rd * itemSize);
}

static int OWN_FRAME cmdSetEvents(const uint8_t *arg, const size_t len)
{
    if (len != 1)
        return -EINVAL;

    // Without the memory the events stay as they were: freeOldQueues()
    int ret = setQueues(eventMask | arg[0]);
    if (ret < 0)
        return ret;

    // Messages received before are not sent
    messageGeneration = rtx_getCurrentStatus().smsRxGeneration;

    pthread_mutex_lock(&mutex);
    hl->rxPkt.count = 0;
    hl->spy.count = 0;
    hl->audioRx.count = 0;
    pthread_mutex_unlock(&mutex);

#ifdef CONFIG_DUAL_WATCH
    // Changes before are not sent
    dualGeneration = state.dualGeneration;
#endif

    hl->screenAll = true;
    screenDirty = true;
    eventMask = arg[0];
    if (eventMask == 0) {
        hostlink_scopeEventsOff();
        hostlink_foxEventsOff();
        hostlink_logEventsOff();
    }
    return 0;
}

#ifdef CONFIG_DMR
/*
 * A DMR text message, in the format of its transport, on the current
 * channel, in DMR or DMR2.
 */
static int sendDmrSms(const uint8_t format, const uint32_t dst,
                      const uint8_t *text, const size_t len)
{
    if (len > DMR_SMS_TEXT_MAX)
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    if (rtx_isDmrMode(state.channel.mode) == false) {
        pthread_mutex_unlock(&state_mutex);
        return -EPERM;
    }

    state.dmrSmsDestination = dst;
    state.dmrSmsFormat = format;
    memset(state.dmrSmsText, 0x00, sizeof(state.dmrSmsText));
    memcpy(state.dmrSmsText, text, len);
    state.smsTxRequest = SMS_TX_REQUEST_DMR;
    channelChanged();
    return 0;
}

#endif

#if defined(CONFIG_DMR) || defined(CONFIG_M17_IP)
/*
 * Rate of the data blocks in the flags of a packet, 0 if it is unknown.
 */
static uint8_t rateOfFlags(const uint8_t flags)
{
    switch (flags & HOSTLINK_DATA_RATE_MASK) {
        case 0:
            return DMR_DATA_RATE12;
        case HOSTLINK_DATA_RATE34:
            return DMR_DATA_RATE34;
        case HOSTLINK_DATA_RATE1:
            return DMR_DATA_RATE1;
        default:
            return 0;
    }
}

/*
 * Queue a packet for the rtx thread: any in DMR or DMR2, of the IP service
 * also in M17.
 */
static int queueDmrTx(const uint8_t *data, const size_t len, const uint32_t dst,
                      const uint8_t sap, const uint8_t flags, const bool raw)
{
    const uint8_t mode = state.channel.mode;
    const bool ip = (raw == false) && (sap == DMR_SAP_IP);
    if (!rtx_isDmrMode(mode) && !(ip && rtx_carriesIp(mode)))
        return -EPERM;

    int ret = 0;
    pthread_mutex_lock(&mutex);
    if (hl->txPending) {
        ret = -EBUSY;
    } else {
        memcpy(hl->txPkt.data, data, len);
        hl->txPkt.len = len;
        hl->txPkt.dst = dst;
        hl->txPkt.sap = sap;
        hl->txPkt.group = (flags & HOSTLINK_DATA_GROUP) != 0;
        hl->txPkt.format = (flags & HOSTLINK_DATA_CONFIRMED) ?
                               DMR_DATA_CONFIRMED :
                               DMR_DATA_UNCONFIRMED;
        hl->txPkt.rate = rateOfFlags(flags);
        hl->txRaw = raw;
        hl->txPending = true;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

static int cmdSendDmrData(const uint8_t *arg, const size_t len)
{
    size_t dataLen = (len > 6) ? (len - 6) : 0;

    if ((dataLen == 0) || (dataLen > DMR_DATA_MTU))
        return -EINVAL;

    // Nobody answers for a talkgroup
    const uint8_t flags = arg[5];
    const uint8_t both = HOSTLINK_DATA_GROUP | HOSTLINK_DATA_CONFIRMED;
    if ((rateOfFlags(flags) == 0) || ((flags & both) == both))
        return -EINVAL;

    return queueDmrTx(arg + 6, dataLen, getLe32(arg), arg[4], flags, false);
}

static int cmdSendDmrBursts(const uint8_t *arg, const size_t len)
{
    size_t count = len / DMR_DATA_BLOCK_BYTES;

    if (((len % DMR_DATA_BLOCK_BYTES) != 0) || (count < 2)
        || (count > HOSTLINK_MAX_BURSTS))
        return -EINVAL;

    return queueDmrTx(arg, len, 0, 0, 0, true);
}
#endif

static int cmdKey(const uint8_t *arg, const size_t len)
{
    kbd_msg_t msg;

    if (len != 5)
        return -EINVAL;

    msg.value = 0;
    msg.keys = getLe32(arg);
    msg.long_press = arg[4] & 0x01;
    keysUntil = getTick() + KEYS_ACTIVE_MS;
    return ui_pushEvent(EVENT_KBD, msg.value) ? 0 : -EBUSY;
}

static int cmdScreen(void)
{
    hl->screenAll = true;
    screenDirty = true;
    return 0;
}

static int cmdPtt(const uint8_t *arg, const size_t len)
{
    if (len != 1)
        return -EINVAL;
    if ((arg[0] != 0) && (state_txHeld() || (state.settings.txLock != 0)))
        return -EPERM;

    pttUntil = getTick() + HOSTLINK_PTT_HOLD_MS;
    pttOn = (arg[0] != 0);
    if (pttOn == false)
        freeQueue(&hl->audioTx);

    return 0;
}

static int cmdAudio(const uint8_t *arg, const size_t len)
{
    if (len != (HOSTLINK_AUDIO_SAMPLES * sizeof(int16_t)))
        return -EINVAL;

    // The first frame of a transmission: PTT off or its timeout frees it
    int ret = allocQueue(&hl->audioTx,
                         AUDIO_TX_FRAMES * sizeof(struct audioFrame));
    if (ret < 0)
        return ret;

    pthread_mutex_lock(&mutex);
    struct audioFrame *frame = pushItem(&hl->audioTx, sizeof(*frame),
                                        AUDIO_TX_FRAMES);
    for (size_t i = 0; (frame != NULL) && (i < HOSTLINK_AUDIO_SAMPLES); i++)
        frame->pcm[i] = (int16_t)getLe16(arg + (2 * i));
    if (frame == NULL)
        ret = -EBUSY;
    pthread_mutex_unlock(&mutex);

    // Audio keeps the PTT held
    pttUntil = getTick() + HOSTLINK_PTT_HOLD_MS;
    return ret;
}

#ifdef CONFIG_CW
/*
 * CW, Hellschreiber, DTMF or 5-tone: the CW mode sends the text, as for the messenger,
 * leaving its own message as it is; then the UI returns to the mode in use.
 */
static int sendKeyed(const uint8_t transport, const uint8_t *text,
                     const size_t len)
{
    uint8_t request = SMS_TX_REQUEST_CW;

    if (transport == SMS_TRANSPORT_HELL)
        request = SMS_TX_REQUEST_HELL;
    if (transport == SMS_TRANSPORT_DTMF) {
        request = SMS_TX_REQUEST_DTMF;
        if (dtmf_valid((const char *)text, len) == false)
            return -EINVAL;
    }
    if (transport == SMS_TRANSPORT_SELCALL) {
        request = SMS_TX_REQUEST_SELCALL;
        if ((selcall_valid((const char *)text, len) == false)
            || (state.settings.selcallStd == SELCALL_OFF))
            return -EINVAL;
    }

    if (len > CW_MAX_TEXT_LENGTH)
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    memset(state.messengerText, 0x00, sizeof(state.messengerText));
    memcpy(state.messengerText, text, len);
    state.smsReturnMode = state.channel.mode;
    state.channel.mode = OPMODE_CW;
    state.smsTxRequest = request;
    channelChanged();
    return 0;
}
#endif

#ifdef CONFIG_M17
/*
 * An M17 text message: the text field is the callsign, a null byte, the
 * message. The M17 mode sends it, then the UI returns to the mode in use.
 */
static int sendM17Sms(const uint8_t *text, const size_t len)
{
    const uint8_t *nul = memchr(text, 0, len);
    if (nul == NULL)
        return -EINVAL;

    size_t callLen = nul - text;
    size_t msgLen = len - callLen - 1;
    if ((callLen >= sizeof(state.m17SmsDestination)) || (msgLen == 0)
        || (msgLen > M17_SMS_TEXT_MAX))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    memset(state.m17SmsDestination, 0x00, sizeof(state.m17SmsDestination));
    memcpy(state.m17SmsDestination, text, callLen);
    memset(state.m17SmsText, 0x00, sizeof(state.m17SmsText));
    memcpy(state.m17SmsText, nul + 1, msgLen);
    state.smsReturnMode = state.channel.mode;
    state.channel.mode = OPMODE_M17;
    state.smsTxRequest = SMS_TX_REQUEST_M17;
    channelChanged();
    return 0;
}

/*
 * A mesh message to a station ID, MESH_BROADCAST for everybody: the M17 mode
 * sends it, then the UI returns to the mode in use.
 */
static int sendMeshTo(const uint32_t id, const uint8_t *text, const size_t len)
{
    if ((id == 0) || (id > MESH_BROADCAST) || (len > MESH_WRAP_TEXT_MAX))
        return -EINVAL;
    // Without a DMR ID the station has no address
    if ((state.settings.dmr_id & MESH_ID_MAX) == 0)
        return -EADDRNOTAVAIL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    sniprintf(state.m17SmsDestination, sizeof(state.m17SmsDestination), "%lu",
              (unsigned long)id);
    memset(state.m17SmsText, 0x00, sizeof(state.m17SmsText));
    memcpy(state.m17SmsText, text, len);
    state.smsReturnMode = state.channel.mode;
    state.channel.mode = OPMODE_M17;
    state.smsTxRequest = SMS_TX_REQUEST_M17_MESH;
    channelChanged();
    return 0;
}

/*
 * A mesh message. ID 0: the text starts with a callsign and a NUL, whose ID
 * is looked up here.
 */
static int sendMesh(uint32_t id, const uint8_t *text, size_t len)
{
    if (id == 0) {
        const char *callsign = (const char *)text;
        const uint8_t *nul = memchr(text, 0, len);
        if (nul == NULL)
            return -EINVAL;

        pthread_mutex_lock(&state_mutex);
        const int ret = callsignId_find(callsign, &id);
        pthread_mutex_unlock(&state_mutex);
        if (ret < 0)
            return ret;

        len -= (size_t)(nul - text) + 1U;
        text = nul + 1;
        if (len == 0)
            return -EINVAL;
    }

    return sendMeshTo(id, text, len);
}
#endif

#ifdef CONFIG_POCSAG
/*
 * A POCSAG page to a RIC: the POCSAG mode sends it at its baud rate, then
 * the UI returns to the mode in use.
 */
static int sendPocsag(const uint32_t ric, const uint8_t *text,
                      const size_t len)
{
    if ((ric > POCSAG_MAX_RIC) || (len > POCSAG_MAX_MESSAGE_LENGTH)
        || (len >= sizeof(state.messengerText)))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    memset(state.messengerText, 0x00, sizeof(state.messengerText));
    memcpy(state.messengerText, text, len);
    state.messengerDestination = ric;
    state.smsReturnMode = state.channel.mode;
    state.channel.mode = OPMODE_POCSAG;
    state.smsTxRequest = SMS_TX_REQUEST_POCSAG;
    channelChanged();
    return 0;
}
#endif

#ifdef CONFIG_RTTY
/*
 * An RTTY SMS to a 24-bit station ID: the RTTY mode sends it, then the UI
 * returns to the mode in use.
 */
static int sendRtty(const uint32_t id, const uint8_t *text, const size_t len)
{
    if ((id > 0xFFFFFFUL) || (len > RTTY_SMS_TEXT_MAX)
        || (len >= sizeof(state.messengerText)))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    memset(state.messengerText, 0x00, sizeof(state.messengerText));
    memcpy(state.messengerText, text, len);
    state.messengerDestination = id;
    state.smsReturnMode = state.channel.mode;
    state.channel.mode = OPMODE_RTTY;
    state.smsTxRequest = SMS_TX_REQUEST_RTTY;
    channelChanged();
    return 0;
}
#endif

#ifdef CONFIG_APRS
/*
 * An APRS message: the addressee, a NUL, then the text. The APRS mode sends
 * it, then the UI returns to the mode in use.
 */
static int OWN_FRAME sendAprs(const uint8_t *text, const size_t len)
{
    const uint8_t *nul = memchr(text, '\0', len);
    if (nul == NULL)
        return -EINVAL;

    const size_t callLen = nul - text;
    const size_t msgLen = len - callLen - 1;
    if ((callLen == 0) || (callLen >= sizeof(state.messengerDestinationCall))
        || (msgLen == 0) || (msgLen > APRS_MESSAGE_MAX_LENGTH)
        || (msgLen >= sizeof(state.messengerText)))
        return -EINVAL;

    char call[sizeof(state.messengerDestinationCall)] = { 0 };
    char message[APRS_MESSAGE_MAX_LENGTH + 1] = { 0 };
    char information[12U + APRS_MESSAGE_MAX_LENGTH];
    memcpy(call, text, callLen);
    memcpy(message, nul + 1, msgLen);
    if (!aprs_format_message(call, message, information,
                             sizeof(information)))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    memcpy(state.messengerDestinationCall, call, sizeof(call));
    memset(state.messengerText, 0x00, sizeof(state.messengerText));
    memcpy(state.messengerText, message, msgLen);
    state.smsReturnMode = state.channel.mode;
    state.channel.mode = OPMODE_APRS;
    state.smsTxRequest = SMS_TX_REQUEST_APRS;
    channelChanged();
    return 0;
}
#endif

/*
 * Send a text: transport, number of the recipient, then the text, which for
 * M17 and APRS, and for mesh to number 0, starts with the callsign and a NUL.
 */
static int sendSms(const uint8_t *arg, const size_t len)
{
    const uint8_t *text = arg + 5;
    size_t textLen = len - 5;

#ifdef CONFIG_DMR
    int dmrFormat = sms_history_dmrFormat(arg[0]);
    if (dmrFormat >= 0)
        return sendDmrSms(dmrFormat, getLe32(arg + 1), text, textLen);
#endif

    switch (arg[0]) {
#ifdef CONFIG_CW
        case SMS_TRANSPORT_CW:
        case SMS_TRANSPORT_HELL:
        case SMS_TRANSPORT_DTMF:
        case SMS_TRANSPORT_SELCALL:
            return sendKeyed(arg[0], text, textLen);
#endif
#ifdef CONFIG_M17
        case SMS_TRANSPORT_M17:
            return sendM17Sms(text, textLen);
        case SMS_TRANSPORT_MESH:
            return sendMesh(getLe32(arg + 1), text, textLen);
#endif
#ifdef CONFIG_POCSAG
        case SMS_TRANSPORT_POCSAG:
            return sendPocsag(getLe32(arg + 1), text, textLen);
#endif
#ifdef CONFIG_RTTY
        case SMS_TRANSPORT_RTTY:
            return sendRtty(getLe32(arg + 1), text, textLen);
#endif
#ifdef CONFIG_APRS
        case SMS_TRANSPORT_APRS:
            return sendAprs(text, textLen);
#endif
        default:
            return -ENOTSUP;
    }
}

#ifdef CONFIG_MSG_CRYPT
/*
 * As sendSms(), with the text encrypted if the recipient has a key.
 */
static int OWN_FRAME sendSealed(const uint8_t *arg, const size_t len)
{
    const bool isCall = msgContacts_callsignAddress(arg[0]);
    char address[12];
    char text[SMS_HISTORY_TEXT_SIZE];
    uint8_t out[SMS_HEADER + sizeof(address) + MSG_CRYPT_FRAME_MAX + 1];
    size_t at = SMS_HEADER;

    if (isCall) {
        const size_t callLen = strnlen((const char *)arg + at, len - at);
        if ((callLen >= sizeof(address)) || ((at + callLen) >= len))
            return -EINVAL;
        memcpy(address, arg + at, callLen + 1);
        at += callLen + 1;
    } else {
        sniprintf(address, sizeof(address), "%lu",
                  (unsigned long)getLe32(arg + 1));
    }

    const size_t textLen = len - at;
    if (textLen >= sizeof(text))
        return sendSms(arg, len); // Refused there: no mode has room for it
    memcpy(text, arg + at, textLen);
    text[textLen] = '\0';
    memcpy(out, arg, at);

    const int ret = msgCrypt_seal(arg[0], address, text, (char *)out + at);
    if (ret < 0)
        return ret;
    if (ret == MSG_CRYPT_CLEAR)
        return sendSms(arg, len);
    return sendSms(out, at + strlen((char *)out + at));
}
#endif

static int cmdSendSms(const uint8_t *arg, const size_t len)
{
    if (len <= SMS_HEADER)
        return -EINVAL;

    // The rtx would drop it, and its mode would stay on
    if (sendingAllowed() == false)
        return -EPERM;

#ifdef CONFIG_MSG_CRYPT
    return sendSealed(arg, len);
#else
    return sendSms(arg, len);
#endif
}

#ifdef CONFIG_CHIP_MODEM
/*
 * Payload of HOSTLINK_C6000_STATUS and HOSTLINK_EVT_C6000.
 */
static void c6000Status(uint8_t *p)
{
    struct chipModemStats st;
    chipModem_stats(&st);

    p[0] = 0;
#ifdef CONFIG_M17_CHIP
    p[0] |= 0x01;
#endif
#ifdef CONFIG_YSF_CHIP
    p[0] |= 0x02;
#endif
    p[1] = st.txActive | (st.paOn << 1) | (st.rxActive << 2);
    putLe32(p + 2, st.txSessions);
    putLe32(p + 6, st.txSlots);
    putLe32(p + 10, st.txUnderruns);
    putLe32(p + 14, st.txTimeouts);
    putLe32(p + 18, st.rxBlocks);
    putLe32(p + 22, st.rxRestarts);
}

/*
 * The modem's options as HOSTLINK_C6000_GET_OPTIONS sends them.
 */
static void c6000Options(uint8_t *p)
{
    const settings_t *s = &state.settings;

#ifdef CONFIG_CHIP_MODEM_ONLY
    p[0] = 0;
#else
    p[0] = 1;
#endif
    p[1] = s->chip_path;
    p[2] = s->chip_rx_inv_vhf;
    p[3] = s->chip_rx_inv_uhf;
    p[4] = s->chip_tx_invert;
    p[5] = s->chip_rx_gain;
    p[6] = s->chip_idle;
    p[7] = s->chip_dibits;
    p[8] = s->chip_timeout;
}

static int c6000SetOptions(const uint8_t *arg, const size_t len)
{
    if (len != (HOSTLINK_C6000_OPTIONS_BYTES - 1))
        return -EINVAL;

    for (size_t i = 0; i < 4; i++) {
        if (arg[i] > 1)
            return -EINVAL;
    }

    if ((arg[4] < 1) || (arg[4] > 7))
        return -EINVAL;

    for (size_t i = 5; i < 8; i++) {
        if (arg[i] > 3)
            return -EINVAL;
    }

    pthread_mutex_lock(&state_mutex);
    state.settings.chip_path = arg[0];
    state.settings.chip_rx_inv_vhf = arg[1];
    state.settings.chip_rx_inv_uhf = arg[2];
    state.settings.chip_tx_invert = arg[3];
    state.settings.chip_rx_gain = arg[4];
    state.settings.chip_idle = arg[5];
    state.settings.chip_dibits = arg[6];
    state.settings.chip_timeout = arg[7];
    channelChanged();
    return 0;
}
#endif

#ifdef CONFIG_DEVIATION_SETTINGS
/*
 * Deviation setting of a mode and its default, under the state mutex.
 *
 * @return 0, or -ENOTSUP for a mode without one.
 */
static int deviationSetting(const uint8_t mode, uint16_t *hz,
                            uint16_t *defaultHz)
{
    switch (mode) {
        case OPMODE_M17:
            *hz = state.settings.m17_deviation_hz;
            *defaultHz = DEVIATION_M17_HZ;
            return 0;
        case OPMODE_YSF:
            *hz = state.settings.ysf_deviation_hz;
            *defaultHz = DEVIATION_YSF_HZ;
            return 0;
        case OPMODE_DMR:
            *hz = state.settings.dmr_deviation_hz;
            *defaultHz = DEVIATION_DMR_HZ;
            return 0;
        default:
            return -ENOTSUP;
    }
}

static int c6000GetDeviation(const uint8_t *arg, const size_t len,
                             uint8_t *resp, size_t *respLen)
{
    if (len != 1)
        return -EINVAL;

    uint16_t hz;
    uint16_t defaultHz;
    pthread_mutex_lock(&state_mutex);
    int ret = deviationSetting(arg[0], &hz, &defaultHz);
    pthread_mutex_unlock(&state_mutex);
    if (ret < 0)
        return ret;

    memset(resp, 0, 7);
    putLe16(resp, hz);
    putLe16(resp + 2, defaultHz);
#ifdef CONFIG_CHIP_MODEM
    // The modulation values, through the modem only
    struct chipModemDeviation dev;
    if (chipModem_getDeviation(arg[0], &dev) == 0) {
        resp[4] = dev.mod1;
        resp[5] = dev.mod2;
        resp[6] = dev.clipped;
    }
#endif
    *respLen = 7;
    return 0;
}

static int c6000SetDeviation(const uint8_t *arg, const size_t len)
{
    if (len != 3)
        return -EINVAL;

    uint16_t hz = getLe16(arg + 1);
    uint16_t current;
    uint16_t defaultHz;
    pthread_mutex_lock(&state_mutex);
    int ret = deviationSetting(arg[0], &current, &defaultHz);
    if (hz == 0)
        hz = defaultHz;
    if ((ret == 0) && ((hz < DEVIATION_MIN_HZ) || (hz > DEVIATION_MAX_HZ)))
        ret = -ERANGE;
    if (ret < 0) {
        pthread_mutex_unlock(&state_mutex);
        return ret;
    }

    if (arg[0] == OPMODE_M17)
        state.settings.m17_deviation_hz = hz;
    else if (arg[0] == OPMODE_YSF)
        state.settings.ysf_deviation_hz = hz;
    else
        state.settings.dmr_deviation_hz = hz;

    // Saved as any setting; the rtx thread applies it at once
    channelChanged();
    return 0;
}
#endif

static int cmdC6000(const uint8_t *arg, const size_t len, uint8_t *resp,
                    size_t *respLen)
{
    if (len < 1)
        return -EINVAL;

    switch (arg[0]) {
#ifdef CONFIG_CHIP_MODEM
        case HOSTLINK_C6000_STATUS:
            if (len != 1)
                return -EINVAL;
            c6000Status(resp);
            *respLen = HOSTLINK_C6000_STATUS_BYTES;
            return 0;
        case HOSTLINK_C6000_GET_OPTIONS:
            if (len != 1)
                return -EINVAL;
            pthread_mutex_lock(&state_mutex);
            c6000Options(resp);
            pthread_mutex_unlock(&state_mutex);
            *respLen = HOSTLINK_C6000_OPTIONS_BYTES;
            return 0;
        case HOSTLINK_C6000_SET_OPTIONS:
            return c6000SetOptions(arg + 1, len - 1);
#endif
#ifdef CONFIG_DEVIATION_SETTINGS
        case HOSTLINK_C6000_GET_DEVIATION:
            return c6000GetDeviation(arg + 1, len - 1, resp, respLen);
        case HOSTLINK_C6000_SET_DEVIATION:
            return c6000SetDeviation(arg + 1, len - 1);
#endif
        default:
            (void)resp;
            (void)respLen;
            return -ENOTSUP;
    }
}

#ifdef CONFIG_DUAL_WATCH
/**
 * Sizes of the HOSTLINK_DUAL_SET payload: all settings, or the first ones.
 */
enum dualSettingsBytes {
    DUAL_SETTINGS_SHORT = 6,
    DUAL_SETTINGS_BYTES = 12,
};

/*
 * HOSTLINK_DUAL_STATUS payload, under the state mutex.
 */
static size_t dualStatus(uint8_t *p)
{
    const struct dualSide *other = &state.dualOther;
    size_t n = 0;

    p[n++] = state.dualSideB;
    p[n++] = state.settings.dualWatch;
    p[n++] = state.settings.dualMode;
    p[n++] = state.dualAway;
    p[n++] = state.dualEvent;
    p[n++] = state.dualGeneration;
    putLe16(p + n, state.settings.dualQuiet * DUAL_SETTING_STEP_MS);
    n += 2;
    putLe16(p + n, state.settings.dualInterval * DUAL_SETTING_STEP_MS);
    n += 2;
    p[n++] = other->mem;
    putLe16(p + n, other->index);
    n += 2;
    putLe32(p + n, other->channel.rx_frequency);
    n += 4;
    putLe32(p + n, other->channel.tx_frequency);
    n += 4;
    p[n++] = other->channel.mode;
    putLe16(p + n, state.dualListed);
    n += 2;

    return n;
}

static bool dualTimeOk(const uint16_t ms)
{
    return (ms >= DUAL_QUIET_MIN_MS) && (ms <= DUAL_QUIET_MAX_MS)
        && ((ms % DUAL_SETTING_STEP_MS) == 0);
}

static void dualChanged(const uint8_t event)
{
    state.dualEvent = event;
    state.dualGeneration++;
    channelChanged();
}

/*
 * HOSTLINK_DUAL_GET payload, under the state mutex.
 */
static size_t dualSettings(uint8_t *p)
{
    const settings_t *s = &state.settings;

    p[0] = s->dualWatch;
    p[1] = s->dualMode;
    putLe16(p + 2, s->dualQuiet * DUAL_SETTING_STEP_MS);
    putLe16(p + 4, s->dualInterval * DUAL_SETTING_STEP_MS);
    putLe16(p + 6, s->dualHang * DUAL_SETTING_STEP_MS);
    putLe16(p + 8, s->dualGuard * DUAL_GUARD_STEP_MS);
    p[10] = s->dualAlert;
    p[11] = s->dualPtt;
    return DUAL_SETTINGS_BYTES;
}

static bool dualGuardOk(const uint16_t ms)
{
    return (ms >= DUAL_GUARD_MIN_MS) && (ms <= DUAL_GUARD_MAX_MS)
        && ((ms % DUAL_GUARD_STEP_MS) == 0);
}

static int dualSet(const uint8_t *arg, const size_t len)
{
    const bool all = (len == DUAL_SETTINGS_BYTES);

    if (((len != DUAL_SETTINGS_SHORT) && !all) || (arg[0] > 1)
        || (arg[1] > DUAL_STAY))
        return -EINVAL;

    if (all && ((arg[10] > DUAL_ALERT_NEVER) || (arg[11] > DUAL_PTT_HEARD)))
        return -EINVAL;

    const uint16_t quiet = getLe16(arg + 2);
    const uint16_t interval = getLe16(arg + 4);
    if ((dualTimeOk(quiet) == false) || (dualTimeOk(interval) == false))
        return -ERANGE;

    if (all && ((dualTimeOk(getLe16(arg + 6)) == false)
                || (dualGuardOk(getLe16(arg + 8)) == false)))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    settings_t *s = &state.settings;
    s->dualWatch = arg[0];
    s->dualMode = arg[1];
    s->dualQuiet = quiet / DUAL_SETTING_STEP_MS;
    s->dualInterval = interval / DUAL_SETTING_STEP_MS;
    if (all) {
        s->dualHang = getLe16(arg + 6) / DUAL_SETTING_STEP_MS;
        s->dualGuard = getLe16(arg + 8) / DUAL_GUARD_STEP_MS;
        s->dualAlert = arg[10];
        s->dualPtt = arg[11];
    }
    dualChanged(DUAL_EVENT_SETTINGS);
    return 0;
}

static int cmdDualWatch(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen)
{
    if (len < 1)
        return -EINVAL;

    const uint8_t op = arg[0];
    const uint8_t *p = arg + 1;
    const size_t n = len - 1;

    switch (op) {
        case HOSTLINK_DUAL_STATUS:
            pthread_mutex_lock(&state_mutex);
            *respLen = dualStatus(resp);
            pthread_mutex_unlock(&state_mutex);
            return 0;
        case HOSTLINK_DUAL_SELECT:
            if ((n != 1) || (p[0] > 1))
                return -EINVAL;
            pthread_mutex_lock(&state_mutex);
            state.dualRequest = (p[0] == 1) ? DUAL_REQUEST_B : DUAL_REQUEST_A;
            channelChanged();
            return 0;
        case HOSTLINK_DUAL_ENABLE:
            if ((n != 1) || (p[0] > 1))
                return -EINVAL;
            pthread_mutex_lock(&state_mutex);
            state.settings.dualWatch = p[0];
            dualChanged(DUAL_EVENT_SETTINGS);
            return 0;
        case HOSTLINK_DUAL_GET:
            pthread_mutex_lock(&state_mutex);
            *respLen = dualSettings(resp);
            pthread_mutex_unlock(&state_mutex);
            return 0;
        case HOSTLINK_DUAL_SET:
            return dualSet(p, n);
        default:
            return -EINVAL;
    }
}

static void sendDualEvent(void)
{
    if (state.dualGeneration == dualGeneration)
        return;

    uint8_t *p = startEvent(HOSTLINK_EVT_DUAL_WATCH);
    pthread_mutex_lock(&state_mutex);
    dualGeneration = state.dualGeneration;
    p[0] = state.dualEvent;
    const size_t n = 1 + dualStatus(p + 1);
    pthread_mutex_unlock(&state_mutex);
    writeFrame(HEADER_BYTES + n);
}
#else
static int cmdDualWatch(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen)
{
    (void)arg;
    (void)len;
    (void)resp;
    (void)respLen;
    return -ENOTSUP;
}
#endif

#ifdef CONFIG_VOICE_RECORDER
/*
 * The recorder status, when it changed since the last event.
 */
static void sendRecorderEvent(void)
{
    const uint32_t changes = recorder_changes();

    if (changes == recorderChanges)
        return;

    recorderChanges = changes;
    uint8_t *p = startEvent(HOSTLINK_EVT_RECORDER);
    writeFrame(HEADER_BYTES + hostlink_recorderStatus(p));
}
#endif

static uint32_t framesHeard; ///< Written by the host link thread only.

uint32_t hostlink_frames(void)
{
    return framesHeard;
}

static int runCommand(const uint8_t cmd, const uint8_t *arg, const size_t len,
                      uint8_t *resp, size_t *respLen)
{
    *respLen = 0;

#ifdef CONFIG_FLASH_FS
    // Whatever the command does, it finds the file sent before complete
    if (cmd != HOSTLINK_CMD_FS_WRITE)
        hostlink_fsRelease();
#endif

    switch (cmd) {
        case HOSTLINK_CMD_PING:
            return cmdPing(resp, respLen);
        case HOSTLINK_CMD_STATUS:
            return cmdStatus(resp, respLen);
        case HOSTLINK_CMD_SET_FREQ:
            return cmdSetFreq(arg, len);
        case HOSTLINK_CMD_SET_MODE:
            return cmdSetMode(arg, len);
        case HOSTLINK_CMD_SET_DMR:
            return cmdSetDmr(arg, len);
        case HOSTLINK_CMD_CHANNEL:
            return cmdChannel(arg, len);
        case HOSTLINK_CMD_SAVE_CHANNEL:
            return cmdSaveChannel(arg, len, resp, respLen);
        case HOSTLINK_CMD_SET_POWER:
            return cmdSetPower(arg, len);
        case HOSTLINK_CMD_SET_BANDWIDTH:
            return cmdSetBandwidth(arg, len);
        case HOSTLINK_CMD_SET_EVENTS:
            return cmdSetEvents(arg, len);
        case HOSTLINK_CMD_MEMORY:
            return cmdMemory(resp, respLen);
        case HOSTLINK_CMD_BOOTLOADER:
            return cmdBootloader();
        case HOSTLINK_CMD_CRASH_REPORT:
            return cmdCrashReport(resp, respLen);
        case HOSTLINK_CMD_TRACE:
            return cmdTrace(arg, len, resp, respLen);
        case HOSTLINK_CMD_STACKS:
            return cmdStacks(resp, respLen);
        case HOSTLINK_CMD_SET_RSSI_CAL:
            return cmdSetRssiCal(arg, len);
        case HOSTLINK_CMD_SET_SQUELCH:
            return cmdSetSquelch(arg, len);
        case HOSTLINK_CMD_KEY:
            return cmdKey(arg, len);
        case HOSTLINK_CMD_SCREEN:
            return cmdScreen();
        case HOSTLINK_CMD_PTT:
            return cmdPtt(arg, len);
        case HOSTLINK_CMD_AUDIO:
            return cmdAudio(arg, len);
        case HOSTLINK_CMD_SSTV:
            return cmdSstv(arg, len, resp, respLen);
        case HOSTLINK_CMD_SEND_SMS:
            return cmdSendSms(arg, len);
        case HOSTLINK_CMD_NVM_INFO:
        case HOSTLINK_CMD_NVM_READ:
        case HOSTLINK_CMD_NVM_ERASE:
        case HOSTLINK_CMD_NVM_WRITE:
            return hostlink_nvmCommand(cmd, arg, len, resp, respLen);
        case HOSTLINK_CMD_SCAN:
            return hostlink_scanCommand(arg, len, resp, respLen);
        case HOSTLINK_CMD_DUAL_WATCH:
            return cmdDualWatch(arg, len, resp, respLen);
        case HOSTLINK_CMD_SCOPE:
            return hostlink_scopeCommand(arg, len, resp, respLen);
        case HOSTLINK_CMD_FOX_HUNT:
            return hostlink_foxCommand(arg, len, resp, respLen);
        case HOSTLINK_CMD_C6000:
            return cmdC6000(arg, len, resp, respLen);
        case HOSTLINK_CMD_M17:
            return hostlink_m17Command(arg, len, resp, respLen);
        case HOSTLINK_CMD_LOG:
            return hostlink_logCommand(arg, len, resp, respLen);
        case HOSTLINK_CMD_SHIFT:
            return hostlink_shiftCommand(arg, len, resp, respLen);
        case HOSTLINK_CMD_KISS:
            return hostlink_kissCommand(arg, len, resp, respLen);
#ifdef CONFIG_HOTSPOT
        case HOSTLINK_CMD_HOTSPOT:
            return hotspot_command(arg, len, resp, respLen);
#endif
        case HOSTLINK_CMD_SONDE:
            return hostlink_sondeCommand(arg, len, resp, respLen);
#ifdef CONFIG_OOK_RX
        case HOSTLINK_CMD_OOK_RX:
            return hostlink_ookCommand(arg, len, resp, respLen);
#endif
#ifdef CONFIG_FILE_TRANSFER
        case HOSTLINK_CMD_XFER:
            return hostlink_xferCommand(arg, len, resp, respLen);
#endif
#ifdef CONFIG_NET_CLIENTS
        case HOSTLINK_CMD_NET:
            return hostlink_netCommand(arg, len, (uint32_t)getTick(), resp,
                                       respLen);
#endif
#ifdef CONFIG_SETTINGS_INI
        case HOSTLINK_CMD_CONFIG:
            return hostlink_configCommand(arg, len, resp, respLen);
#endif
#ifdef CONFIG_VOICE_RECORDER
        case HOSTLINK_CMD_RECORDER:
            return hostlink_recorderCommand(arg, len, resp, respLen);
#endif
#ifdef CONFIG_SCRIPT
        case HOSTLINK_CMD_SCRIPT:
            return hostlink_scriptCommand(arg, len, resp, respLen);
#endif
#ifdef CONFIG_FLASH_FS
        case HOSTLINK_CMD_FS_INFO:
        case HOSTLINK_CMD_FS_LIST:
        case HOSTLINK_CMD_FS_STAT:
        case HOSTLINK_CMD_FS_READ:
        case HOSTLINK_CMD_FS_WRITE:
        case HOSTLINK_CMD_FS_REMOVE:
        case HOSTLINK_CMD_FS_MKDIR:
        case HOSTLINK_CMD_FS_RENAME:
        case HOSTLINK_CMD_FS_FORMAT:
        case HOSTLINK_CMD_FS_UNMOUNT:
            return hostlink_fsCommand(cmd, arg, len, resp, respLen);
        case HOSTLINK_CMD_CPS_READ:
            return hostlink_cpsRead(arg, len, resp, respLen);
#endif
#if defined(CONFIG_DMR) || defined(CONFIG_M17_IP)
        case HOSTLINK_CMD_SEND_DMR_DATA:
            return cmdSendDmrData(arg, len);
        case HOSTLINK_CMD_SEND_DMR_BURSTS:
            return cmdSendDmrBursts(arg, len);
#endif
        default:
            return -ENOTSUP;
    }
}

#ifdef CONFIG_SCRIPT
int hostlink_run(const uint8_t cmd, const uint8_t *arg, const size_t len)
{
    size_t respLen;

    // No frame is being built: they are written before a script gets a step
    return runCommand(cmd, arg, len, hl->frame + HEADER_BYTES + 1, &respLen);
}
#endif

/*
 * A KISS data frame, on the port with the setting kiss_serial: nothing tells
 * its sender whether it was taken.
 */
static void handleKissFrame(const size_t len)
{
    uint8_t resp[HOSTLINK_KISS_STATUS_BYTES];
    size_t respLen = 0;

    if (state.settings.kissSerial == 0)
        return;

    hl->rxFrame[0] = HOSTLINK_KISS_SEND;
    hostlink_kissCommand(hl->rxFrame, len, resp, &respLen);
}

/*
 * Commands the serial port takes, but not the network.
 */
static int refusedOnNetwork(const uint8_t cmd, const uint8_t *arg,
                            const size_t len)
{
#if defined(CONFIG_USB_NET) || defined(CONFIG_NET_SERVICES)
#ifdef CONFIG_NET_SERVICES
    if (answersAir)
        return netGuard_air(cmd, arg, len,
                            (netHostlink_readOnly() == false)
                                && (state.settings.netChange != 0)
                                && (state.settings.netAirChange != 0)) ?
                   0 :
                   -EACCES;
#endif
    if (netbridge_active()) {
        // The commands by radio without the changes are those that only read
        const bool allowed = netHostlink_readOnly() ?
                                 netGuard_air(cmd, arg, len, false) :
                                 netGuard_hostlink(cmd, arg, len);
        if (allowed == false)
            return -EACCES;
    }
#else
    (void)cmd;
    (void)arg;
    (void)len;
#endif
    return 0;
}

size_t hostlink_refuse(const uint8_t *data, const size_t len, uint8_t *out)
{
    struct slipDecoder slip;
    uint8_t frame[REFUSAL_BYTES];
    size_t frameLen = 0;

    // Decoded in place of the answer, which is not written before
    slip_initDecoder(&slip, out, len);
    for (size_t i = 0; (i < len) && (frameLen == 0); i++)
        frameLen = slip_decode(&slip, data[i]);
    if (frameLen < (HEADER_BYTES + CRC_BYTES))
        return 0;

    const size_t dataLen = frameLen - CRC_BYTES;
    const uint16_t sent = (out[dataLen] << 8) | out[dataLen + 1];
    if ((sent != crc_ccitt(out, dataLen)) || (out[0] & HOSTLINK_RESPONSE)
        || (out[0] == HOSTLINK_KISS_DATA))
        return 0;

    size_t respLen = 0;
    const bool ping = (out[0] == HOSTLINK_CMD_PING);
    frame[0] = out[0] | HOSTLINK_RESPONSE;
    frame[1] = out[1];
    frame[2] = (uint8_t)hostlink_status(ping ? 0 : -EACCES);
    if (ping)
        cmdPing(frame + HEADER_BYTES + 1, &respLen);

    const size_t total = HEADER_BYTES + 1 + respLen;
    const uint16_t crc = crc_ccitt(frame, total);
    frame[total] = crc >> 8;
    frame[total + 1] = crc & 0xFF;
    return slip_encode(frame, total + CRC_BYTES, out);
}

/*
 * A frame from the PC: run its command, answer it. KISS parameters are too
 * short for a frame of the host link, or fail the CRC.
 */
static void handleFrame(const size_t len)
{
    const uint8_t *f = hl->rxFrame;

    if (f[0] == HOSTLINK_KISS_DATA) {
#ifdef CONFIG_NET_SERVICES
        // It would be transmitted
        if (answersAir)
            return;
#endif
        handleKissFrame(len);
        return;
    }

    if (len < (HEADER_BYTES + CRC_BYTES))
        return;

    size_t dataLen = len - CRC_BYTES;
    uint16_t crc = (f[dataLen] << 8) | f[dataLen + 1];
    if ((crc != crc_ccitt(f, dataLen)) || (f[0] & HOSTLINK_RESPONSE))
        return;

    // The payload is copied out: hl->frame holds the response
    uint8_t *resp = hl->frame + HEADER_BYTES + 1;
    size_t respLen;
    int status = refusedOnNetwork(f[0], f + HEADER_BYTES,
                                  dataLen - HEADER_BYTES);
    framesHeard++;
    if (status == 0)
        status = runCommand(f[0], f + HEADER_BYTES, dataLen - HEADER_BYTES,
                            resp, &respLen);
    else
        respLen = 0;

    hl->frame[0] = f[0] | HOSTLINK_RESPONSE;
    hl->frame[1] = f[1];
    hl->frame[2] = (uint8_t)hostlink_status(status);
    writeFrame(HEADER_BYTES + 1 + respLen);
}

static void OWN_FRAME sendMessageEvent(void)
{
    long long now = getTick();
    if ((now - lastMessagePoll) < MESSAGE_POLL_MS)
        return;

    lastMessagePoll = now;
    rtxStatus_t st = rtx_getCurrentStatus();
    if (st.smsRxGeneration == messageGeneration)
        return;

    messageGeneration = st.smsRxGeneration;
    size_t textLen = strnlen(st.smsRxText, sizeof(st.smsRxText));
    uint8_t *p = startEvent(HOSTLINK_EVT_MESSAGE);
    p[0] = st.smsRxTransport;
    putLe32(p + 1, st.smsRxSource);
    putLe32(p + 5, st.smsRxDestination);
    memcpy(p + 9, st.smsRxText, textLen);
    writeFrame(HEADER_BYTES + 9 + textLen);
}

static void sendScanEvent(void)
{
    long long now = getTick();
    if ((now - lastScanPoll) < SCAN_POLL_MS)
        return;

    lastScanPoll = now;
    uint8_t *p = startEvent(HOSTLINK_EVT_SCAN);
    if (hostlink_scanEvent(p))
        writeFrame(HEADER_BYTES + HOSTLINK_SCAN_STATUS_BYTES);
}

/*
 * Flags of a received packet, enum hostlinkDataFlag.
 */
static uint8_t flagsOfPacket(const struct dmrDataPacket *pkt)
{
    uint8_t flags = pkt->group ? HOSTLINK_DATA_GROUP : 0;

    if (pkt->format == DMR_DATA_CONFIRMED)
        flags |= HOSTLINK_DATA_CONFIRMED;
    if (pkt->rate == DMR_DATA_RATE34)
        flags |= HOSTLINK_DATA_RATE34;
    else if (pkt->rate == DMR_DATA_RATE1)
        flags |= HOSTLINK_DATA_RATE1;

    return flags;
}

static void sendDataEvents(void)
{
    // Each event is built in hl->frame, out of the lock
    for (;;) {
        uint8_t *p = startEvent(HOSTLINK_EVT_DMR_DATA);
        size_t len = 0;

        pthread_mutex_lock(&mutex);
        const struct dmrDataPacket *pkt = popItem(&hl->rxPkt, sizeof(*pkt),
                                                  RX_PACKETS);
        if (pkt != NULL) {
            putLe32(p, pkt->src);
            putLe32(p + 4, pkt->dst);
            p[8] = pkt->sap;
            p[9] = flagsOfPacket(pkt);
            memcpy(p + 10, pkt->data, pkt->len);
            len = 10 + pkt->len;
        }
        pthread_mutex_unlock(&mutex);

        if ((len == 0) || (writeFrame(HEADER_BYTES + len) == false))
            break;
    }
}

static void sendSpyEvents(void)
{
    for (;;) {
        struct hostlinkSpy spy;

        pthread_mutex_lock(&mutex);
        const struct hostlinkSpy *item = popItem(&hl->spy, sizeof(*item),
                                                 SPY_FRAMES);
        if (item != NULL)
            spy = *item;
        pthread_mutex_unlock(&mutex);

        if (item == NULL)
            break;

        uint8_t *p = startEvent(HOSTLINK_EVT_SPY);
        p[0] = spy.dir;
        p[1] = spy.kind;
        putLe32(p + 2, spy.src);
        putLe32(p + 6, spy.dst);
        p[10] = spy.fid;
        p[11] = spy.info;
        memcpy(p + 12, spy.data, spy.len);
        if (writeFrame(HEADER_BYTES + 12 + spy.len) == false)
            break;
    }
}

static void sendAudioEvents(void)
{
    for (;;) {
        uint8_t *p = startEvent(HOSTLINK_EVT_AUDIO);

        pthread_mutex_lock(&mutex);
        const struct audioFrame *frame = popItem(&hl->audioRx, sizeof(*frame),
                                                 AUDIO_RX_FRAMES);
        for (size_t i = 0; (frame != NULL) && (i < HOSTLINK_AUDIO_SAMPLES); i++)
            putLe16(p + (2 * i), (uint16_t)frame->pcm[i]);
        pthread_mutex_unlock(&mutex);

        size_t len = HOSTLINK_AUDIO_SAMPLES * sizeof(int16_t);
        if ((frame == NULL) || (writeFrame(HEADER_BYTES + len) == false))
            break;
    }
}

#ifdef CONFIG_PIX_FMT_BW
#define SCREEN_FORMAT HOSTLINK_SCREEN_BW
#define ROW_BYTES (CONFIG_SCREEN_WIDTH / 8)

/*
 * One row of a 1 bpp screen: the framebuffer is a bit stream, so the row may
 * start inside a byte.
 */
static size_t encodeRow(const size_t y, uint8_t *out)
{
    const uint8_t *fb = gfx_framebuffer();

    memset(out, 0x00, ROW_BYTES);
    for (size_t x = 0; x < CONFIG_SCREEN_WIDTH; x++) {
        size_t bit = (y * CONFIG_SCREEN_WIDTH) + x;
        if (fb[bit / 8] & (1 << (bit % 8)))
            out[x / 8] |= 1 << (x % 8);
    }

    return ROW_BYTES;
}
#else
#define SCREEN_FORMAT HOSTLINK_SCREEN_RGB565_RLE
#define ROW_BYTES (CONFIG_SCREEN_WIDTH * 3) ///< Worst case, no two alike.

/*
 * One RGB565 row, run length encoded: runs of count, pixel.
 */
static size_t encodeRow(const size_t y, uint8_t *out)
{
    const uint16_t *row = (const uint16_t *)gfx_framebuffer()
                        + (y * CONFIG_SCREEN_WIDTH);
    size_t n = 0;
    size_t x = 0;

    while (x < CONFIG_SCREEN_WIDTH) {
        uint16_t pixel = row[x];
        uint8_t run = 1;
        while (((x + run) < CONFIG_SCREEN_WIDTH) && (run < RUN_MAX)
               && (row[x + run] == pixel))
            run++;

        out[n++] = run;
        putLe16(out + n, pixel);
        n += 2;
        x += run;
    }

    return n;
}
#endif

static uint16_t rowCrc(const size_t y)
{
    const uint8_t *fb = gfx_framebuffer();
#ifdef CONFIG_PIX_FMT_BW
    // Whole bytes around the row: neighbours only add spurious updates
    size_t start = (y * CONFIG_SCREEN_WIDTH) / 8;
    size_t len = (CONFIG_SCREEN_WIDTH / 8) + 1;
#else
    size_t start = y * CONFIG_SCREEN_WIDTH * sizeof(uint16_t);
    size_t len = CONFIG_SCREEN_WIDTH * sizeof(uint16_t);
#endif

    return crc_ccitt(fb + start, len);
}

/*
 * Send a screen event of rows starting at first, their pixels already in the
 * event payload.
 */
static bool flushScreen(uint8_t *p, const size_t first, const uint8_t rows,
                        const size_t used)
{
    p[0] = SCREEN_FORMAT;
    putLe16(p + 1, CONFIG_SCREEN_WIDTH);
    putLe16(p + 3, CONFIG_SCREEN_HEIGHT);
    putLe16(p + 5, first);
    p[7] = rows;
    return writeFrame(HEADER_BYTES + SCREEN_HEADER_BYTES + used);
}

/*
 * Send the screen rows that changed, consecutive ones in one event while
 * they fit.
 */
static void OWN_FRAME sendScreen(void)
{
    uint8_t row[ROW_BYTES];
    long long now = getTick();

    if ((screenDirty == false) || ((now - lastScreen) < SCREEN_PERIOD_MS))
        return;

    screenDirty = false;
    lastScreen = now;
    uint16_t *lastCrc = hl->rowCrc.items;

    uint8_t *p = startEvent(HOSTLINK_EVT_SCREEN);
    size_t used = 0;
    size_t first = 0;
    uint8_t rows = 0;

    for (size_t y = 0; y < CONFIG_SCREEN_HEIGHT; y++) {
        uint16_t crc = rowCrc(y);
        bool changed = hl->screenAll || (crc != lastCrc[y]);
        lastCrc[y] = crc;

        size_t rowLen = changed ? encodeRow(y, row) : 0;
        bool full = (used + rowLen) > SCREEN_PAYLOAD_MAX;
        if ((rows > 0) && ((changed == false) || full)) {
            if (flushScreen(p, first, rows, used) == false)
                return; // No one reads: the next update sends it all
            used = 0;
            rows = 0;
        }

        if (changed) {
            if (rows == 0)
                first = y;
            memcpy(p + SCREEN_HEADER_BYTES + used, row, rowLen);
            used += rowLen;
            rows++;
        }
    }

    if (rows > 0)
        flushScreen(p, first, rows, used);

    hl->screenAll = false;
}

/*
 * The modem's status, when its sessions changed since the last event.
 */
static void sendC6000Event(void)
{
#ifdef CONFIG_CHIP_MODEM
    long long now = getTick();
    if ((now - lastC6000Poll) < MESSAGE_POLL_MS)
        return;

    lastC6000Poll = now;
    uint8_t *p = startEvent(HOSTLINK_EVT_C6000);
    c6000Status(p);

    // Slots, underruns and halves change all along: not a reason to send
    bool changed = (memcmp(p, c6000Last, 6) != 0)
                || (memcmp(p + 14, c6000Last + 14, 4) != 0)
                || (memcmp(p + 22, c6000Last + 22, 4) != 0);
    if (changed == false)
        return;

    memcpy(c6000Last, p, sizeof(c6000Last));
    writeFrame(HEADER_BYTES + HOSTLINK_C6000_STATUS_BYTES);
#endif
}

static void sendTxDone(void)
{
    int8_t result = 0;
    bool done = false;

    pthread_mutex_lock(&mutex);
    if (hl->txDone) {
        result = hl->txResult;
        hl->txDone = false;
        done = true;
    }
    pthread_mutex_unlock(&mutex);

    // Sent whatever the event mask: the PC waits for it
    if (done) {
        uint8_t *p = startEvent(HOSTLINK_EVT_DMR_TX_DONE);
        p[0] = (uint8_t)hostlink_status(result);
        writeFrame(HEADER_BYTES + 1);
    }
}

/*
 * Picture start and end, from the receiver status: pictures are tens of
 * seconds long, far longer than the poll period. Sent whatever the mask.
 */
static void sendSstvEvents(void)
{
#if defined(CONFIG_SSTV_RX) && defined(CONFIG_PIX_FMT_RGB565)
    struct sstvRxStatus st;
    sstvRx_getStatus(&st);

    // A new picture may follow the last one at once: end it first
    if (sstvReceiving && ((st.pictures != sstvPictures) || !st.receiving)) {
        uint8_t *p = startEvent(HOSTLINK_EVT_SSTV);
        p[0] = HOSTLINK_SSTV_END;
        writeFrame(HEADER_BYTES + 1 + putSstvStatus(p + 1, &st));
        sstvReceiving = false;
    }

    if (st.pictures != sstvPictures) {
        uint8_t *p = startEvent(HOSTLINK_EVT_SSTV);
        p[0] = HOSTLINK_SSTV_START;
        writeFrame(HEADER_BYTES + 1 + putSstvStatus(p + 1, &st));
        sstvPictures = st.pictures;
        sstvReceiving = st.receiving != 0;
    }
#endif
}

/*
 * Received AX.25 frames, whatever the event mask: as events from the
 * bridge's START to its STOP, else as KISS frames if the setting is on.
 */
static void sendKissEvent(void)
{
    hostlink_kissPoll(state.settings.kissSerial != 0);
    if (hostlink_kissRaw()) {
        const size_t len = hostlink_kissEvent(hl->frame + 1);
        hl->frame[0] = HOSTLINK_KISS_DATA;
        if (len > 0)
            portWrite(hl->encoded, slip_encode(hl->frame, len + 1,
                                               hl->encoded));
        return;
    }

    const size_t n = hostlink_kissEvent(startEvent(HOSTLINK_EVT_KISS));
    if (n > 0)
        writeFrame(HEADER_BYTES + n);
}

/*
 * Events of the feature commands, each switched on by its own command.
 */
static void sendFeatureEvents(void)
{
    const long long now = getTick();
    size_t n = hostlink_scopeEvent(startEvent(HOSTLINK_EVT_SCOPE), now);
    if (n > 0)
        writeFrame(HEADER_BYTES + n);

    n = hostlink_foxEvent(startEvent(HOSTLINK_EVT_FOX_HUNT), now);
    if (n > 0)
        writeFrame(HEADER_BYTES + n);

    n = hostlink_logEvent(startEvent(HOSTLINK_EVT_LOG));
    if (n > 0)
        writeFrame(HEADER_BYTES + n);

    sendKissEvent();

#ifdef CONFIG_HOTSPOT
    n = hotspot_event(startEvent(HOSTLINK_EVT_HOTSPOT));
    if (n > 0)
        writeFrame(HEADER_BYTES + n);
#endif
}

static void *hostlinkThread(void *arg)
{
    memprof_registerThread("hostlink");
    (void)arg;
    uint8_t buf[READ_CHUNK];

    while (state.devStatus != SHUTDOWN) {
        ssize_t n = portRead(buf, sizeof(buf));
        for (ssize_t i = 0; i < n; i++) {
            size_t len = slip_decode(&hl->slip, buf[i]);
            if (len > 0)
                handleFrame(len);
        }
#ifdef CONFIG_NET_SERVICES
        answersAir = false;
#endif

        freeOldQueues();
#ifdef CONFIG_FLASH_FS
        hostlink_fsPoll(getTick());
#endif

        if (bootloaderRequested)
            enterBootloader();

        sendTxDone();
        sendSstvEvents();
        if (eventMask & HOSTLINK_EVENTS_MESSAGES)
            sendMessageEvent();
        if (eventMask & HOSTLINK_EVENTS_DMR_DATA)
            sendDataEvents();
        if (eventMask & HOSTLINK_EVENTS_SPY)
            sendSpyEvents();
        if (eventMask & HOSTLINK_EVENTS_AUDIO)
            sendAudioEvents();
        if (eventMask & HOSTLINK_EVENTS_SCREEN)
            sendScreen();
        sendFeatureEvents();
        if (eventMask & HOSTLINK_EVENTS_C6000)
            sendC6000Event();
        if (eventMask & HOSTLINK_EVENTS_SCAN)
            sendScanEvent();
#ifdef CONFIG_VOICE_RECORDER
        sendRecorderEvent();
#endif
#ifdef CONFIG_DUAL_WATCH
        if (eventMask & HOSTLINK_EVENTS_DUAL_WATCH)
            sendDualEvent();
#endif

#ifdef CONFIG_SCRIPT
        script_poll();
#endif
#ifdef CONFIG_PARROT
        relayTx_run((uint32_t)getTick());
        parrot_run((uint32_t)getTick());
        gateway_run((uint32_t)getTick());
#endif
#ifdef CONFIG_HOTSPOT
        hotspot_run((uint32_t)getTick());
#endif

        bool more = false;
#ifdef CONFIG_NET_SERVICES
        const uint32_t now = (uint32_t)getTick();
        more = netServices_run(netAir_run(now), now);
#endif
#ifdef CONFIG_NET_CLIENTS
        hostlink_netTick(now);
#endif

        // A full chunk: more commands are probably waiting (a backup keeps
        // several NVM reads in flight), read them at once
        if (n < (ssize_t)sizeof(buf))
            sleepFor(0, ((n > 0) || more) ? POLL_BUSY_MS : POLL_IDLE_MS);
    }

#ifdef CONFIG_FLASH_FS
    hostlink_fsRelease();
#endif
    memprof_finishThread();
    return NULL;
}

int hostlink_init(void)
{
#ifdef CONFIG_PARROT
    parrot_init();
    gateway_init();
#endif

    pthread_attr_t attr;

    hl = &buffers;
    slip_initDecoder(&hl->slip, hl->rxFrame, sizeof(hl->rxFrame));

    pthread_attr_init(&attr);
#ifdef _MIOSIX
    struct sched_param param;
    pthread_attr_setstack(&attr, threadMemory, sizeof(threadMemory));
    param.sched_priority = THREAD_PRIO_LOW;
    pthread_attr_setschedparam(&attr, &param);
#endif

    if (pthread_create(&thread, &attr, hostlinkThread, NULL) != 0) {
        hl = NULL;
        return -ENOMEM;
    }

    return 0;
}

bool hostlink_takeDmrTx(struct dmrDataPacket *pkt, bool *raw)
{
    bool ret = false;

    if (hl == NULL)
        return false;

    pthread_mutex_lock(&mutex);
    if (hl->txPending) {
        *pkt = hl->txPkt;
        *raw = hl->txRaw;
        hl->txPending = false;
        ret = true;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

void hostlink_dmrTxDone(const int result)
{
    if (hl == NULL)
        return;

    pthread_mutex_lock(&mutex);
    hl->txResult = result;
    hl->txDone = true;
    pthread_mutex_unlock(&mutex);
}

void hostlink_dmrRx(const struct dmrDataPacket *pkt)
{
    if ((hl == NULL) || ((eventMask & HOSTLINK_EVENTS_DMR_DATA) == 0))
        return;

    pthread_mutex_lock(&mutex);
    struct dmrDataPacket *item = pushItem(&hl->rxPkt, sizeof(*item),
                                          RX_PACKETS);
    if (item != NULL)
        *item = *pkt;
    pthread_mutex_unlock(&mutex);
}

bool hostlink_spyEnabled(void)
{
    return (hl != NULL) && ((eventMask & HOSTLINK_EVENTS_SPY) != 0);
}

void hostlink_spy(const struct hostlinkSpy *spy)
{
    if (hostlink_spyEnabled() == false)
        return;

    pthread_mutex_lock(&mutex);
    struct hostlinkSpy *item = pushItem(&hl->spy, sizeof(*item), SPY_FRAMES);
    if (item != NULL)
        *item = *spy;
    pthread_mutex_unlock(&mutex);
}

bool hostlink_ptt(void)
{
    return pttOn && ((getTick() - pttUntil) < 0);
}

bool hostlink_keysActive(void)
{
    return (getTick() - keysUntil) < 0;
}

bool hostlink_takeAudio(int16_t *pcm)
{
    if (hl == NULL)
        return false;

    pthread_mutex_lock(&mutex);
    const struct audioFrame *frame = popItem(&hl->audioTx, sizeof(*frame),
                                             AUDIO_TX_FRAMES);
    if (frame != NULL)
        memcpy(pcm, frame->pcm, sizeof(frame->pcm));
    pthread_mutex_unlock(&mutex);

    return (frame != NULL);
}

void hostlink_audioRx(const int16_t *pcm)
{
    if ((hl == NULL) || ((eventMask & HOSTLINK_EVENTS_AUDIO) == 0))
        return;

    pthread_mutex_lock(&mutex);
    struct audioFrame *frame = pushItem(&hl->audioRx, sizeof(*frame),
                                        AUDIO_RX_FRAMES);
    if (frame != NULL)
        memcpy(frame->pcm, pcm, sizeof(frame->pcm));
    pthread_mutex_unlock(&mutex);
}

void hostlink_screenUpdated(void)
{
    screenDirty = true;
}
