/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ui/ui_scan.h"
#include "ui/ui_default.h"
#include "core/event.h"
#include "core/scan.h"
#include "core/scan_list.h"
#include "core/scan_skip.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "core/utils.h"
#include <errno.h>
#include <stdio.h>

/**
 * What the entries of the scan stand for. Entry listCount, past the list,
 * is the priority channel.
 */
enum scanList {
    LIST_MEM = 0, ///< Members of the bank, or all channels.
    LIST_SCAN,    ///< Channels of the scan list of the channel.
    LIST_VFO,     ///< VFO frequencies from the lower edge, one step apart.
};

/**
 * Steps of the settings in the menu.
 */
enum scanMenuStep {
    EDGE_STEP_BIG = 1000000,  ///< Up and down move an edge by 1 MHz.
    EDGE_STEP_SMALL = 100000, ///< Left and right by 100 kHz.
    HANG_STEP_MS = 500,       ///< Hang time step.
    DWELL_STEP_MS = 1000,     ///< Dwell time step.
    LISTEN_STEP_MS = 10,      ///< Guard and listen time step.
    RESUME_COUNT = SCAN_RESUME_NEVER + 1,
    MS_PER_S = 1000,
};

static struct scan scan;
static channel_t home;         // Channel tuned when the scan started
static channel_t visit;        // Channel of entry visitPos
static uint32_t visitPos;      // Entry held in visit
static uint32_t listCount;     // Entries in the list
static freq_t lower;           // VFO: frequency of entry 0
static uint32_t step;          // VFO: step between entries
static uint32_t members[SCAN_LIST_MAX]; // Channels of the scan list
static uint16_t homeIndex;     // channel_index when the scan started
static uint16_t visitIndex;    // Channel index of visit
static uint16_t tunedIndex;    // Channel index tuned, UINT16_MAX on a VFO
static uint16_t priorityIndex; // Channel index of the priority channel
static uint8_t list;           // enum scanList
#ifdef CONFIG_SCAN
static uint8_t reportState;    // enum scanReportState last published
#endif
static bool visitValid;        // visit holds the channel of visitPos
static bool txInhibited;       // The scan disabled TX while it seeks

bool ui_scanModeBuilt(const uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return true;
#ifdef CONFIG_DMR
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return true;
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:
            return true;
#endif
#ifdef CONFIG_YSF
        case OPMODE_YSF:
            return true;
#endif
#ifdef CONFIG_NXDN
        case OPMODE_NXDN:
            return true;
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
            return true;
#endif
#ifdef CONFIG_P25
        case OPMODE_P25:
            return true;
#endif
        default:
            return false;
    }
}

/*
 * A channel the scan can visit: its mode is built and detectable, its
 * frequencies in band.
 */
static bool scannable(const channel_t *channel)
{
    if ((ui_scanModeBuilt(channel->mode) == false)
        || (scan_channelListenTime(channel) == 0))
        return false;

    return _ui_freq_check_limits(channel->rx_frequency)
        && _ui_freq_check_limits(channel->tx_frequency);
}

static int readChannel(const uint16_t index, channel_t *channel)
{
    if (cps_readChannel(channel, index) < 0)
        return -ENOENT;

    cps_checkTones(channel);
    return 0;
}

/*
 * Read the channel of a MEM entry, as the MEM screen loads it.
 */
static int readEntry(const uint32_t pos, channel_t *channel, uint16_t *index)
{
    int ch = pos;

    if (list == LIST_SCAN)
        ch = members[pos];
    else if (state.bank_enabled)
        ch = cps_readBankData(state.bank, pos);

    if ((ch < 0) || (ch >= UINT16_MAX))
        return -ENOENT;

    *index = ch;
    return readChannel(ch, channel);
}

/*
 * Load the channel of an entry, MEM or priority, into visit.
 */
static void loadVisit(const uint32_t pos)
{
    if (visitValid && (visitPos == pos))
        return;

    visitPos = pos;
    if (pos == listCount) {
        visitIndex = priorityIndex;
        visitValid = (readChannel(priorityIndex, &visit) == 0);
    } else {
        visitValid = (readEntry(pos, &visit, &visitIndex) == 0);
    }
}

static uint16_t visitListen(const uint32_t pos)
{
    loadVisit(pos);
    return visitValid ? scan_channelListenSetting(&state.settings, &visit) : 0;
}

static bool memSkip(void *ctx, uint32_t pos)
{
    (void)ctx;

    loadVisit(pos);
    return (visitValid == false) || (scannable(&visit) == false)
        || scanSkip_get(visitIndex) || scanSkip_excluded(visitIndex);
}

static uint16_t memListen(void *ctx, uint32_t pos)
{
    (void)ctx;

    return visitListen(pos);
}

static bool vfoSkip(void *ctx, uint32_t pos)
{
    (void)ctx;

    return _ui_freq_check_limits(lower + pos * step) == false;
}

static uint16_t vfoListen(void *ctx, uint32_t pos)
{
    (void)ctx;

    if (pos == listCount)
        return visitListen(pos);

    return scan_channelListenSetting(&state.settings, &home);
}

static const struct scan_ops memOps = {
    .skip = memSkip,
    .listenTime = memListen,
};

static const struct scan_ops vfoOps = {
    .skip = vfoSkip,
    .listenTime = vfoListen,
};

/*
 * Number of MEM entries: up to the first that does not read, where the MEM
 * screen stops too.
 */
static uint32_t memCount(void)
{
    uint32_t count = 0;
    uint16_t index;
    channel_t channel;

    while ((count < UINT16_MAX) && (readEntry(count, &channel, &index) == 0))
        count++;

    return count;
}

/*
 * The band of the hardware that holds a frequency, in Hz. Returns false
 * outside every band.
 */
static bool bandOf(const freq_t freq, freq_t *min, freq_t *max)
{
    const hwInfo_t *hwinfo = platform_getHwInfo();
    const freq_t vhfMin = hwinfo->vhf_minFreq * 1000000;
    const freq_t vhfMax = hwinfo->vhf_maxFreq * 1000000;
    const freq_t uhfMin = hwinfo->uhf_minFreq * 1000000;
    const freq_t uhfMax = hwinfo->uhf_maxFreq * 1000000;

    if (hwinfo->vhf_band && (freq >= vhfMin) && (freq <= vhfMax)) {
        *min = vhfMin;
        *max = vhfMax;
        return true;
    }

    if (hwinfo->uhf_band && (freq >= uhfMin) && (freq <= uhfMax)) {
        *min = uhfMin;
        *max = uhfMax;
        return true;
    }

    return false;
}

/*
 * VFO scan range: the edges of the settings when both are set, else the
 * band of the VFO frequency.
 */
static bool vfoRange(freq_t *min, freq_t *max)
{
    const freq_t low = state.settings.scanLower;
    const freq_t high = state.settings.scanUpper;

    if (_ui_freq_check_limits(low) && _ui_freq_check_limits(high)
        && (low < high)) {
        *min = low;
        *max = high;
        return true;
    }

    return bandOf(state.channel.rx_frequency, min, max);
}

static void tune(const uint32_t pos)
{
    if ((list == LIST_VFO) && (pos != listCount)) {
        const int32_t offset = (int32_t)home.tx_frequency
                             - (int32_t)home.rx_frequency;
        state.channel = home;
        state.channel.rx_frequency = lower + pos * step;
        state.channel.tx_frequency = state.channel.rx_frequency + offset;
        if (_ui_freq_check_limits(state.channel.tx_frequency) == false)
            state.channel.tx_frequency = state.channel.rx_frequency;
        tunedIndex = UINT16_MAX;
        return;
    }

    loadVisit(pos);
    state.channel = visit;
    tunedIndex = visitIndex;

    // The bank position of a channel outside the bank scan is not known
    if ((list == LIST_MEM) && (pos != listCount))
        state.channel_index = pos;
    else if ((list != LIST_VFO) && (state.bank_enabled == false))
        state.channel_index = visitIndex;
}

/*
 * Publish the scan for the host link, a new generation when its state
 * changed.
 */
static void publish(void)
{
// The report is in state only with CONFIG_SCAN
#ifdef CONFIG_SCAN
    struct scanReport *r = &state.scanReport;
    uint8_t now = SCAN_REPORT_IDLE;

    if (scan_running(&scan))
        now = scan_stopped(&scan) ? SCAN_REPORT_STOP : SCAN_REPORT_SEEK;

    if (now != reportState)
        r->generation++;

    reportState = now;
    r->state = now;
    r->flags = 0;
    if ((now != SCAN_REPORT_IDLE) && (list == LIST_VFO))
        r->flags |= SCAN_REPORT_VFO;
    if (scan_onPriority(&scan))
        r->flags |= SCAN_REPORT_PRIORITY;
    if ((now == SCAN_REPORT_IDLE) && (state.ui_screen == MAIN_MEM))
        r->flags = SCAN_REPORT_MEM_OK;
    if ((now == SCAN_REPORT_IDLE) && (state.ui_screen == MAIN_VFO))
        r->flags = SCAN_REPORT_VFO_OK;
    r->position = scan_position(&scan);
    r->rxFrequency = state.channel.rx_frequency;
    r->channel = tunedIndex;
    r->deleted = scan_deletedCount(&scan);
#endif
}

/*
 * Keep TX off while the scan seeks, on while it is stopped on a signal.
 * Only TX the scan disabled itself is enabled again.
 */
static void updateTxInhibit(bool *sync_rtx)
{
    const bool seeking = scan_running(&scan) && !scan_stopped(&scan);

    if (seeking && !txInhibited && !state.txDisable) {
        state.txDisable = true;
        txInhibited = true;
        *sync_rtx = true;
    } else if (!seeking && txInhibited) {
        state.txDisable = false;
        txInhibited = false;
        *sync_rtx = true;
    }
}

/*
 * Stay on a channel of the scan list in the bank it is in, else in the list
 * of all channels.
 */
static void enterListChannel(void)
{
    if ((tunedIndex == UINT16_MAX) || (state.bank_enabled == false))
        return;

    int channel = 0;
    for (uint16_t pos = 0; channel >= 0; pos++) {
        channel = cps_readBankData(state.bank, pos);
        if (channel == tunedIndex) {
            state.channel_index = pos;
            return;
        }
    }

    state.bank_enabled = false;
    state.channel_index = tunedIndex;
}

/*
 * End the scan: on the channel tuned if stay, else back home. Off the main
 * screen TX stays disabled, as the UI wants it there.
 */
static void finish(const bool mainScreen, const bool stay, bool *sync_rtx)
{
    scan_stop(&scan);
    if (stay == false) {
        state.channel = home;
        state.channel_index = homeIndex;
    } else if (list == LIST_SCAN) {
        enterListChannel();
    }

    if (mainScreen)
        updateTxInhibit(sync_rtx);
    else
        txInhibited = false;

    publish();
    *sync_rtx = true;
}

static void apply(const enum scanAction action, bool *sync_rtx)
{
    if (action == SCAN_TUNE) {
        tune(scan_position(&scan));
        *sync_rtx = true;
    }

    updateTxInhibit(sync_rtx);
    publish();
}

/*
 * Scan the list of the channel, unless it has none or an empty one. The
 * channel itself need not be in it.
 */
static int startList(const uint32_t now, const struct scan_config *cfg)
{
#ifdef CONFIG_FLASH_FS
    if (state.settings.scanListOff)
        return -ENOENT;

    const int count = scanList_read(state.channel.scanList_index, members,
                                    SCAN_LIST_MAX);
    if (count <= 0)
        return -ENOENT;

    int current = state.channel_index;
    if (state.bank_enabled)
        current = cps_readBankData(state.bank, state.channel_index);

    // The entry of the start is visited last
    uint32_t start = count - 1;
    for (int i = 0; i < count; i++) {
        if ((int)members[i] == current)
            start = i;
    }

    listCount = count;
    list = LIST_SCAN;
    visitValid = false;
    return scan_start(&scan, &memOps, NULL, cfg, listCount, start, now);
#else
    (void)now;
    (void)cfg;
    return -ENOENT;
#endif
}

static int startMem(const uint32_t now, const struct scan_config *cfg)
{
    list = LIST_MEM;
    listCount = memCount();
    visitValid = false;
    if (state.channel_index >= listCount)
        return -ENOENT;

    return scan_start(&scan, &memOps, NULL, cfg, listCount, state.channel_index,
                      now);
}

static int startVfo(const uint32_t now, const struct scan_config *cfg)
{
    freq_t max;
    const freq_t rx = state.channel.rx_frequency;

    list = LIST_VFO;
    visitValid = false;
    step = freq_steps[state.step_index];
    if (vfoRange(&lower, &max) == false)
        return -ENOENT;

    listCount = (max - lower) / step + 1;
    uint32_t start = 0;
    if ((rx >= lower) && (rx <= max))
        start = (rx - lower) / step;

    return scan_start(&scan, &vfoOps, NULL, cfg, listCount, start, now);
}

/*
 * Look at the priority channel of the settings, if it can be scanned.
 */
static void startPriority(const uint32_t now)
{
    if (scan_priorityChannel(&state.settings, &priorityIndex) == false)
        return;

    loadVisit(listCount);
    if ((visitValid == false) || (scannable(&visit) == false))
        return;

    scan_setPriority(&scan, state.settings.scanPriorityTime * MS_PER_S,
                     state.settings.scanPriorityOnStop, now);
}

static int start(bool *sync_rtx)
{
    struct scan_config cfg;
    const uint32_t now = getTick();
    int ret;

    // Refused during TX
    if (platform_getPttStatus() || rtx_isTransmitting())
        return -EBUSY;

    state_ownChannel();
    if (scan_channelListenTime(&state.channel) == 0)
        return -ENOTSUP;

    home = state.channel;
    homeIndex = state.channel_index;
    scan_configFromSettings(&state.settings, &cfg);

    if (state.ui_screen == MAIN_MEM)
        ret = startList(now, &cfg);
    else
        ret = startVfo(now, &cfg);

    // None of a list can be scanned: the zone
    if ((ret < 0) && (state.ui_screen == MAIN_MEM))
        ret = startMem(now, &cfg);

    if (ret < 0)
        return ret;

    startPriority(now);
    apply(SCAN_TUNE, sync_rtx);
    return 0;
}

static void deleteChannel(bool *sync_rtx)
{
    // The priority channel and a VFO frequency are left out of this scan
    // only
    if ((state.settings.scanDelete == SCAN_DELETE_POWER)
        && (tunedIndex != UINT16_MAX) && !scan_onPriority(&scan))
        scanSkip_exclude(tunedIndex, true);

    scan_delete(&scan);
    apply(scan_next(&scan, getTick()), sync_rtx);
}

bool ui_scanKey(kbd_msg_t msg, bool locked, bool *sync_rtx)
{
    const bool running = scan_running(&scan);

    if (locked)
        return running;

    if (running == false) {
        if ((msg.keys & KEY_STAR) && !msg.long_press) {
            start(sync_rtx);
            return true;
        }
        return false;
    }

    // A key release, or the long press of a key held since its press
    if ((msg.keys == 0) || msg.long_press)
        return true;

    if (msg.keys & KEY_STAR) {
        deleteChannel(sync_rtx);
        return true;
    }

    finish(true, scan_stopped(&scan), sync_rtx);
    return (msg.keys & KEY_ESC) != 0;
}

void ui_scanUpdate(bool *sync_rtx)
{
    if (scan_running(&scan) == false) {
        publish();
        return;
    }

    const bool mainScreen = (state.ui_screen == MAIN_VFO)
                         || (state.ui_screen == MAIN_MEM);
    if (mainScreen == false) {
        finish(false, scan_stopped(&scan), sync_rtx);
        return;
    }

    if (platform_getPttStatus()) {
        const bool stay = scan_stopped(&scan)
                       || (state.settings.scanPtt == SCAN_PTT_STAY);
        finish(true, stay, sync_rtx);
        return;
    }

    apply(scan_tick(&scan, getTick(), rtx_rxActivity()), sync_rtx);
}

void ui_scanHostRequest(uint32_t request, bool *sync_rtx)
{
    const bool running = scan_running(&scan);

    switch (request) {
        case SCAN_REQUEST_START_MEM:
        case SCAN_REQUEST_START_VFO: {
            const uint8_t screen = (request == SCAN_REQUEST_START_MEM) ?
                                       MAIN_MEM :
                                       MAIN_VFO;
            if ((running == false) && (state.ui_screen == screen))
                start(sync_rtx);
            break;
        }
        case SCAN_REQUEST_STOP:
            if (running)
                finish(true, scan_stopped(&scan), sync_rtx);
            break;
        case SCAN_REQUEST_DELETE:
            if (running)
                deleteChannel(sync_rtx);
            break;
        default:
            break;
    }
}

void ui_scanEnd(void)
{
    bool sync = false;

    if (scan_running(&scan))
        finish(false, scan_stopped(&scan), &sync);
}

bool ui_scanRunning(void)
{
    return scan_running(&scan);
}

bool ui_scanOnPriority(void)
{
    return scan_running(&scan) && scan_onPriority(&scan);
}

bool ui_scanChannelKey(kbd_msg_t msg, uint16_t channel)
{
    if (msg.long_press)
        return false;

    if (msg.keys & KEY_STAR) {
        if (scanSkip_excluded(channel))
            scanSkip_exclude(channel, false);
        else
            scanSkip_set(channel, !scanSkip_get(channel));
        return true;
    }

    if (msg.keys & KEY_HASH) {
        const uint16_t value = channel + 1;
        state.settings.scanPriority = (state.settings.scanPriority == value) ?
                                          0 :
                                          value;
        return true;
    }

    return false;
}

const char *ui_scanChannelMark(uint16_t channel)
{
    static const char *marks[] = { "", "x ", "- ", "P ", "Px ", "P- " };
    const bool priority = (state.settings.scanPriority == channel + 1);
    size_t mark = priority ? 3 : 0;

    if (scanSkip_excluded(channel))
        mark += 2;
    else if (scanSkip_get(channel))
        mark += 1;

    return marks[mark];
}

static uint8_t stepTime(const uint8_t value, const int dir,
                        const uint16_t stepMs, const uint16_t minMs,
                        const uint16_t maxMs)
{
    const int32_t ms = (int32_t)value * SCAN_SETTING_STEP_MS + dir * stepMs;

    if ((ms < minMs) || (ms > maxMs))
        return value;

    return ms / SCAN_SETTING_STEP_MS;
}

/*
 * Step a time setting in SCAN_TIME_UNIT_MS units by LISTEN_STEP_MS.
 */
static uint8_t stepTime10(const uint8_t value, const int dir,
                          const uint16_t minMs, const uint16_t maxMs)
{
    const int32_t ms = (int32_t)value * SCAN_TIME_UNIT_MS
                     + dir * LISTEN_STEP_MS;

    if ((ms < minMs) || (ms > maxMs))
        return value;

    return ms / SCAN_TIME_UNIT_MS;
}

static uint32_t stepEdge(const uint32_t edge, const int32_t delta,
                         const uint32_t vfoFrequency)
{
    uint32_t base = edge;

    if (_ui_freq_check_limits(base) == false)
        base = vfoFrequency - (vfoFrequency % EDGE_STEP_SMALL);

    const uint32_t moved = base + delta;
    if (_ui_freq_check_limits(moved))
        return moved;

    return base;
}

void ui_scanEditSetting(uint8_t item, kbd_msg_t msg, uint32_t vfoFrequency)
{
    settings_t *s = &state.settings;
    int dir = 0;
    int32_t delta = 0;

    if ((msg.keys & KEY_UP) || (msg.keys & KNOB_RIGHT)) {
        dir = 1;
        delta = EDGE_STEP_BIG;
    } else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_LEFT)) {
        dir = -1;
        delta = -EDGE_STEP_BIG;
    } else if (msg.keys & KEY_RIGHT) {
        dir = 1;
        delta = EDGE_STEP_SMALL;
    } else if (msg.keys & KEY_LEFT) {
        dir = -1;
        delta = -EDGE_STEP_SMALL;
    }

    switch (item) {
        case UI_SCAN_RESUME:
            if (dir != 0)
                s->scanResume = (s->scanResume + RESUME_COUNT + dir)
                              % RESUME_COUNT;
            break;
        case UI_SCAN_HANG:
            s->scanHang = stepTime(s->scanHang, dir, HANG_STEP_MS,
                                   SCAN_HANG_MIN_MS, SCAN_HANG_MAX_MS);
            break;
        case UI_SCAN_DWELL:
            s->scanDwell = stepTime(s->scanDwell, dir, DWELL_STEP_MS,
                                    SCAN_DWELL_MIN_MS, SCAN_DWELL_MAX_MS);
            break;
        case UI_SCAN_LOWER:
        case UI_SCAN_UPPER: {
            uint32_t edge = (item == UI_SCAN_LOWER) ? s->scanLower :
                                                      s->scanUpper;
            if (msg.keys & KEY_0)
                edge = 0;
            else if (delta != 0)
                edge = stepEdge(edge, delta, vfoFrequency);

            if (item == UI_SCAN_LOWER)
                s->scanLower = edge;
            else
                s->scanUpper = edge;
            break;
        }
        case UI_SCAN_PTT:
            if (dir != 0)
                s->scanPtt = (s->scanPtt == SCAN_PTT_JUMP) ? SCAN_PTT_STAY :
                                                             SCAN_PTT_JUMP;
            break;
        case UI_SCAN_DELETE:
            if (dir != 0)
                s->scanDelete = !s->scanDelete;
            break;
        case UI_SCAN_LIST:
            if (dir != 0)
                s->scanListOff = !s->scanListOff;
            break;
        case UI_SCAN_PRIORITY:
            if (msg.keys & KEY_0)
                s->scanPriority = 0;
            else if ((dir > 0) && (s->scanPriority < UINT16_MAX - 1))
                s->scanPriority++;
            else if ((dir < 0) && (s->scanPriority > 0))
                s->scanPriority--;
            break;
        case UI_SCAN_PRIORITY_ON_STOP:
            if (dir != 0)
                s->scanPriorityOnStop = !s->scanPriorityOnStop;
            break;
        case UI_SCAN_GUARD:
            s->scanGuard = stepTime10(s->scanGuard, dir, SCAN_GUARD_MIN_MS,
                                      SCAN_GUARD_MAX_MS);
            break;
        case UI_SCAN_LISTEN_FM:
        case UI_SCAN_LISTEN_TONE:
        case UI_SCAN_LISTEN_DMR:
        case UI_SCAN_LISTEN_M17:
        case UI_SCAN_LISTEN_YSF: {
            uint8_t *t = &s->scanListen[item - UI_SCAN_LISTEN_FM];
            *t = stepTime10(*t, dir, SCAN_LISTEN_MIN_MS, SCAN_LISTEN_MAX_MS);
            break;
        }
        case UI_SCAN_PRIORITY_TIME: {
            const int time = s->scanPriorityTime + dir;
            if ((time >= SCAN_PRIORITY_MIN_S) && (time <= SCAN_PRIORITY_MAX_S))
                s->scanPriorityTime = time;
            break;
        }
        default:
            break;
    }
}

void ui_scanSettingValue(char *buf, uint8_t maxLen, uint8_t item,
                         const settings_t *settings)
{
    static const char *resumeNames[] = { "Carrier", "Time", "Never" };
    static const char *pttNames[] = { "Start", "Stay" };
    static const char *deleteNames[] = { "This scan", "Power off" };
    uint32_t edge = 0;

    switch (item) {
        case UI_SCAN_RESUME:
            snprintf(
                buf, maxLen, "%s",
                resumeNames[settings->scanResume % ARRAY_SIZE(resumeNames)]);
            return;
        case UI_SCAN_HANG:
            snprintf(buf, maxLen, "%u.%us", settings->scanHang / 10,
                     settings->scanHang % 10);
            return;
        case UI_SCAN_DWELL:
            snprintf(buf, maxLen, "%u.%us", settings->scanDwell / 10,
                     settings->scanDwell % 10);
            return;
        case UI_SCAN_PTT:
            snprintf(buf, maxLen, "%s",
                     pttNames[settings->scanPtt % ARRAY_SIZE(pttNames)]);
            return;
        case UI_SCAN_DELETE:
            snprintf(buf, maxLen, "%s", deleteNames[settings->scanDelete]);
            return;
        case UI_SCAN_LIST:
            snprintf(buf, maxLen, "%s", settings->scanListOff ? "Off" : "Use");
            return;
        case UI_SCAN_PRIORITY:
            if (settings->scanPriority == 0)
                snprintf(buf, maxLen, "None");
            else
                snprintf(buf, maxLen, "%u", settings->scanPriority);
            return;
        case UI_SCAN_PRIORITY_TIME:
            snprintf(buf, maxLen, "%us", settings->scanPriorityTime);
            return;
        case UI_SCAN_PRIORITY_ON_STOP:
            snprintf(buf, maxLen, "%s",
                     settings->scanPriorityOnStop ? "Yes" : "No");
            return;
        case UI_SCAN_GUARD:
            snprintf(buf, maxLen, "%ums",
                     settings->scanGuard * SCAN_TIME_UNIT_MS);
            return;
        case UI_SCAN_LISTEN_FM:
        case UI_SCAN_LISTEN_TONE:
        case UI_SCAN_LISTEN_DMR:
        case UI_SCAN_LISTEN_M17:
        case UI_SCAN_LISTEN_YSF:
            snprintf(buf, maxLen, "%ums",
                     settings->scanListen[item - UI_SCAN_LISTEN_FM]
                         * SCAN_TIME_UNIT_MS);
            return;
        case UI_SCAN_LOWER:
            edge = settings->scanLower;
            break;
        case UI_SCAN_UPPER:
            edge = settings->scanUpper;
            break;
        default:
            buf[0] = '\0';
            return;
    }

    if (_ui_freq_check_limits(edge) == false) {
        snprintf(buf, maxLen, "Band");
        return;
    }

    snprintf(buf, maxLen, "%u.%03u", (unsigned)(edge / 1000000),
             (unsigned)((edge % 1000000) / 1000));
}
