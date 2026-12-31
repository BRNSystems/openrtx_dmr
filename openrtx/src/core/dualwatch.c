/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/dualwatch.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"

static uint16_t listenOf(const struct dualwatch *dw, const uint32_t pos)
{
    if (pos == DUAL_ENTRY_HOME)
        return dw->homeListen;
    if (pos == DUAL_ENTRY_OTHER)
        return dw->otherListen;

    return dw->list[pos - DUAL_ENTRY_LIST];
}

static bool entrySkip(void *ctx, uint32_t pos)
{
    // Home is always there to come back to
    return (pos != DUAL_ENTRY_HOME) && (listenOf(ctx, pos) == 0);
}

static uint16_t entryListen(void *ctx, uint32_t pos)
{
    return listenOf(ctx, pos);
}

static const struct scan_ops entryOps = {
    .skip = entrySkip,
    .listenTime = entryListen,
};

static void goHome(struct dualwatch *dw, const uint32_t now)
{
    scan_goto(&dw->scan, DUAL_ENTRY_HOME, now);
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
    dw->busy = 0;
    dw->list = NULL;
    dw->listCount = 0;
    dw->round = DUAL_ROUND_ONE;
    dw->entry = DUAL_ENTRY_HOME;

    // Home is never skipped, so this cannot fail
    scan_start(&dw->scan, &entryOps, dw, &scanCfg, DUAL_ENTRY_LIST,
               DUAL_ENTRY_HOME, now);
    goHome(dw, now);
}

void dualwatch_setList(struct dualwatch *dw, const uint16_t *listen,
                       const uint8_t count, const uint8_t round)
{
    dw->list = listen;
    dw->listCount = (count < DUAL_LIST_MAX) ? count : DUAL_LIST_MAX;
    dw->round = round;
    dw->scan.count = DUAL_ENTRY_LIST + dw->listCount;
}

uint8_t dualwatch_entry(const struct dualwatch *dw)
{
    return dw->entry;
}

/*
 * The next entry to look at after the last one, DUAL_ENTRY_HOME for none.
 */
static uint8_t nextEntry(const struct dualwatch *dw)
{
    const uint8_t others = (uint8_t)(DUAL_ENTRY_LIST + dw->listCount - 1U);
    uint8_t entry = (dw->entry > others) ? DUAL_ENTRY_HOME : dw->entry;

    for (uint8_t i = 0; i < others; i++) {
        entry = (entry == others) ? DUAL_ENTRY_OTHER : (uint8_t)(entry + 1U);
        if (listenOf(dw, entry) != 0)
            return entry;
    }

    return DUAL_ENTRY_HOME;
}

static enum dualAction tickHome(struct dualwatch *dw, const uint32_t now,
                                const bool activity)
{
    if (activity && ((now - dw->homeAt) >= dw->cfg.guardMs))
        dw->heardAt = now;

    if (((now - dw->heardAt) < dw->cfg.quietMs)
        || ((now - dw->homeAt) < dw->cfg.intervalMs))
        return DUAL_NONE;

    const uint8_t entry = nextEntry(dw);
    if (entry == DUAL_ENTRY_HOME)
        return DUAL_NONE;

    dw->entry = entry;
    scan_goto(&dw->scan, entry, now);
    dw->state = DUAL_PEEKING;
    return DUAL_PEEK;
}

/*
 * DUAL_STAY: a peek heard a signal.
 */
static enum dualAction heardAway(struct dualwatch *dw, const uint32_t now)
{
    const uint32_t bit = 1UL << dw->entry;
    const bool first = (dw->busy & bit) == 0;

    dw->busy |= bit;
    goHome(dw, now);
    if ((dw->cfg.alert == DUAL_ALERT_EVERY)
        || (first && (dw->cfg.alert == DUAL_ALERT_ONCE)))
        return DUAL_ALERT;

    return first ? DUAL_HEARD : DUAL_HOME;
}

static enum dualAction tickAway(struct dualwatch *dw, const uint32_t now,
                                const bool activity)
{
    const enum scanAction action = scan_tick(&dw->scan, now, activity);

    if ((dw->state == DUAL_PEEKING) && scan_stopped(&dw->scan)) {
        if (dw->cfg.mode == DUAL_STAY)
            return heardAway(dw, now);

        dw->state = DUAL_HOLDING;
        return DUAL_HOLD;
    }

    if (action == SCAN_STAY)
        return DUAL_NONE;

    // The peek heard nothing, or the signal held on has gone
    if (dw->state == DUAL_PEEKING) {
        const uint8_t next = (uint8_t)scan_position(&dw->scan);

        dw->busy &= ~(1UL << dw->entry);
        if ((dw->round == DUAL_ROUND_ALL) && (next > dw->entry)) {
            dw->entry = next;
            return DUAL_PEEK;
        }
    }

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
