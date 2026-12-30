/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FLEETSYNC_H
#define FLEETSYNC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * FleetSync packets, the caller ID of analog Kenwood radios
 * (docs/specs/msk-id.md): the first block of the 1200 baud format. A bit of
 * 1200 Hz is a 1.
 */

#define FLEETSYNC_SYNC 0xAAAA23EBUL ///< End of the preamble and sync word.
#define FLEETSYNC_SYNC_BITS 32

/// The same as the receiver sees it: running XORs of the bits of 1800 Hz.
#define FLEETSYNC_SYNC_LINE 0x666697E7UL
#define FLEETSYNC_BITS 64 ///< Bits of a block.
#define FLEETSYNC_BYTES (FLEETSYNC_BITS / 8)

#define FLEETSYNC_FLEET_MIN 100 ///< First fleet, sent as 1.
#define FLEETSYNC_UNIT_MIN 1000 ///< First unit, sent as 1.

/**
 * Sender and receiver of a packet.
 */
struct fleetsyncPacket {
    uint8_t command;    ///< First byte.
    uint8_t subCommand; ///< Second byte.
    uint16_t fleet;     ///< Fleet of the sender, 0 for none.
    uint16_t unit;      ///< Unit of the sender, 0 for none.
    uint16_t toUnit;    ///< Unit called, 0 for none.
};

/**
 * Make a block.
 *
 * @param packet: the packet.
 * @param bits: filled with the bits, the first one in the highest bit.
 */
void fleetsync_encode(const struct fleetsyncPacket *packet,
                      uint8_t bits[FLEETSYNC_BYTES]);

/**
 * Turn the running XORs after FLEETSYNC_SYNC_LINE into the bits of a block.
 *
 * @param line: the running XORs, the first one in the highest bit.
 * @param bits: filled with the bits, the first one in the highest bit.
 */
void fleetsync_fromLine(const uint8_t line[FLEETSYNC_BYTES],
                        uint8_t bits[FLEETSYNC_BYTES]);

/**
 * Read a block.
 *
 * @param bits: the bits, the first one in the highest bit.
 * @param packet: filled with the packet.
 * @return true if the checksum is right; else packet is unchanged.
 */
bool fleetsync_decode(const uint8_t bits[FLEETSYNC_BYTES],
                      struct fleetsyncPacket *packet);

#ifdef __cplusplus
}
#endif

#endif // FLEETSYNC_H
