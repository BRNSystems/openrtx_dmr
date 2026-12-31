/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/dualwatch.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"

/**
 * Entries of the two-entry scan list.
 */
enum dualEntry {
    ENTRY_HOME = 0,
    ENTRY_OTHER = 1,
    ENTRY_COUNT = 2,
};

static bool entrySkip(void *ctx, uint32_t pos)
{
    const struct dualwatch *dw = ctx;

    // Home is always there to come back to
    return (pos == ENTRY_OTHER) && (dw->otherListen == 0);
}

static uint16_t entryListen(void *ctx, uint32_t pos)
{
    const struct dualwatch *dw = ctx;

    return (pos == ENTRY_HOME) ? dw->homeListen : dw->otherListen;
}

static const struct scan_ops entryOps = {
    .skip = entrySkip,
    .listenTime = entryListen,
};

static void goHome(struct dualwatch *dw, const uint32_t now)
{
    scan_goto(&dw->scan, ENTRY_HOME, now);
    dw->state = DUAL_AT_HOME;
    dw->homeAt = now;
}

void dualwatch_start(struct dualwatch *dw, const struct dualwatch_config *cfg,
                     uint16_t homeListen, uint16_t otherListen, uint32_t now)
{
    const struct scan_config scanCfg = {
        .guardMs = cfg->guardMs,
        .hangMs = cfg->hangMs,
        .dwellMs = cfg->hangMs,
        .resume = SCAN_RESUME_CARRIER,
    };

    dw->cfg = *cfg;
    dw->homeListen = homeListen;
    dw->otherListen = otherListen;
    dw->heardAt = now;
    dw->otherBusy = false;

    // Home is never skipped, so this cannot fail
    scan_start(&dw->scan, &entryOps, dw, &scanCfg, ENTRY_COUNT, ENTRY_HOME,
               now);
    goHome(dw, now);
}

static enum dualAction tickHome(struct dualwatch *dw, const uint32_t now,
                                const bool activity)
{
    if (activity && ((now - dw->homeAt) >= dw->cfg.guardMs))
        dw->heardAt = now;

    if (dw->otherListen == 0)
        return DUAL_NONE;

    if (((now - dw->heardAt) < dw->cfg.quietMs)
        || ((now - dw->homeAt) < dw->cfg.intervalMs))
        return DUAL_NONE;

    scan_goto(&dw->scan, ENTRY_OTHER, now);
    dw->state = DUAL_PEEKING;
    return DUAL_PEEK;
}

static enum dualAction tickAway(struct dualwatch *dw, const uint32_t now,
                                const bool activity)
{
    const enum scanAction action = scan_tick(&dw->scan, now, activity);

    if ((dw->state == DUAL_PEEKING) && scan_stopped(&dw->scan)) {
        if (dw->cfg.mode == DUAL_STAY) {
            bool alert = (dw->cfg.alert == DUAL_ALERT_EVERY);
            if (dw->cfg.alert == DUAL_ALERT_ONCE)
                alert = (dw->otherBusy == false);
            const bool first = (dw->otherBusy == false);
            dw->otherBusy = true;
            goHome(dw, now);
            if (alert)
                return DUAL_ALERT;
            return first ? DUAL_HEARD : DUAL_HOME;
        }

        dw->state = DUAL_HOLDING;
        return DUAL_HOLD;
    }

    if ((action == SCAN_STAY) || (scan_position(&dw->scan) != ENTRY_HOME))
        return DUAL_NONE;

    // The peek heard nothing, or the signal held on has gone
    if (dw->state == DUAL_PEEKING)
        dw->otherBusy = false;

    goHome(dw, now);
    return DUAL_HOME;
}

enum dualAction dualwatch_tick(struct dualwatch *dw, uint32_t now,
                               bool activity)
{
    if (dw->state == DUAL_AT_HOME)
        return tickHome(dw, now, activity);

    return tickAway(dw, now, activity);
}

enum dualAction dualwatch_home(struct dualwatch *dw, uint32_t now)
{
    const bool away = (dw->state != DUAL_AT_HOME);

    if (away)
        goHome(dw, now);

    dw->heardAt = now;
    return away ? DUAL_HOME : DUAL_NONE;
}

uint8_t dualwatch_state(const struct dualwatch *dw)
{
    return dw->state;
}

bool dualwatch_sameReception(const channel_t *a, const channel_t *b)
{
    if ((a->rx_frequency != b->rx_frequency) || (a->mode != b->mode))
        return false;

    switch (a->mode) {
        case OPMODE_FM:
            return (a->fm.rxToneEn == b->fm.rxToneEn)
                && ((a->fm.rxToneEn == 0)
                    || ((a->fm.rxToneType == b->fm.rxToneType)
                        && (a->fm.rxTone == b->fm.rxTone)));
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return a->dmr.rxColorCode == b->dmr.rxColorCode;
        default:
            return true;
    }
}

uint16_t dualwatch_listenTime(const settings_t *settings,
                              const channel_t *other, const channel_t *home)
{
    if (dualwatch_sameReception(other, home))
        return 0;

    return scan_channelListenSetting(settings, other);
}

/*
 * A time setting in DUAL_SETTING_STEP_MS units, or its default when out of
 * range.
 */
static uint8_t checkTime(const uint8_t value, const uint16_t minMs,
                         const uint16_t maxMs, const uint16_t defaultMs)
{
    const uint32_t ms = (uint32_t)value * DUAL_SETTING_STEP_MS;

    if ((ms < minMs) || (ms > maxMs))
        return defaultMs / DUAL_SETTING_STEP_MS;

    return value;
}

static bool inBand(const freq_t freq)
{
    const hwInfo_t *hw = platform_getHwInfo();
    const uint32_t mhz = freq / 1000000;
    const bool vhf = hw->vhf_band && (mhz >= hw->vhf_minFreq)
                  && (mhz < hw->vhf_maxFreq);
    const bool uhf = hw->uhf_band && (mhz >= hw->uhf_minFreq)
                  && (mhz < hw->uhf_maxFreq);

    return vhf || uhf;
}

void dualwatch_checkSettings(settings_t *settings)
{
    const channel_t *vfo = &settings->dualVfoB;

    settings->dualQuiet = checkTime(settings->dualQuiet, DUAL_QUIET_MIN_MS,
                                    DUAL_QUIET_MAX_MS, DUAL_QUIET_DEFAULT_MS);
    settings->dualInterval =
        checkTime(settings->dualInterval, DUAL_INTERVAL_MIN_MS,
                  DUAL_INTERVAL_MAX_MS, DUAL_INTERVAL_DEFAULT_MS);
    settings->dualHang = checkTime(settings->dualHang, DUAL_HANG_MIN_MS,
                                   DUAL_HANG_MAX_MS, DUAL_HANG_DEFAULT_MS);

    const uint32_t guardMs = (uint32_t)settings->dualGuard * DUAL_GUARD_STEP_MS;
    if ((guardMs < DUAL_GUARD_MIN_MS) || (guardMs > DUAL_GUARD_MAX_MS))
        settings->dualGuard = DUAL_GUARD_DEFAULT_MS / DUAL_GUARD_STEP_MS;

    if (settings->dualAlert > DUAL_ALERT_NEVER)
        settings->dualAlert = DUAL_ALERT_ONCE;

    const bool modeOk = (vfo->mode <= OPMODE_YSF) || (vfo->mode == OPMODE_NXDN)
                     || (vfo->mode == OPMODE_DSTAR)
                     || (vfo->mode == OPMODE_P25);
    if ((vfo->mode == OPMODE_NONE) || (modeOk == false)
        || (inBand(vfo->rx_frequency) == false)
        || (inBand(vfo->tx_frequency) == false)) {
        settings->dualVfoB = cps_getDefaultChannel();
    }
}

void dualwatch_configFromSettings(const settings_t *settings,
                                  struct dualwatch_config *cfg)
{
    cfg->quietMs = settings->dualQuiet * DUAL_SETTING_STEP_MS;
    cfg->intervalMs = settings->dualInterval * DUAL_SETTING_STEP_MS;
    cfg->guardMs = settings->dualGuard * DUAL_GUARD_STEP_MS;
    cfg->hangMs = settings->dualHang * DUAL_SETTING_STEP_MS;
    cfg->mode = settings->dualMode;
    cfg->alert = settings->dualAlert;
}
