/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/SpeedControl.hpp"

using namespace M17;

SpeedControl::SpeedControl() : peers()
{
}

SpeedControl::~SpeedControl()
{
}

const SpeedControl::Peer *SpeedControl::find(const uint32_t id,
                                             const long long now) const
{
    for (const Peer &peer : peers) {
        if ((peer.id == id) && (id != 0) && ((now - peer.at) < KEEP_MS))
            return &peer;
    }

    return nullptr;
}

enum m17Speed SpeedControl::pick(const uint32_t id, const long long now)
{
    const Peer *known = find(id, now);
    if (known != nullptr)
        return static_cast<enum m17Speed>(known->speed);

    // In place of its own old entry, or else of the oldest
    Peer *oldest = &peers[0];
    for (Peer &peer : peers) {
        if (peer.id == id) {
            oldest = &peer;
            break;
        }
        if (peer.at < oldest->at)
            oldest = &peer;
    }

    *oldest = { now, id,   M17_SPEED_NORMAL, M17_SPEED_NORMAL, 0, MIN_WAIT,
                1,   false };
    return M17_SPEED_NORMAL;
}

enum m17Speed SpeedControl::settled(const uint32_t id,
                                    const long long now) const
{
    const Peer *peer = find(id, now);
    if (peer == nullptr)
        return M17_SPEED_NORMAL;

    return static_cast<enum m17Speed>(peer->trying ? peer->base : peer->speed);
}

void SpeedControl::report(const uint32_t id, const enum m17Speed speed,
                          const size_t total, const size_t lost,
                          const long long now)
{
    Peer *peer = const_cast<Peer *>(find(id, now));
    if ((peer == nullptr) || (peer->speed != speed))
        return;

    const bool bad = (lost * BAD_SHARE) > total;
    const bool tried = peer->trying;
    peer->at = now;
    peer->trying = false;

    if (bad && tried) {
        // Later again, and then perhaps the one after it: eight levels may
        // fail where more symbols of four pass
        peer->speed = peer->base;
        peer->step = (peer->step % MAX_STEP) + 1;
        peer->wait = (peer->wait < MAX_WAIT) ? (peer->wait * 2) : MAX_WAIT;
        peer->good = 0;
        return;
    }

    if (bad) {
        const bool none = (lost >= total) || (peer->speed == M17_SPEED_NORMAL);
        peer->speed = none ? M17_SPEED_NORMAL : (peer->speed - 1);
        peer->good = 0;
        return;
    }

    if (tried) {
        peer->step = 1;
        peer->wait = MIN_WAIT;
    }

    peer->good = (lost == 0) ? (peer->good + 1) : 0;
    if (peer->good < peer->wait)
        return;

    peer->good = 0;
    uint8_t next = peer->speed + peer->step;
    if (next > FASTEST)
        next = FASTEST;
    if (next == peer->speed)
        return;

    peer->base = peer->speed;
    peer->speed = next;
    peer->trying = true;
}
