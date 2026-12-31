/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ook_decoders.h"

/*
 * Ambient Weather F007TH, from the document that ook_oregon.c names:
 * Manchester at 1024 bits a second, eleven 1 and 01, then 0x45, rolling
 * code, channel, temperature in tenths of a degree Fahrenheit with 40
 * degrees added, humidity and a hash. Three times without a pause.
 */

#define PREAMBLE 0x1FFDU
#define PREAMBLE_BITS 13U
#define BYTES 6U
#define SENSOR 0x45U
#define HASH_KEY 0x3EU
#define HASH_START 0x64U

static bool readBytes(const uint8_t *halves, const size_t count,
                      const size_t at, const uint8_t flip, uint8_t *data)
{
    if ((at + (16U * BYTES)) > count)
        return false;

    for (size_t i = 0; i < BYTES; i++) {
        data[i] = 0;
        for (size_t k = 0; k < 8U; k++) {
            const size_t bit = at + (16U * i) + (2U * k);
            const uint8_t first = ookBits_get(halves, bit, 1);
            if (first == ookBits_get(halves, bit + 1U, 1))
                return false;
            data[i] = (data[i] << 1) | (first ^ flip);
        }
    }

    return true;
}

static bool readMessage(const uint8_t *data, struct ookMessage *m)
{
    if ((data[0] != SENSOR)
        || (ookBits_hash(data, BYTES - 1U, HASH_KEY, HASH_START)
            != data[BYTES - 1U]))
        return false;

    const int32_t fahrenheit = (int32_t)ookBits_get(data, 20, 12) - 400;
    const int32_t scaled = (fahrenheit - 320) * 5;
    const int32_t celsius = (scaled + ((scaled < 0) ? -4 : 4)) / 9;

    m->flags = OOK_VERIFIED;
    return ookMessage_sensor(m, OOK_KIND_F007TH, data[1],
                             ookBits_get(data, 17, 3) + 1U, (int16_t)celsius,
                             data[4]);
}

/*
 * Which half of a bit has the carrier is only known to be "Manchester":
 * both ways are tried, the hash tells.
 */
bool ookF007th_decode(const struct ookTrain *train, struct ookMessage *m)
{
    uint8_t halves[OOK_HALVES_MAX / 8U];
    const size_t count = ookTrain_halves(train, halves);

    for (uint8_t flip = 0; flip < 2U; flip++) {
        uint32_t window[2] = { 0, 0 };

        for (size_t at = 0; (at + 2U) <= count; at++) {
            uint32_t *w = &window[at % 2U];
            const uint32_t first = ookBits_get(halves, at, 1);

            if (first == ookBits_get(halves, at + 1U, 1)) {
                *w = 0;
                continue;
            }
            *w = (*w << 1) | (first ^ flip);

            uint8_t data[BYTES];
            if (((*w & ((1U << PREAMBLE_BITS) - 1U)) == PREAMBLE)
                && readBytes(halves, count, at + 2U, flip, data)
                && readMessage(data, m))
                return true;
        }
    }

    return false;
}
