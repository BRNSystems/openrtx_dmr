/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_AWAY_H
#define APRS_AWAY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * When the radio leaves its channel for the APRS frequency to send a beacon,
 * and when it goes back, docs/specs/aprs-beacons.md. Pure logic, rtx thread.
 */

#define APRS_AWAY_QUIET_MS 5000U  ///< Quiet on the own channel before it.
#define APRS_AWAY_LISTEN_MS 5000U ///< Longest wait for the APRS channel.
#define APRS_AWAY_AGAIN_MS 30000U ///< After a wait in vain.

/**
 * Where the radio is.
 */
enum aprsAwayState {
    APRS_AWAY_HOME = 0,  ///< On its own channel.
    APRS_AWAY_LISTENING, ///< On the APRS frequency, waits for quiet.
    APRS_AWAY_SENDING,   ///< Sending there.
};

/**
 * State, all zero at power-on.
 */
struct aprsAway {
    uint32_t quietAt; ///< Tick since which the own channel is quiet, ms.
    uint32_t leftAt;  ///< Of the leaving.
    uint32_t vainAt;  ///< Of the end of a wait in vain.
    uint8_t state;    ///< enum aprsAwayState.
    bool quiet;       ///< quietAt is valid.
    bool vain;        ///< vainAt is valid.
};

/**
 * On the own channel, call it all the time.
 *
 * @param a: the state.
 * @param quiet: nothing is received or sent there, and no PTT is pressed.
 * @param now: tick, ms.
 * @return true when the radio may leave.
 */
bool aprsAway_mayLeave(struct aprsAway *a, const bool quiet,
                       const uint32_t now);

/**
 * The radio leaves now.
 *
 * @param a: the state.
 * @param now: tick, ms.
 */
void aprsAway_leave(struct aprsAway *a, const uint32_t now);

/**
 * On the APRS frequency, call it all the time.
 *
 * @param a: the state.
 * @param wanted: a beacon is due still, and may be sent.
 * @param sending: the radio transmits.
 * @param now: tick, ms.
 * @return true when the radio has to go back.
 */
bool aprsAway_isOver(struct aprsAway *a, const bool wanted, const bool sending,
                     const uint32_t now);

/**
 * The radio is back on its channel, or on another one of the user.
 *
 * @param a: the state.
 */
void aprsAway_back(struct aprsAway *a);

#ifdef __cplusplus
}
#endif

#endif // APRS_AWAY_H
