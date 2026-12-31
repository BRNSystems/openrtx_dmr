/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/aprs_away.h"

bool aprsAway_mayLeave(struct aprsAway *a, const bool quiet, const uint32_t now)
{
    if (a->vain && ((now - a->vainAt) >= APRS_AWAY_AGAIN_MS))
        a->vain = false;
    if (quiet && !a->quiet)
        a->quietAt = now;
    a->quiet = quiet;

    return quiet && !a->vain && ((now - a->quietAt) >= APRS_AWAY_QUIET_MS);
}

void aprsAway_leave(struct aprsAway *a, const uint32_t now)
{
    a->state = APRS_AWAY_LISTENING;
    a->leftAt = now;
}

bool aprsAway_isOver(struct aprsAway *a, const bool wanted, const bool sending,
                     const uint32_t now)
{
    if (sending) {
        a->state = APRS_AWAY_SENDING;
        return false;
    }
    if ((a->state == APRS_AWAY_SENDING) || !wanted)
        return true;
    if ((now - a->leftAt) < APRS_AWAY_LISTEN_MS)
        return false;

    a->vain = true;
    a->vainAt = now;
    return true;
}

void aprsAway_back(struct aprsAway *a)
{
    a->state = APRS_AWAY_HOME;
    a->quiet = false;
}
