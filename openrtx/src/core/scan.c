/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/scan.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include <errno.h>

enum scanState {
    SCAN_IDLE = 0, ///< No scan.
    SCAN_SEEK,     ///< Looking for a signal on the tuned entry.
    SCAN_HOLD,     ///< Stopped on a signal.
};

static bool deleted(const struct scan *s, const uint32_t pos)
{
    for (uint8_t i = 0; i < s->nDeleted; i++) {
        if (s->deleted[i] == pos)
            return true;
    }

    return false;
}

static bool usable(const struct scan *s, const uint32_t pos)
{
    return (deleted(s, pos) == false) && (s->ops->skip(s->ctx, pos) == false);
}

/*
 * Tune an entry and start looking for a signal on it.
 */
static void seek(struct scan *s, const uint32_t pos, const uint32_t now)
{
    s->position = pos;
    s->tunedAt = now;
    s->listenMs = s->ops->listenTime(s->ctx, pos);
    s->state = SCAN_SEEK;
}

/*
 * The usable entry after the tuned one, wrapping round, the tuned one last.
 * Returns false when there is none.
 */
static bool following(const struct scan *s, uint32_t *next)
{
    uint32_t pos = s->position;

    for (uint32_t i = 0; i < s->count; i++) {
        pos = (pos + 1 < s->count) ? (pos + 1) : 0;
        if (usable(s, pos)) {
            *next = pos;
            return true;
        }
    }

    return false;
}

int scan_start(struct scan *s, const struct scan_ops *ops, void *ctx,
               const struct scan_config *cfg, uint32_t count, uint32_t home,
               uint32_t now)
{
    if ((count == 0) || (home >= count))
        return -EINVAL;

    s->ops = ops;
    s->ctx = ctx;
    s->cfg = *cfg;
    s->count = count;
    s->home = home;
    s->position = home;
    s->nDeleted = 0;
    s->state = SCAN_IDLE;
    s->priorityMs = 0;
    s->onPriority = false;

    uint32_t first;
    if (following(s, &first) == false)
        return -ENOENT;

    seek(s, first, now);
    return 0;
}

void scan_stop(struct scan *s)
{
    s->state = SCAN_IDLE;
}

/*
 * Leave the priority entry: the list entry tuned before it is current again.
 */
static void leavePriority(struct scan *s, const uint32_t now)
{
    s->onPriority = false;
    s->position = s->returnPos;
    s->priorityAt = now;
}

enum scanAction scan_next(struct scan *s, uint32_t now)
{
    if (s->state == SCAN_IDLE)
        return SCAN_END;

    // Moving on from the priority entry: from where the scan was before
    const bool wasPriority = s->onPriority;
    if (wasPriority)
        leavePriority(s, now);

    uint32_t next;
    if (following(s, &next) == false) {
        s->state = SCAN_IDLE;
        return SCAN_END;
    }

    const bool moved = wasPriority || (next != s->position);
    seek(s, next, now);

    return moved ? SCAN_TUNE : SCAN_STAY;
}

void scan_goto(struct scan *s, uint32_t pos, uint32_t now)
{
    s->onPriority = false;
    seek(s, pos, now);
}

void scan_setPriority(struct scan *s, uint16_t intervalMs, bool onStop,
                      uint32_t now)
{
    s->priorityMs = intervalMs;
    s->priorityOnStop = onStop;
    s->priorityAt = now;
}

bool scan_onPriority(const struct scan *s)
{
    return s->onPriority;
}

static bool priorityDue(const struct scan *s, const uint32_t now)
{
    return (s->priorityMs != 0) && (s->onPriority == false)
        && ((now - s->priorityAt) >= s->priorityMs);
}

/*
 * Tune the priority entry, remembering where the scan was.
 */
static enum scanAction peekPriority(struct scan *s, const uint32_t now)
{
    s->returnPos = s->position;
    s->returnHold = (s->state == SCAN_HOLD);
    seek(s, s->count, now);
    s->onPriority = true;
    return SCAN_TUNE;
}

/*
 * Nothing on the priority entry: back to the stop it interrupted, its
 * timers moved on by the time spent away, or on to the next entry.
 */
static enum scanAction returnFromPriority(struct scan *s, const uint32_t now)
{
    if (s->returnHold == false)
        return scan_next(s, now);

    s->heardAt += now - s->tunedAt;
    leavePriority(s, now);
    s->state = SCAN_HOLD;
    return SCAN_TUNE;
}

int scan_delete(struct scan *s)
{
    if (s->onPriority) {
        s->priorityMs = 0;
        return 0;
    }

    if (deleted(s, s->position))
        return 0;

    if (s->nDeleted >= SCAN_MAX_DELETED)
        return -ENOSPC;

    s->deleted[s->nDeleted] = s->position;
    s->nDeleted++;
    return 0;
}

static enum scanAction tickSeek(struct scan *s, const uint32_t now,
                                const bool activity)
{
    const uint32_t elapsed = now - s->tunedAt;

    if (elapsed < s->cfg.guardMs)
        return SCAN_STAY;

    if (activity) {
        if (s->cfg.resume == SCAN_RESUME_NEVER) {
            s->state = SCAN_IDLE;
            return SCAN_END;
        }

        s->state = SCAN_HOLD;
        s->heardAt = now;
        return SCAN_STAY;
    }

    if (elapsed < ((uint32_t)s->cfg.guardMs + s->listenMs))
        return SCAN_STAY;

    if (s->onPriority)
        return returnFromPriority(s, now);

    if (priorityDue(s, now))
        return peekPriority(s, now);

    return scan_next(s, now);
}

static enum scanAction tickHold(struct scan *s, const uint32_t now,
                                const bool activity)
{
    uint32_t wait = s->cfg.dwellMs;

    if (s->cfg.resume == SCAN_RESUME_CARRIER) {
        if (activity)
            s->heardAt = now;
        wait = s->cfg.hangMs;
    }

    if ((now - s->heardAt) >= wait)
        return scan_next(s, now);

    if (s->priorityOnStop && priorityDue(s, now))
        return peekPriority(s, now);

    return SCAN_STAY;
}

enum scanAction scan_tick(struct scan *s, uint32_t now, bool activity)
{
    switch (s->state) {
        case SCAN_SEEK:
            return tickSeek(s, now, activity);
        case SCAN_HOLD:
            return tickHold(s, now, activity);
        default:
            return SCAN_END;
    }
}

bool scan_running(const struct scan *s)
{
    return s->state != SCAN_IDLE;
}

bool scan_stopped(const struct scan *s)
{
    return s->state == SCAN_HOLD;
}

uint32_t scan_position(const struct scan *s)
{
    return s->position;
}

uint32_t scan_home(const struct scan *s)
{
    return s->home;
}

uint8_t scan_deletedCount(const struct scan *s)
{
    return s->nDeleted;
}

uint16_t scan_listenTime(uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return SCAN_LISTEN_FM_MS;
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return SCAN_LISTEN_DMR_MS;
        case OPMODE_M17:
            return SCAN_LISTEN_M17_MS;
        case OPMODE_YSF:
            return SCAN_LISTEN_YSF_MS;
        case OPMODE_NXDN:
            return SCAN_LISTEN_NXDN_MS;
        case OPMODE_DSTAR:
            return SCAN_LISTEN_DSTAR_MS;
        case OPMODE_P25:
            return SCAN_LISTEN_P25_MS;
        default:
            return 0;
    }
}

/*
 * The listen kind of a channel, -ENOENT for a mode the scan cannot detect.
 */
static int listenKind(const channel_t *channel)
{
    switch (channel->mode) {
        case OPMODE_FM:
            return (channel->fm.rxToneEn == 1) ? SCAN_LISTEN_KIND_TONE :
                                                 SCAN_LISTEN_KIND_FM;
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return SCAN_LISTEN_KIND_DMR;
        case OPMODE_M17:
            return SCAN_LISTEN_KIND_M17;
        case OPMODE_YSF:
        case OPMODE_NXDN:
            return SCAN_LISTEN_KIND_YSF;
        default:
            return -ENOENT;
    }
}

uint16_t scan_channelListenSetting(const settings_t *settings,
                                   const channel_t *channel)
{
    const int kind = listenKind(channel);

    if (kind < 0)
        return 0;

    return settings->scanListen[kind] * SCAN_TIME_UNIT_MS;
}

uint16_t scan_channelListenTime(const channel_t *channel)
{
    if ((channel->mode == OPMODE_FM) && (channel->fm.rxToneEn == 1))
        return SCAN_LISTEN_TONE_MS;

    return scan_listenTime(channel->mode);
}

/*
 * A time setting in SCAN_SETTING_STEP_MS units, or its default when out of
 * range.
 */
static uint8_t checkTime(const uint8_t value, const uint16_t minMs,
                         const uint16_t maxMs, const uint16_t defaultMs)
{
    const uint32_t ms = (uint32_t)value * SCAN_SETTING_STEP_MS;

    if ((ms < minMs) || (ms > maxMs))
        return defaultMs / SCAN_SETTING_STEP_MS;

    return value;
}

void scan_checkSettings(settings_t *settings)
{
    // Erased: the PTT bit of the same byte is erased too
    if (settings->scanResume > SCAN_RESUME_NEVER) {
        settings->scanResume = SCAN_RESUME_CARRIER;
        settings->scanPtt = SCAN_PTT_JUMP;
        settings->scanPriorityOnStop = 1;
        settings->scanDelete = SCAN_DELETE_SCAN;
        settings->scanListOff = 0;
    }

    if ((settings->scanGuard < SCAN_GUARD_MIN_MS / SCAN_TIME_UNIT_MS)
        || (settings->scanGuard > SCAN_GUARD_MAX_MS / SCAN_TIME_UNIT_MS))
        settings->scanGuard = SCAN_GUARD_MS / SCAN_TIME_UNIT_MS;

    static const uint16_t listenDefaults[SCAN_LISTEN_SLOTS] = {
        [SCAN_LISTEN_KIND_FM] = SCAN_LISTEN_FM_MS,
        [SCAN_LISTEN_KIND_TONE] = SCAN_LISTEN_TONE_MS,
        [SCAN_LISTEN_KIND_DMR] = SCAN_LISTEN_DMR_MS,
        [SCAN_LISTEN_KIND_M17] = SCAN_LISTEN_M17_MS,
        [SCAN_LISTEN_KIND_YSF] = SCAN_LISTEN_YSF_MS,
    };
    for (size_t i = 0; i < ARRAY_SIZE(settings->scanListen); i++) {
        const uint8_t value = settings->scanListen[i];
        if ((value < SCAN_LISTEN_MIN_MS / SCAN_TIME_UNIT_MS)
            || (value > SCAN_LISTEN_MAX_MS / SCAN_TIME_UNIT_MS))
            settings->scanListen[i] = listenDefaults[i] / SCAN_TIME_UNIT_MS;
    }

    if (settings->scanPriority == UINT16_MAX)
        settings->scanPriority = 0;

    if ((settings->scanPriorityTime < SCAN_PRIORITY_MIN_S)
        || (settings->scanPriorityTime > SCAN_PRIORITY_MAX_S))
        settings->scanPriorityTime = SCAN_PRIORITY_DEFAULT_S;

    for (size_t i = 0; i < ARRAY_SIZE(settings->scanSkip); i++) {
        if (settings->scanSkip[i] == UINT16_MAX)
            settings->scanSkip[i] = 0;
    }

    settings->scanHang = checkTime(settings->scanHang, SCAN_HANG_MIN_MS,
                                   SCAN_HANG_MAX_MS, SCAN_HANG_DEFAULT_MS);
    settings->scanDwell = checkTime(settings->scanDwell, SCAN_DWELL_MIN_MS,
                                    SCAN_DWELL_MAX_MS, SCAN_DWELL_DEFAULT_MS);
}

bool scan_priorityChannel(const settings_t *settings, uint16_t *channel)
{
    if (settings->scanPriority == 0)
        return false;

    *channel = settings->scanPriority - 1;
    return true;
}

void scan_configFromSettings(const settings_t *settings,
                             struct scan_config *cfg)
{
    cfg->guardMs = settings->scanGuard * SCAN_TIME_UNIT_MS;
    cfg->hangMs = settings->scanHang * SCAN_SETTING_STEP_MS;
    cfg->dwellMs = settings->scanDwell * SCAN_SETTING_STEP_MS;
    cfg->resume = settings->scanResume;
}
