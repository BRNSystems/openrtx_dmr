/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BEACON406_H
#define BEACON406_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Messages of the first generation of 406 MHz distress beacons
 * (docs/specs/beacon-406.md).
 */

#define BEACON406_BITS 120U      ///< Bits after the frame synchronisation.
#define BEACON406_BYTES 15U      ///< The same in bytes.
#define BEACON406_ID_SIZE 16U    ///< The 15 hexadecimal digits and a NUL.
#define BEACON406_OWNER_SIZE 10U ///< Longest owner, an MMSI, and a NUL.

/**
 * What carries the beacon.
 */
enum beacon406Kind {
    BEACON406_OTHER = 0,  ///< Not told.
    BEACON406_ELT,        ///< An aircraft.
    BEACON406_EPIRB,      ///< A ship.
    BEACON406_PLB,        ///< A person.
    BEACON406_SHIP_ALERT, ///< A ship, a security alert.
};

/**
 * What a message says.
 */
struct beacon406 {
    int32_t latitude;           ///< Microdegrees, north positive.
    int32_t longitude;          ///< Microdegrees, east positive.
    uint16_t country;           ///< Country code, the MID of ships.
    uint8_t kind;               ///< enum beacon406Kind.
    bool test;                  ///< A self-test, or an identity for tests.
    bool cancelled;             ///< The alert is taken back.
    bool hasPosition;           ///< latitude and longitude are valid.
    char id[BEACON406_ID_SIZE]; ///< The 15 digits of its registration.
    char owner[BEACON406_OWNER_SIZE]; ///< MMSI, call sign, address or serial
                                      ///< number; empty if not told.
};

/**
 * Read a message.
 *
 * @param bits: bits 25 to 144, the first one highest in the first byte; of a
 * short message the last 32 have no meaning. Errors are corrected in place.
 * @param selfTest: the frame synchronisation was that of a self-test.
 * @param beacon: filled with what it says.
 * @return 0, -EBADMSG with too many errors.
 */
int beacon406_decode(uint8_t bits[BEACON406_BYTES], const bool selfTest,
                     struct beacon406 *beacon);

/**
 * Describe a message. One that is a test starts with "TEST", any other with
 * "Distress".
 *
 * @param beacon: the message.
 * @param text: filled with the text.
 * @param size: size of text, 68 is enough.
 */
void beacon406_describe(const struct beacon406 *beacon, char *text,
                        const size_t size);

#ifdef __cplusplus
}
#endif

#endif // BEACON406_H
