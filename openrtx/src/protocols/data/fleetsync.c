/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/fleetsync.h"

#include <stddef.h>
#include "core/crc.h"

#define DATA_BYTES 6

/*
 * Fleets and units are sent less one than the first, 0 for none.
 */
static uint16_t toAir(const uint16_t number, const uint16_t first)
{
    return (number < first) ? 0 : (number - first + 1);
}

static uint16_t fromAir(const uint16_t number, const uint16_t first)
{
    return (number == 0) ? 0 : (number + first - 1);
}

void fleetsync_encode(const struct fleetsyncPacket *packet,
                      uint8_t bits[FLEETSYNC_BYTES])
{
    const uint16_t unit = toAir(packet->unit, FLEETSYNC_UNIT_MIN);
    const uint16_t toUnit = toAir(packet->toUnit, FLEETSYNC_UNIT_MIN);

    bits[0] = packet->command;
    bits[1] = packet->subCommand;
    bits[2] = toAir(packet->fleet, FLEETSYNC_FLEET_MIN);
    bits[3] = unit >> 4;
    bits[4] = ((unit & 0x0F) << 4) | ((toUnit >> 8) & 0x0F);
    bits[5] = toUnit & 0xFF;

    const uint16_t check = crc_mpt1327(bits, DATA_BYTES);
    bits[6] = check >> 8;
    bits[7] = check & 0xFF;
}

void fleetsync_fromLine(const uint8_t line[FLEETSYNC_BYTES],
                        uint8_t bits[FLEETSYNC_BYTES])
{
    uint8_t last = FLEETSYNC_SYNC_LINE & 1;

    // A bit is 1, 1200 Hz, where the line does not change
    for (size_t i = 0; i < FLEETSYNC_BYTES; i++) {
        bits[i] = ~(line[i] ^ ((last << 7) | (line[i] >> 1)));
        last = line[i] & 1;
    }
}

bool fleetsync_decode(const uint8_t bits[FLEETSYNC_BYTES],
                      struct fleetsyncPacket *packet)
{
    if (crc_mpt1327(bits, DATA_BYTES) != ((bits[6] << 8) | bits[7]))
        return false;

    packet->command = bits[0];
    packet->subCommand = bits[1];
    packet->fleet = fromAir(bits[2], FLEETSYNC_FLEET_MIN);
    packet->unit = fromAir((bits[3] << 4) | (bits[4] >> 4), FLEETSYNC_UNIT_MIN);
    packet->toUnit = fromAir(((bits[4] & 0x0F) << 8) | bits[5],
                             FLEETSYNC_UNIT_MIN);
    return true;
}
