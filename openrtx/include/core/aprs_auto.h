/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_AUTO_H
#define APRS_AUTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/data/ax25.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the APRS mode transmits by itself, docs/specs/aprs-auto.md:
 * acknowledgements, beacons and the SOS beacon. Decides when and writes the
 * information field, without hardware. rtx thread.
 */

#define APRS_AUTO_LOOK_MS 250U        ///< Between two looks at the channel.
#define APRS_AUTO_SETTLE_MS 10000U    ///< In the mode before a beacon.
#define APRS_AUTO_MOVE_MS 30000U      ///< Least time between two beacons.
#define APRS_AUTO_SOS_MS 60000U       ///< Between two SOS beacons.
#define APRS_AUTO_SOS_WAIT_MS 10000U  ///< SOS: longest wait for quiet.
#define APRS_AUTO_ACK_KEEP_MS 30000U  ///< An acknowledgement waits this long.
#define APRS_AUTO_ACK_AGAIN_MS 30000U ///< Between two for the same message.
#define APRS_AUTO_REPEAT_MS 600000U   ///< A message again is a repeat.
#define APRS_AUTO_INFO_SIZE 64U       ///< Information field, with the NUL.
#define APRS_AUTO_CALL_SIZE 10U       ///< Callsign and SSID, with the NUL.
#define APRS_AUTO_ID_SIZE 6U          ///< Message number, with the NUL.

/**
 * What to transmit.
 */
enum aprsAutoTask {
    APRS_AUTO_NONE = 0,
    APRS_AUTO_ACK,
    APRS_AUTO_BEACON,
    APRS_AUTO_SOS,
};

/**
 * What is wanted now: the settings, less what a TX inhibit blocks.
 */
struct aprsAutoWant {
    int32_t latitude;  ///< Microdegrees, with hasPosition.
    int32_t longitude; ///< Microdegrees.
    uint8_t beacon;    ///< Setting aprs_beacon.
    uint8_t move;      ///< Setting aprs_move.
    bool ack;
    bool sos;
    bool hasPosition;
};

/**
 * State, all zero at power-on.
 */
struct aprsAuto {
    uint32_t entered;     ///< Tick at which the mode was entered, ms.
    uint32_t looked;      ///< Of the last look.
    uint32_t beaconAt;    ///< Of the last beacon.
    uint32_t sosAt;       ///< Of the last SOS, or of its start.
    uint32_t messageAt;   ///< Of the last message.
    uint32_t ackAt;       ///< Of the last acknowledgement.
    uint32_t messageHash; ///< Of the last message, its sender and number.
    int32_t latitude;     ///< Of the last beacon.
    int32_t longitude;
    char to[APRS_AUTO_CALL_SIZE]; ///< Sender of the last message.
    char id[APRS_AUTO_ID_SIZE];   ///< Its number.
    bool messageKnown;            ///< messageHash and messageAt are valid.
    bool ackWaits;                ///< The message is to be acknowledged.
    bool ackKnown;                ///< ackAt is valid, for this message.
    bool beaconKnown;             ///< beaconAt and the position are valid.
    bool sosOn;                   ///< The SOS runs.
    bool sosKnown;                ///< One was sent.
    bool quiet;                   ///< At the last look.
};

/**
 * The mode was entered.
 *
 * @param a: the state.
 * @param now: tick, ms.
 */
void aprsAuto_enter(struct aprsAuto *a, const uint32_t now);

/**
 * Note a message to the own callsign. One with a number waits to be
 * acknowledged.
 *
 * @param a: the state.
 * @param from: callsign and SSID of the sender.
 * @param information: AX.25 information field, a valid message.
 * @param length: its length.
 * @param now: tick, ms.
 * @return true if it is a repeat of the last message.
 */
bool aprsAuto_message(struct aprsAuto *a, const char *from,
                      const uint8_t *information, const size_t length,
                      const uint32_t now);

/**
 * What to transmit now. Call it often, it looks every APRS_AUTO_LOOK_MS.
 *
 * @param a: the state.
 * @param want: what is wanted.
 * @param quiet: nobody transmits on the channel.
 * @param now: tick, ms.
 * @return enum aprsAutoTask; call aprsAuto_sent() with it.
 */
enum aprsAutoTask aprsAuto_next(struct aprsAuto *a,
                                const struct aprsAutoWant *want,
                                const bool quiet, const uint32_t now);

/**
 * Write the information field of a frame.
 *
 * @param a: the state.
 * @param task: what is sent.
 * @param want: what is wanted, with the position.
 * @param info: filled, APRS_AUTO_INFO_SIZE bytes.
 * @return its length, 0 if there is nothing to send.
 */
size_t aprsAuto_format(const struct aprsAuto *a, const enum aprsAutoTask task,
                       const struct aprsAutoWant *want, char *info);

/**
 * Account for a transmission, or for one that could not be started.
 *
 * @param a: the state.
 * @param task: what was sent.
 * @param want: what was wanted.
 * @param now: tick, ms.
 */
void aprsAuto_sent(struct aprsAuto *a, const enum aprsAutoTask task,
                   const struct aprsAutoWant *want, const uint32_t now);

/**
 * Digipeater path of these frames.
 *
 * @param choice: setting aprs_path.
 * @param path: filled.
 */
void aprsAuto_path(const uint8_t choice, struct ax25_path *path);

#ifdef __cplusplus
}
#endif

#endif // APRS_AUTO_H
