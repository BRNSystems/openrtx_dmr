/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>

#include "core/utils.h"
#include "protocols/data/ook_decoders.h"

/*
 * Oregon Scientific sensors with protocol 2.1 and 3.0, from "434MHz RF
 * Protocol Descriptions for Wireless Weather Sensors", October 2015,
 * https://www.osengr.org/WxShield/Downloads/Weather-Sensor-RF-Protocols.pdf:
 * Manchester at 1024 bits a second, a 1 starts with the carrier. 24 bits of
 * 1, or 16 with every bit sent as its inverse and itself (2.1), 0101, then
 * nibbles, lowest bit first.
 */

#define NIBBLES_MAX 21U
#define SYNC_3 0xFF5U  ///< The end of the preamble and the sync, 3.0.
#define SYNC_3_BITS 12U
#define SYNC_2 0x5599U ///< The same for 2.1, with the inverse bits.
#define SYNC_2_BITS 16U
#define ID_NIBBLES 4U
#define FLAG_BATTERY 0x4U

/**
 * Sensors with temperature first in their data. Length in nibbles with the
 * checksum.
 */
static const struct {
    uint16_t id;
    uint8_t length;
    bool humidity;
} sensors[] = {
    { 0x1D20, 17, true },  { 0xF824, 17, true },  { 0xF8B4, 17, true },
    { 0xEC40, 14, false }, { 0xC844, 14, false }, { 0x5D60, 21, true },
    { 0x5D35, 21, true },
};

static uint32_t half(const uint8_t *halves, const size_t i)
{
    return ookBits_get(halves, i, 1);
}

/*
 * Read a bit at a half bit: -1 if there is no change in its middle.
 */
static int bitAt(const uint8_t *halves, const size_t count, const size_t at)
{
    if ((at + 2U) > count)
        return -1;

    const uint32_t first = half(halves, at);
    return (first != half(halves, at + 1U)) ? (int)first : -1;
}

/*
 * Nibbles from a half bit on, as many as can be read.
 */
static size_t readNibbles(const uint8_t *halves, const size_t count, size_t at,
                          const bool doubled, uint8_t *nibbles)
{
    size_t bits = 0;

    memset(nibbles, 0, NIBBLES_MAX);
    while (bits < (4U * NIBBLES_MAX)) {
        if (doubled) {
            const int inverse = bitAt(halves, count, at);
            const int next = bitAt(halves, count, at + 2U);
            if ((inverse < 0) || (next < 0) || (inverse == next))
                break;
            at += 2U;
        }

        const int bit = bitAt(halves, count, at);
        if (bit < 0)
            break;
        nibbles[bits / 4U] |= bit << (bits % 4U);
        bits++;
        at += 2U;
    }

    return bits / 4U;
}

static int16_t digits(const uint8_t *n)
{
    return (n[2] * 100) + (n[1] * 10) + n[0];
}

static bool readMessage(const uint8_t *n, const size_t count,
                        struct ookMessage *m)
{
    if (count < ID_NIBBLES)
        return false;

    const uint16_t id = (n[0] << 12) | (n[1] << 8) | (n[2] << 4) | n[3];
    size_t i = 0;
    while ((i < ARRAY_SIZE(sensors)) && (sensors[i].id != id))
        i++;
    if ((i == ARRAY_SIZE(sensors)) || (count < sensors[i].length))
        return false;

    const size_t sumAt = sensors[i].length - 2U;
    uint8_t sum = 0;
    for (size_t k = 0; k < sumAt; k++)
        sum += n[k];
    if (sum != (n[sumAt] | (n[sumAt + 1U] << 4)))
        return false;

    for (size_t k = 8; k < 11; k++)
        if (n[k] > 9)
            return false;
    if (sensors[i].humidity && ((n[12] > 9) || (n[13] > 9)))
        return false;

    m->flags = OOK_VERIFIED;
    if ((n[7] & FLAG_BATTERY) != 0)
        m->flags |= OOK_BATTERY_LOW;

    const int16_t value = digits(&n[8]);
    return ookMessage_sensor(
        m, OOK_KIND_OREGON, ((uint32_t)id << 8) | (n[5] << 4) | n[6], n[4],
        (n[11] != 0) ? -value : value,
        sensors[i].humidity ? (n[13] * 10) + n[12] : OOK_NO_HUMIDITY);
}

/*
 * Look for a sync at every half bit; the bits before a place are in a
 * window for each of the two phases.
 */
static bool search(const uint8_t *halves, const size_t count,
                   const bool doubled, struct ookMessage *m)
{
    const uint32_t sync = doubled ? SYNC_2 : SYNC_3;
    const uint32_t mask = (1U << (doubled ? SYNC_2_BITS : SYNC_3_BITS)) - 1U;
    uint32_t window[2] = { 0, 0 };

    for (size_t at = 0; at < count; at++) {
        uint32_t *w = &window[at % 2U];
        const int bit = bitAt(halves, count, at);

        *w = (bit < 0) ? 0 : ((*w << 1) | (uint32_t)bit);
        if ((*w & mask) != sync)
            continue;

        uint8_t nibbles[NIBBLES_MAX];
        const size_t n = readNibbles(halves, count, at + 2U, doubled, nibbles);
        if (readMessage(nibbles, n, m))
            return true;
    }

    return false;
}

bool ookOregon_decode(const struct ookTrain *train, struct ookMessage *m)
{
    uint8_t halves[OOK_HALVES_MAX / 8U];
    const size_t count = ookTrain_halves(train, halves);

    return (count > 0)
        && (search(halves, count, true, m) || search(halves, count, false, m));
}
