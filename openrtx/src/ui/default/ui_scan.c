/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ui/ui_scan.h"
#include "ui/ui_default.h"
#include "core/scan.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "core/utils.h"
#include <errno.h>
#include <stdio.h>

/**
 * What the entries of the scan stand for.
 */
enum scanList {
    LIST_MEM = 0, ///< Members of the bank, or all channels.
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
    RESUME_COUNT = SCAN_RESUME_NEVER + 1,
};

static struct scan scan;
static channel_t home;     // Channel tuned when the scan started
static channel_t visit;    // MEM: channel read by the last skip check
static uint32_t visitPos;  // MEM: entry held in visit
static freq_t lower;       // VFO: frequency of entry 0
static uint32_t step;      // VFO: step between entries
static uint16_t homeIndex; // MEM: channel_index when the scan started
static uint8_t list;       // enum scanList
static bool visitValid;    // MEM: visit holds a channel
static bool txInhibited;   // The scan disabled TX while it seeks

static bool modeBuilt(const uint8_t mode)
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
        default:
            return false;
    }
}

/*
 * Read the channel of a MEM entry, as the MEM screen loads it.
 */
static int readEntry(const uint32_t pos, channel_t *channel)
{
    int index = pos;

    if (state.bank_enabled)
        index = cps_readBankData(state.bank, pos);

    if (index < 0)
        return -ENOENT;

    if (cps_readChannel(channel, index) < 0)
        return -ENOENT;

    cps_checkTones(channel);
    return 0;
}

static bool memSkip(void *ctx, uint32_t pos)
{
    (void)ctx;

    visitPos = pos;
    visitValid = (readEntry(pos, &visit) == 0);
    if (visitValid == false)
        return true;

    if ((modeBuilt(visit.mode) == false)
        || (scan_channelListenTime(&visit) == 0))
        return true;

    return (_ui_freq_check_limits(visit.rx_frequency) == false)
        || (_ui_freq_check_limits(visit.tx_frequency) == false);
}

static uint16_t memListen(void *ctx, uint32_t pos)
{
    (void)ctx;

    if ((visitValid == false) || (visitPos != pos))
        visitValid = (readEntry(pos, &visit) == 0);

    return scan_channelListenTime(&visit);
}

static bool vfoSkip(void *ctx, uint32_t pos)
{
    (void)ctx;

    return _ui_freq_check_limits(lower + pos * step) == false;
}

static uint16_t vfoListen(void *ctx, uint32_t pos)
{
    (void)ctx;
    (void)pos;

    return scan_channelListenTime(&home);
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
    channel_t channel;

    while ((count < UINT16_MAX) && (readEntry(count, &channel) == 0))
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
    if (list == LIST_VFO) {
        const int32_t offset = (int32_t)home.tx_frequency
                             - (int32_t)home.rx_frequency;
        state.channel.rx_frequency = lower + pos * step;
        state.channel.tx_frequency = state.channel.rx_frequency + offset;
        if (_ui_freq_check_limits(state.channel.tx_frequency) == false)
            state.channel.tx_frequency = state.channel.rx_frequency;
        return;
    }

    if ((visitValid == false) || (visitPos != pos))
        visitValid = (readEntry(pos, &visit) == 0);

    state.channel = visit;
    state.channel_index = pos;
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
 * End the scan: on the channel it is stopped on, else back home. Off the
 * main screen TX stays disabled, as the UI wants it there.
 */
static void finish(const bool mainScreen, bool *sync_rtx)
{
    const bool stay = scan_stopped(&scan);

    scan_stop(&scan);
    if (stay == false) {
        state.channel = home;
        state.channel_index = homeIndex;
    }

    if (mainScreen)
        updateTxInhibit(sync_rtx);
    else
        txInhibited = false;

    *sync_rtx = true;
}

static void apply(const enum scanAction action, bool *sync_rtx)
{
    if (action == SCAN_TUNE) {
        tune(scan_position(&scan));
        *sync_rtx = true;
    }

    updateTxInhibit(sync_rtx);
}

static int startMem(const uint32_t now, const struct scan_config *cfg)
{
    const uint32_t count = memCount();

    list = LIST_MEM;
    visitValid = false;
    if (state.channel_index >= count)
        return -ENOENT;

    return scan_start(&scan, &memOps, NULL, cfg, count, state.channel_index,
                      now);
}

static int startVfo(const uint32_t now, const struct scan_config *cfg)
{
    freq_t max;
    const freq_t rx = state.channel.rx_frequency;

    list = LIST_VFO;
    step = freq_steps[state.step_index];
    if (vfoRange(&lower, &max) == false)
        return -ENOENT;

    const uint32_t count = (max - lower) / step + 1;
    uint32_t start = 0;
    if ((rx >= lower) && (rx <= max))
        start = (rx - lower) / step;

    return scan_start(&scan, &vfoOps, NULL, cfg, count, start, now);
}

static void start(bool *sync_rtx)
{
    struct scan_config cfg;
    const uint32_t now = getTick();
    int ret;

    // Refused during TX
    if (platform_getPttStatus() || rtx_isTransmitting())
        return;

    if (scan_channelListenTime(&state.channel) == 0)
        return;

    home = state.channel;
    homeIndex = state.channel_index;
    scan_configFromSettings(&state.settings, &cfg);

    if (state.ui_screen == MAIN_MEM)
        ret = startMem(now, &cfg);
    else
        ret = startVfo(now, &cfg);

    if (ret < 0)
        return;

    apply(SCAN_TUNE, sync_rtx);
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
        scan_delete(&scan);
        apply(scan_next(&scan, getTick()), sync_rtx);
        return true;
    }

    finish(true, sync_rtx);
    return (msg.keys & KEY_ESC) != 0;
}

void ui_scanUpdate(bool *sync_rtx)
{
    if (scan_running(&scan) == false)
        return;

    const bool mainScreen = (state.ui_screen == MAIN_VFO)
                         || (state.ui_screen == MAIN_MEM);
    if ((mainScreen == false) || platform_getPttStatus()) {
        finish(mainScreen, sync_rtx);
        return;
    }

    apply(scan_tick(&scan, getTick(), rtx_rxActivity()), sync_rtx);
}

bool ui_scanRunning(void)
{
    return scan_running(&scan);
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
        default:
            break;
    }
}

void ui_scanSettingValue(char *buf, uint8_t maxLen, uint8_t item,
                         const settings_t *settings)
{
    static const char *resumeNames[] = { "Carrier", "Time", "Never" };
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
