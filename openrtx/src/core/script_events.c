/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/script_events.h"
#include "core/data_heard.h"
#include "core/eventlog.h"
#include "core/gps.h"
#include "core/input.h"
#include "core/memory_profiling.h"
#include "core/ook_rx.h"
#include "core/over_report.h"
#include "core/recorder.h"
#include "core/scan.h"
#include "core/script_cmd.h"
#include "core/settings_table.h"
#include "core/sstv_file.h"
#include "core/sstv_save.h"
#include "core/state.h"
#include "core/utils.h"
#include "core/xfer.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#define OVER_RECORDS 2U   ///< Of the event log, looked at in one go.
#define SWITCH_READINGS 3 ///< Before the power switch counts as off.
#define CENTURY 2000
#define MS_PER_S 1000

/*
 * Values of the event standby.
 */
enum standbyValue {
    STANDBY_LIT = 0,
    STANDBY_DARK,
    STANDBY_ENDS, ///< The radio powers down in a few minutes.
};

#ifdef CONFIG_SELCALL
BUILD_ASSERT(sizeof(((struct scriptWatch *)0)->caller)
                 == sizeof(((rtxStatus_t *)0)->fmRxId),
             callerIsWhole);
#endif

static const char *const transportNames[] = {
    [SMS_TRANSPORT_RTTY] = "rtty",
    [SMS_TRANSPORT_POCSAG] = "pocsag",
    [SMS_TRANSPORT_APRS] = "aprs",
    [SMS_TRANSPORT_DMR] = "dmr",
    [SMS_TRANSPORT_CW] = "cw",
    [SMS_TRANSPORT_HELL] = "hell",
    [SMS_TRANSPORT_DTMF] = "dtmf",
    [SMS_TRANSPORT_M17] = "m17",
    [SMS_TRANSPORT_DMR_STANDARD] = "dmr",
    [SMS_TRANSPORT_DMR_ETSI] = "dmr",
    [SMS_TRANSPORT_DMR_HYTERA] = "dmr",
    [SMS_TRANSPORT_DMR_DEFINED] = "dmr",
    [SMS_TRANSPORT_MESH] = "mesh",
    [SMS_TRANSPORT_WEATHER] = "weather",
    [SMS_TRANSPORT_SELCALL] = "selcall",
    [SMS_TRANSPORT_DSC] = "dsc",
    [SMS_TRANSPORT_BEACON] = "beacon",
    [SMS_TRANSPORT_FLEX] = "flex",
};

/*
 * Names of the keys, enum key bit by bit, as rtxctl.py has them.
 */
static const char *const keyNames[] = {
    "0",    "1",    "2",    "3",     "4",   "5",  "6",    "7",     "8",
    "9",    "star", "hash", "enter", "esc", "up", "down", "left",  "right",
    "moni", "f1",   "f2",   "f3",    "f4",  "f5", "f6",   "volup", "voldown",
};

/*
 * Copy a text off the air, which may lack its NUL.
 */
static void copyText(char *dst, const size_t size, const char *src,
                     const size_t srcSize)
{
    const size_t room = (srcSize < size) ? srcSize : (size - 1);
    const size_t len = strnlen(src, room);

    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void addSimple(struct scriptEvents *events, const uint8_t type,
                      const int32_t value)
{
    const struct scriptEvent event = {
        .type = type,
        .value = value,
        .freq = rtx_getRxFrequency(),
        .rssi = rtx_getRssi(),
    };

    script_addEvent(events, &event);
}

/*
 * Whether a digital call is received; with an event, whose it is.
 */
static bool callOf(const rtxStatus_t *st, struct scriptEvent *event)
{
    if (st->opStatus != RX)
        return false;

    switch (st->opMode) {
#ifdef CONFIG_DMR
        case OPMODE_DMR:
        case OPMODE_DMR2:
            event->from = st->dmrRxSrc;
            event->to = st->dmrRxDst;
            copyText(event->text, sizeof(event->text), st->dmrRxAlias,
                     sizeof(st->dmrRxAlias));
            return st->dmrRxActive != 0;
#endif
#ifdef CONFIG_YSF
        case OPMODE_YSF:
            copyText(event->fromCall, sizeof(event->fromCall), st->ysfRxSrc,
                     sizeof(st->ysfRxSrc));
            copyText(event->toCall, sizeof(event->toCall), st->ysfRxDst,
                     sizeof(st->ysfRxDst));
            return st->ysfRxActive != 0;
#endif
#ifdef CONFIG_NXDN
        case OPMODE_NXDN:
            event->from = st->nxdnRxSrc;
            event->to = st->nxdnRxDst;
            return st->nxdnRxActive != 0;
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
            copyText(event->fromCall, sizeof(event->fromCall), st->dstarRxMy,
                     sizeof(st->dstarRxMy));
            copyText(event->toCall, sizeof(event->toCall), st->dstarRxUr,
                     sizeof(st->dstarRxUr));
            copyText(event->text, sizeof(event->text), st->dstarRxText,
                     sizeof(st->dstarRxText));
            return st->dstarRxActive != 0;
#endif
#ifdef CONFIG_P25
        case OPMODE_P25:
            event->from = st->p25RxSrc;
            event->to = st->p25RxDst;
            return st->p25RxActive && (st->p25RxSrc != 0);
#endif
        case OPMODE_M17:
            copyText(event->fromCall, sizeof(event->fromCall), st->M17_src,
                     sizeof(st->M17_src));
            copyText(event->toCall, sizeof(event->toCall), st->M17_dst,
                     sizeof(st->M17_dst));
            copyText(event->text, sizeof(event->text), st->M17_meta_text,
                     sizeof(st->M17_meta_text));
            return st->lsfOk;
        default:
            return false;
    }
}

static void pollCall(struct scriptWatch *w, struct scriptEvents *events,
                     const rtxStatus_t *st)
{
    struct scriptEvent event = {
        .kind = scriptCmd_modeName(st->opMode),
        .freq = st->rxFrequency,
        .rssi = rtx_getRssi(),
    };
    const bool call = callOf(st, &event);

    if (call == w->call)
        return;

    w->call = call;
    event.type = call ? SCRIPT_EVT_CALL : SCRIPT_EVT_CALL_END;
    script_addEvent(events, &event);
}

static void pollMessage(struct scriptWatch *w, struct scriptEvents *events,
                        const rtxStatus_t *st)
{
    if (st->smsRxGeneration == w->messages)
        return;

    w->messages = st->smsRxGeneration;
    struct scriptEvent event = {
        .type = SCRIPT_EVT_MESSAGE,
        .from = st->smsRxSource,
        .to = st->smsRxDestination,
        .freq = st->rxFrequency,
        .rssi = rtx_getRssi(),
    };
    if (st->smsRxTransport < ARRAY_SIZE(transportNames))
        event.kind = transportNames[st->smsRxTransport];
    copyText(event.text, sizeof(event.text), st->smsRxText,
             sizeof(st->smsRxText));

    // Kept from an older message where the transport has none
    if ((st->smsRxTransport == SMS_TRANSPORT_APRS)
        || (st->smsRxTransport == SMS_TRANSPORT_M17)
        || (st->smsRxTransport == SMS_TRANSPORT_WEATHER)
        || (st->smsRxTransport == SMS_TRANSPORT_DSC)
        || (st->smsRxTransport == SMS_TRANSPORT_BEACON)) {
        copyText(event.fromCall, sizeof(event.fromCall), st->smsRxSourceCall,
                 sizeof(st->smsRxSourceCall));
        copyText(event.toCall, sizeof(event.toCall), st->smsRxDestinationCall,
                 sizeof(st->smsRxDestinationCall));
    }
    script_addEvent(events, &event);
}

/*
 * The last one heard: of two since the last look the first is left out.
 */
static void pollOok(struct scriptWatch *w, struct scriptEvents *events,
                    const rtxStatus_t *st)
{
#ifdef CONFIG_OOK_RX
    const uint32_t generation = ookRx_generation();
    struct ookHeard heard;

    if (generation == w->ook)
        return;

    w->ook = generation;
    if ((generation == 0) || (ookRx_get(0, &heard) < 0))
        return;

    char text[OOK_RX_TEXT_SIZE];
    ookMessage_describe(&heard.message, text, sizeof(text));

    struct scriptEvent event = {
        .type = SCRIPT_EVT_OOK,
        .from = heard.message.id,
        .freq = st->rxFrequency,
        .rssi = rtx_getRssi(),
        .kind = ookKind_name(heard.message.kind),
    };
    if ((heard.message.flags & OOK_HAS_TEMPERATURE) != 0)
        event.value = heard.message.temperature;
    copyText(event.text, sizeof(event.text), text, sizeof(text));
    script_addEvent(events, &event);
#else
    (void)w;
    (void)events;
    (void)st;
#endif
}

static void pollStation(struct scriptWatch *w, struct scriptEvents *events,
                        const rtxStatus_t *st)
{
#ifdef CONFIG_APRS
    if (st->aprsHeardGeneration == w->stations)
        return;

    w->stations = st->aprsHeardGeneration;
    struct scriptEvent event = {
        .type = SCRIPT_EVT_APRS,
        .freq = st->rxFrequency,
        .rssi = rtx_getRssi(),
    };
    copyText(event.fromCall, sizeof(event.fromCall), st->aprsHeard.callsign,
             sizeof(st->aprsHeard.callsign));
    copyText(event.text, sizeof(event.text), st->aprsHeard.comment,
             sizeof(st->aprsHeard.comment));
    script_addEvent(events, &event);
#else
    (void)w;
    (void)events;
    (void)st;
#endif
}

static void pollCaller(struct scriptWatch *w, struct scriptEvents *events,
                       const rtxStatus_t *st)
{
#ifdef CONFIG_SELCALL
    if (memcmp(w->caller, st->fmRxId, sizeof(w->caller)) == 0)
        return;

    memcpy(w->caller, st->fmRxId, sizeof(w->caller));
    if (w->caller[0] == '\0')
        return;

    struct scriptEvent event = {
        .type = SCRIPT_EVT_CALLER,
        .freq = st->rxFrequency,
        .rssi = rtx_getRssi(),
    };
    copyText(event.text, sizeof(event.text), w->caller, sizeof(w->caller));
    script_addEvent(events, &event);
#else
    (void)w;
    (void)events;
    (void)st;
#endif
}

/*
 * A frame of its own: the copy of the rtx status is large.
 */
static void __attribute__((noinline))
pollRtx(struct scriptWatch *w, struct scriptEvents *events, const bool first)
{
    const rtxStatus_t st = rtx_getCurrentStatus();

    if (first) {
        w->messages = st.smsRxGeneration;
#ifdef CONFIG_OOK_RX
        w->ook = ookRx_generation();
#endif
#ifdef CONFIG_APRS
        w->stations = st.aprsHeardGeneration;
#endif
        return;
    }

    pollCall(w, events, &st);
    pollMessage(w, events, &st);
    pollStation(w, events, &st);
    pollOok(w, events, &st);
    pollCaller(w, events, &st);
}

static void pollAir(struct scriptWatch *w, struct scriptEvents *events)
{
    const bool tx = rtx_isTransmitting();
    const bool signal = !tx && (rtx_rxSquelchOpen() || rtx_rxActivity());

    if (signal != w->signal) {
        w->signal = signal;
        addSimple(events, signal ? SCRIPT_EVT_SIGNAL : SCRIPT_EVT_SIGNAL_END,
                  0);
    }
    if (tx != w->tx) {
        w->tx = tx;
        const struct scriptEvent event = {
            .type = tx ? SCRIPT_EVT_TX : SCRIPT_EVT_TX_END,
            .freq = rtx_getTxFrequency(),
        };
        script_addEvent(events, &event);
    }
}

/*
 * What the UI and device threads keep in the state.
 */
static void pollState(struct scriptWatch *w, struct scriptEvents *events)
{
    pthread_mutex_lock(&state_mutex);
    const uint32_t freq = state.channel.rx_frequency;
    const uint8_t mode = state.channel.mode;
    const uint8_t charge = state.charge;
    const bool fix = gps_hasPosition(&state.gps_data);
#ifdef CONFIG_SCAN
    const struct scanReport scan = state.scanReport;
#endif
#ifdef CONFIG_DUAL_WATCH
    const uint8_t dual = state.dualGeneration;
    const uint8_t dualEvent = state.dualEvent;
#endif
    pthread_mutex_unlock(&state_mutex);

    if ((freq != w->freq) || (mode != w->mode)) {
        w->freq = freq;
        w->mode = mode;
        const struct scriptEvent event = {
            .type = SCRIPT_EVT_CHANNEL,
            .freq = freq,
            .kind = scriptCmd_modeName(mode),
        };
        script_addEvent(events, &event);
    }
    if (charge != w->charge) {
        w->charge = charge;
        addSimple(events, SCRIPT_EVT_BATTERY, charge);
    }
    if (fix != w->fix) {
        w->fix = fix;
        addSimple(events, fix ? SCRIPT_EVT_GPS_FIX : SCRIPT_EVT_GPS_LOST, 0);
    }
#ifdef CONFIG_SCAN
    if (scan.generation != w->scan) {
        w->scan = scan.generation;
        const struct scriptEvent event = {
            .type = SCRIPT_EVT_SCAN,
            .value = scan.state,
            .freq = scan.rxFrequency,
            .rssi = rtx_getRssi(),
        };
        script_addEvent(events, &event);
    }
#endif
#ifdef CONFIG_DUAL_WATCH
    if (dual != w->dual) {
        w->dual = dual;
        addSimple(events, SCRIPT_EVT_DUAL, dualEvent);
    }
#endif
}

static void pollRecorder(struct scriptWatch *w, struct scriptEvents *events)
{
#ifdef CONFIG_VOICE_RECORDER
    const uint32_t changes = recorder_changes();
    if (changes == w->recorder)
        return;

    w->recorder = changes;
    struct recorderStatus st;
    recorder_getStatus(&st);
    if (st.state == w->recorderState)
        return;

    w->recorderState = st.state;
    struct scriptEvent event = {
        .type = SCRIPT_EVT_RECORD,
        .value = st.state,
    };
    copyText(event.text, sizeof(event.text), st.name, sizeof(st.name));
    script_addEvent(events, &event);
#else
    (void)w;
    (void)events;
#endif
}

/*
 * The newest reception among the records since the last look.
 */
static void pollOvers(struct scriptWatch *w, struct scriptEvents *events)
{
#ifdef CONFIG_EVENT_LOG
    struct eventRecord recs[OVER_RECORDS];
    const uint32_t appended = eventlog_appended();
    const uint32_t behind = appended - w->overs;

    if (behind == 0)
        return;

    w->overs = appended;
    const size_t count =
        eventlog_read(0, recs, (behind < OVER_RECORDS) ? behind : OVER_RECORDS);
    const struct eventRecord *over = overReport_newest(recs, count);
    if (over == NULL)
        return;

    struct scriptEvent event = {
        .type = SCRIPT_EVT_OVER,
        .value = over->duration,
        .freq = over->frequency & ~EVENTLOG_CONVERTER,
        .rssi = over->level,
        .kind = scriptCmd_modeName(over->mode),
    };
    copyText(event.fromCall, sizeof(event.fromCall), over->src,
             sizeof(over->src));
    copyText(event.toCall, sizeof(event.toCall), over->dst, sizeof(over->dst));

    char line[OVER_REPORT_LINE_SIZE];
    overReport_line(line, sizeof(line), over);
    copyText(event.text, sizeof(event.text), line, sizeof(line));
    script_addEvent(events, &event);
#else
    (void)w;
    (void)events;
#endif
}

/*
 * A file received or sent, or a transfer that failed.
 */
static void pollFiles(struct scriptWatch *w, struct scriptEvents *events)
{
#ifdef CONFIG_FILE_TRANSFER
    struct xferStatus st;

    xfer_status(&st);
    if (st.generation == w->files)
        return;

    w->files = st.generation;
    const bool sent = (st.direction == XFER_SEND);
    struct scriptEvent event = {
        .type = SCRIPT_EVT_FILE,
        .value = st.error,
        .from = sent ? 0 : st.peer,
        .to = sent ? st.peer : 0,
        .freq = rtx_getRxFrequency(),
        .rssi = rtx_getRssi(),
        .kind = sent ? "sent" : "received",
    };
    if ((st.state == FILEXFER_FAILED) && (st.error == 0))
        event.value = -EIO;
    if (sent || (event.value != 0))
        copyText(event.text, sizeof(event.text), st.name, sizeof(st.name));
    else
        snprintf(event.text, sizeof(event.text), "%s/%s", XFER_INBOX, st.name);
    script_addEvent(events, &event);
#else
    (void)w;
    (void)events;
#endif
}

static void pollPictures(struct scriptWatch *w, struct scriptEvents *events)
{
#ifdef CONFIG_SSTV_SAVE
    struct scriptEvent event = {
        .type = SCRIPT_EVT_PICTURE,
        .freq = rtx_getRxFrequency(),
        .rssi = rtx_getRssi(),
    };
    char name[SSTV_FILE_NAME_MAX + 1];
    const uint16_t saved = sstvSave_last(name, &event.kind);
    if (saved == w->pictures)
        return;

    w->pictures = saved;
    snprintf(event.text, sizeof(event.text), "%s/%s", SSTV_FILE_DIR, name);
    script_addEvent(events, &event);
#else
    (void)w;
    (void)events;
#endif
}

/*
 * The last one heard: of two since the last look the first is left out.
 */
static void pollData(struct scriptWatch *w, struct scriptEvents *events)
{
    struct dataHeard heard;

    dataHeard_last(&heard);
    if (heard.generation == w->data)
        return;

    w->data = heard.generation;
    struct scriptEvent event = {
        .type = SCRIPT_EVT_DATA,
        .value = heard.len,
        .from = heard.from,
        .to = heard.to,
        .freq = rtx_getRxFrequency(),
        .rssi = rtx_getRssi(),
        .kind = heard.kind,
    };
    copyText(event.fromCall, sizeof(event.fromCall), heard.fromCall,
             sizeof(heard.fromCall));
    copyText(event.toCall, sizeof(event.toCall), heard.toCall,
             sizeof(heard.toCall));
    dataHeard_hex(&heard, event.text, sizeof(event.text));
    script_addEvent(events, &event);
}

/*
 * What there is already is no event.
 */
static void initHeard(struct scriptWatch *w)
{
    struct dataHeard heard;
#ifdef CONFIG_FILE_TRANSFER
    struct xferStatus st;

    xfer_status(&st);
    w->files = st.generation;
#endif
#ifdef CONFIG_SSTV_SAVE
    char name[SSTV_FILE_NAME_MAX + 1];
    const char *kind;

    w->pictures = sstvSave_last(name, &kind);
#endif
    dataHeard_last(&heard);
    w->data = heard.generation;
}

static void pollSwitch(struct scriptWatch *w, struct scriptEvents *events)
{
    if (platform_pwrButtonStatus()) {
        w->switchOff = 0;
        if (w->off)
            addSimple(events, SCRIPT_EVT_POWER_ON, 0);
        w->off = false;
        return;
    }

    if (w->off)
        return;
    w->switchOff++;
    if (w->switchOff == SWITCH_READINGS) {
        w->off = true;
        addSimple(events, SCRIPT_EVT_POWER_OFF, 0);
    }
}

static uint8_t standbyNow(void)
{
    if (!state.standby)
        return STANDBY_LIT;

    return state.standbyEnds ? STANDBY_ENDS : STANDBY_DARK;
}

static void pollStandby(struct scriptWatch *w, struct scriptEvents *events)
{
    const uint8_t standby = standbyNow();
    if (standby == w->standby)
        return;

    w->standby = standby;
    addSimple(events, SCRIPT_EVT_STANDBY, standby);
}

void scriptEvents_init(struct scriptWatch *w)
{
    memset(w, 0, sizeof(*w));
    pollRtx(w, NULL, true);

    pthread_mutex_lock(&state_mutex);
    w->freq = state.channel.rx_frequency;
    w->mode = state.channel.mode;
    w->charge = state.charge;
    w->fix = gps_hasPosition(&state.gps_data);
#ifdef CONFIG_SCAN
    w->scan = state.scanReport.generation;
#endif
#ifdef CONFIG_DUAL_WATCH
    w->dual = state.dualGeneration;
#endif
    pthread_mutex_unlock(&state_mutex);
#ifdef CONFIG_VOICE_RECORDER
    w->recorder = recorder_changes();
#endif
#ifdef CONFIG_EVENT_LOG
    w->overs = eventlog_appended();
#endif
    initHeard(w);
    w->standby = standbyNow();
    w->tx = rtx_isTransmitting();
    w->signal = rtx_rxSquelchOpen() || rtx_rxActivity();
}

void scriptEvents_poll(struct scriptWatch *w, struct scriptEvents *events)
{
    pollAir(w, events);
    pollRtx(w, events, false);
    pollState(w, events);
    pollRecorder(w, events);
    pollOvers(w, events);
    pollFiles(w, events);
    pollPictures(w, events);
    pollData(w, events);
    pollSwitch(w, events);
    pollStandby(w, events);
}

void scriptEvents_key(struct scriptEvents *events, const uint32_t keys,
                      const bool longPress)
{
    for (size_t i = 0; i < ARRAY_SIZE(keyNames); i++) {
        if ((keys & (1UL << i)) == 0)
            continue;

        struct scriptEvent event = {
            .type = SCRIPT_EVT_KEY,
            .value = longPress ? 1 : 0,
        };
        copyText(event.text, sizeof(event.text), keyNames[i],
                 sizeof(event.text));
        script_addEvent(events, &event);
    }
}

static datetime_t localTime(void)
{
    return utcToLocalTime(state.time, state.settings.utc_timezone);
}

uint16_t scriptEvents_minute(void)
{
    pthread_mutex_lock(&state_mutex);
    const datetime_t t = localTime();
    pthread_mutex_unlock(&state_mutex);

    return t.hour * 60 + t.minute;
}

static int32_t timeField(const uint8_t field)
{
    const datetime_t t = localTime();

    switch (field) {
        case SCRIPT_FIELD_HOUR:
            return t.hour;
        case SCRIPT_FIELD_MINUTE:
            return t.minute;
        case SCRIPT_FIELD_SECOND:
            return t.second;
        case SCRIPT_FIELD_DAY:
            return t.date;
        case SCRIPT_FIELD_MONTH:
            return t.month;
        case SCRIPT_FIELD_YEAR:
            return CENTURY + t.year;
        default:
            return t.day;
    }
}

static int32_t gpsField(const uint8_t field)
{
    const gps_t *gps = &state.gps_data;

    switch (field) {
        case SCRIPT_FIELD_FIX:
            return gps_hasPosition(gps) ? 1 : 0;
        case SCRIPT_FIELD_LAT:
            return gps->latitude;
        case SCRIPT_FIELD_LON:
            return gps->longitude;
        case SCRIPT_FIELD_ALTITUDE:
            return gps->altitude;
        case SCRIPT_FIELD_SPEED:
            return gps->speed;
        default:
            return gps->satellites_in_view;
    }
}

static int32_t radioField(const uint8_t field)
{
    switch (field) {
        case SCRIPT_FIELD_RSSI:
            return rtx_getRssi();
        case SCRIPT_FIELD_FREQ:
            return (int32_t)state.channel.rx_frequency;
        case SCRIPT_FIELD_TXFREQ:
            return (int32_t)state.channel.tx_frequency;
        case SCRIPT_FIELD_POWER:
            return (int32_t)state.channel.power;
        case SCRIPT_FIELD_CHANNEL:
            return state.channel_index + 1;
        case SCRIPT_FIELD_VOLUME:
            return state.volume;
        case SCRIPT_FIELD_CHARGE:
            return state.charge;
        case SCRIPT_FIELD_BATTERY:
            return state.v_bat;
        case SCRIPT_FIELD_TX:
            return rtx_isTransmitting() ? 1 : 0;
#ifdef CONFIG_SCAN
        case SCRIPT_FIELD_SCAN:
            return state.scanReport.state;
#endif
        case SCRIPT_FIELD_UPTIME:
            return (int32_t)(getTick() / MS_PER_S);
        case SCRIPT_FIELD_HEAP:
            return (int32_t)getCurrentFreeHeap();
        default:
            return 0;
    }
}

void scriptEvents_field(const uint8_t field, struct scriptValue *value)
{
    pthread_mutex_lock(&state_mutex);
    if (field == SCRIPT_FIELD_MODE)
        script_setText(value, scriptCmd_modeName(state.channel.mode));
    else if ((field >= SCRIPT_FIELD_HOUR) && (field <= SCRIPT_FIELD_WEEKDAY))
        script_setNumber(value, timeField(field));
    else if ((field >= SCRIPT_FIELD_FIX) && (field <= SCRIPT_FIELD_SATS))
        script_setNumber(value, gpsField(field));
    else
        script_setNumber(value, radioField(field));
    pthread_mutex_unlock(&state_mutex);
}

void scriptEvents_setting(const uint16_t id, struct scriptValue *value)
{
    const struct settingInfo *info = settings_info(id);
    int64_t number;

    pthread_mutex_lock(&state_mutex);
    if (settings_getNumber(&state.settings, id, &number) == 0) {
        script_setNumber(value, (int32_t)number);
    } else {
        copyText(value->text, sizeof(value->text),
                 (const char *)settings_getData(&state.settings, id),
                 info->max);
        value->isText = true;
    }
    pthread_mutex_unlock(&state_mutex);
}
