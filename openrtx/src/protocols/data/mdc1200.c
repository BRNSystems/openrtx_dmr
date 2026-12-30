/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/mdc1200.h"

#include <stddef.h>
#include <string.h>
#include "core/crc.h"
#include "core/utils.h"

#define DATA_BYTES 7   ///< Header, checksum and a zero; as many of parity.
#define DATA_BITS (DATA_BYTES * 8)
#define HEADER_BYTES 4 ///< Operation, argument, unit ID.
#define ROWS 7         ///< Of the interleaver.
#define COLUMNS 16

/// Each parity bit is the XOR of the data bits this much older. No two pairs
/// have the same distance, so an error can be found by majority.
static const uint8_t taps[] = { 0, 2, 5, 6 };

/*
 * Bits of a byte array, the first one in the lowest bit of the first byte.
 */
static bool getBit(const uint8_t *data, const size_t n)
{
    return ((data[n / 8] >> (n % 8)) & 1) != 0;
}

static void flipBit(uint8_t *data, const size_t n)
{
    data[n / 8] ^= 1 << (n % 8);
}

/*
 * Place on the air of a bit: written by columns, sent by rows.
 */
static size_t airPosition(const size_t n)
{
    return ((n % ROWS) * COLUMNS) + (n / ROWS);
}

static bool parity(const uint8_t *data, const size_t n)
{
    bool sum = false;

    for (size_t i = 0; i < ARRAY_SIZE(taps); i++) {
        if (n >= taps[i])
            sum ^= getBit(data, n - taps[i]);
    }

    return sum;
}

/*
 * Correct the data bits that most of their parity bits disagree with. The
 * last ones have fewer parity bits, but they are of the zero byte.
 */
static void correct(uint8_t *data, const uint8_t *parityBits)
{
    uint8_t wrong[DATA_BYTES] = { 0 };

    for (size_t n = 0; n < DATA_BITS; n++) {
        if (parity(data, n) != getBit(parityBits, n))
            flipBit(wrong, n);
    }

    for (size_t n = 0; (n + taps[3]) < DATA_BITS; n++) {
        uint8_t votes = 0;
        for (size_t i = 0; i < ARRAY_SIZE(taps); i++)
            votes += getBit(wrong, n + taps[i]);

        if (votes < 3)
            continue;

        flipBit(data, n);
        for (size_t i = 0; i < ARRAY_SIZE(taps); i++)
            flipBit(wrong, n + taps[i]);
    }
}

void mdc1200_encode(const struct mdc1200Packet *packet,
                    uint8_t bits[MDC1200_BYTES])
{
    uint8_t data[MDC1200_BYTES] = { 0 };

    data[0] = packet->op;
    data[1] = packet->arg;
    data[2] = packet->unit >> 8;
    data[3] = packet->unit & 0xFF;
    const uint16_t crc = crc_mdc1200(data, HEADER_BYTES);
    data[4] = crc & 0xFF;
    data[5] = crc >> 8;

    for (size_t n = 0; n < DATA_BITS; n++) {
        if (parity(data, n))
            flipBit(data + DATA_BYTES, n);
    }

    memset(bits, 0x00, MDC1200_BYTES);
    for (size_t n = 0; n < MDC1200_BITS; n++) {
        const size_t pos = airPosition(n);
        if (getBit(data, n))
            bits[pos / 8] |= 0x80 >> (pos % 8);
    }
}

bool mdc1200_decode(const uint8_t bits[MDC1200_BYTES],
                    struct mdc1200Packet *packet)
{
    uint8_t data[MDC1200_BYTES] = { 0 };

    for (size_t n = 0; n < MDC1200_BITS; n++) {
        const size_t pos = airPosition(n);
        if ((bits[pos / 8] & (0x80 >> (pos % 8))) != 0)
            flipBit(data, n);
    }

    correct(data, data + DATA_BYTES);

    if (crc_mdc1200(data, HEADER_BYTES) != (data[4] | (data[5] << 8)))
        return false;

    packet->op = data[0];
    packet->arg = data[1];
    packet->unit = (data[2] << 8) | data[3];
    return true;
}
