/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DATA_HEARD_H
#define DATA_HEARD_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The last data packet heard that is no text message, for the scripts
 * (docs/specs/automation.md, event data).
 */

#define DATA_HEARD_BYTES 33U ///< Kept of the packet, from its start.
#define DATA_HEARD_CALL 10U  ///< Callsign, with the NUL.

/**
 * A packet heard.
 */
struct dataHeard {
    const char *kind;               ///< Static word: "dmr", "m17", "ip".
    uint32_t generation;            ///< Increments with every packet.
    uint32_t from;                  ///< Sender ID, 0 if it has none.
    uint32_t to;                    ///< Destination ID.
    uint16_t len;                   ///< Bytes of the whole packet.
    uint8_t data[DATA_HEARD_BYTES]; ///< Its start.
    char fromCall[DATA_HEARD_CALL]; ///< Sender in place of the ID, or "".
    char toCall[DATA_HEARD_CALL];   ///< Destination, or "".
};

/**
 * Keep a packet. Never waits long: any thread.
 *
 * @param heard: the packet; generation and data are ignored.
 * @param data: its bytes, heard->len.
 */
void dataHeard_note(const struct dataHeard *heard, const uint8_t *data);

/**
 * @param heard: filled with the last packet; generation is 0 without one.
 */
void dataHeard_last(struct dataHeard *heard);

/**
 * @param heard: a packet.
 * @param out: filled with the start of the packet as hexadecimal digits.
 * @param size: bytes of out.
 */
void dataHeard_hex(const struct dataHeard *heard, char *out,
                   const size_t size);

#ifdef __cplusplus
}
#endif

#endif // DATA_HEARD_H
