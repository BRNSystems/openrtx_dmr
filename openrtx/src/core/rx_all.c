/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/rx_all.h"
#include "rtx/rtx.h"

static const uint16_t holdMs[RX_ALL_HOLDS] = {
    [RX_ALL_HOLD_1S] = 1000,
    [RX_ALL_HOLD_3S] = 3000,
    [RX_ALL_HOLD_5S] = 5000,
    [RX_ALL_HOLD_10S] = 10000,
};

static const uint16_t fmMs[RX_ALL_FMS] = {
    [RX_ALL_FM_OFF] = 0,
    [RX_ALL_FM_500MS] = 500,
    [RX_ALL_FM_1S] = 1000,
    [RX_ALL_FM_2S] = 2000,
};

bool rxAll_isFor(const uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
        case OPMODE_DMR:
        case OPMODE_DMR2:
        case OPMODE_M17:
        case OPMODE_YSF:
        case OPMODE_NXDN:
        case OPMODE_DSTAR:
        case OPMODE_P25:
            return true;
        default:
            return false;
    }
}

static void tune(struct rxAll *all, const uint8_t mode, const uint32_t now)
{
    all->mode = mode;
    all->heardAt = now;
    all->quietAt = now;
    all->deafSince = now;
    all->wasHeard = false;
    all->isSure = false;
    all->wasUsed = false;
}

static void noteFm(struct rxAll *all, const uint32_t now)
{
    all->wasFm = true;
    all->fmAt = now;
}

void rxAll_start(struct rxAll *all, const uint8_t home, const uint32_t now)
{
    all->home = home;
    all->deaf = OPMODE_NONE;
    all->wasFm = false;
    all->fmAt = now;
    tune(all, OPMODE_DETECT, now);
}

/*
 * Whether a signal that has no digital mode has been there long enough.
 */
static bool isFm(const struct rxAll *all, const struct rxAllInput *in,
                 const uint32_t now)
{
    if ((in->fm == RX_ALL_FM_OFF) || (in->fm >= RX_ALL_FMS)
        || (all->deaf == OPMODE_FM))
        return false;

    // The other station answers in FM as well
    const uint32_t hold = holdMs[in->hold % RX_ALL_HOLDS];
    const bool again = all->wasFm && ((now - all->fmAt) < hold);
    const uint32_t wait = again ? RX_ALL_FM_AGAIN_MS : fmMs[in->fm];

    return (now - all->quietAt) >= wait;
}

static void search(struct rxAll *all, const struct rxAllInput *in,
                   const uint32_t now)
{
    if (in->found != OPMODE_NONE) {
        // DMR with the vocoder of the channel
        const bool isHome = rtx_isDmrMode(in->found)
                         && rtx_isDmrMode(all->home);
        const uint8_t mode = isHome ? all->home : in->found;

        // Found again on the same signal: right, though it says nothing, as
        // a repeater without a call
        const bool isSure = (mode == all->deaf);
        all->wasFm = false;
        tune(all, mode, now);
        all->isSure = isSure;
        return;
    }

    if (in->carrier == false) {
        all->quietAt = now;
        all->deaf = OPMODE_NONE;
    } else if (isFm(all, in, now)) {
        tune(all, OPMODE_FM, now);
    }
}

static void receive(struct rxAll *all, const struct rxAllInput *in,
                    const uint32_t now)
{
    if (in->heard) {
        all->heardAt = now;
        all->deafSince = now;
        all->wasHeard = true;
        all->wasUsed = false;
        if (all->mode == OPMODE_FM)
            noteFm(all, now);
        return;
    }

    if (in->carrier == false) {
        all->deafSince = now;
        // FM would play what comes next, whatever it is. An answer to the
        // user is in the same mode
        const uint32_t hold = all->wasHeard ? holdMs[in->hold % RX_ALL_HOLDS] :
                                              RX_ALL_DEAF_MS;
        const bool leaves = (all->mode == OPMODE_FM) && !all->wasUsed;
        if (leaves || ((now - all->heardAt) >= hold))
            tune(all, OPMODE_DETECT, now);
        return;
    }

    // Kept while it lasts, and the hold time after it
    if (all->isSure) {
        all->heardAt = now;
        all->wasHeard = true;
        return;
    }

    if ((now - all->deafSince) >= RX_ALL_DEAF_MS) {
        all->deaf = all->mode;
        tune(all, OPMODE_DETECT, now);
    }
}

uint8_t rxAll_update(struct rxAll *all, const struct rxAllInput *in,
                     const uint32_t now)
{
    if (in->used) {
        // The answer comes in the mode of the channel
        tune(all, all->home, now);
        all->wasHeard = true;
        all->wasUsed = true;
        all->deaf = OPMODE_NONE;
        if (all->home == OPMODE_FM)
            noteFm(all, now);
    } else if (all->mode == OPMODE_DETECT) {
        search(all, in, now);
    } else {
        receive(all, in, now);
    }

    return all->mode;
}
