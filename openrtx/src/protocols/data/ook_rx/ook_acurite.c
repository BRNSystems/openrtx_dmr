/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ook_decoders.h"

/*
 * AcuRite sensors, from the document that ook_oregon.c names. 0964TX and
 * 00606TX: marks of 0.5 ms, pauses of 2 ms for a 0, 4 ms for a 1, 9 ms
 * between the frames. 00592TXR: a mark every 0.62 ms, 0.21 ms long for a 0,
 * 0.41 ms for a 1. The 00955 has no check at all and is left out.
 */

#define END_US 6500U
#define BITS_0964 36U
#define NIBBLES_0964 9U
#define BITS_00606 32U
#define HASH_KEY 0xF1U ///< Fifth value of the sequence of the F007TH.
#define BITS_TOWER 57U ///< Seven bytes and a bit without a meaning.
#define TOWER_SUM_AT 6U
#define TOWER_ID 0x20U ///< Lower bits of the channel byte, always.
#define TOWER_LOW 0x84U
#define TOWER_OFFSET 1000

static uint8_t reversed(const uint8_t nibble)
{
    return ((nibble & 1U) << 3) | ((nibble & 2U) << 1) | ((nibble & 4U) >> 1)
         | ((nibble & 8U) >> 3);
}

/*
 * Nibbles lowest bit first: rolling code and channel, status, temperature
 * lowest digit first, humidity in BCD likewise, inverted sum.
 */
static bool decode0964(const uint8_t *data, struct ookMessage *m)
{
    static const uint8_t channels[4] = { 0, 2, 1, 3 };
    uint8_t n[NIBBLES_0964];
    uint32_t sum = 0;

    for (size_t i = 0; i < NIBBLES_0964; i++) {
        n[i] = reversed(ookBits_get(data, 4U * i, 4));
        if (i < (NIBBLES_0964 - 1U))
            sum += n[i];
    }

    if (((~sum & 0x0FU) != n[8]) || (n[6] > 9) || (n[7] > 9))
        return false;

    if ((n[2] & 1U) != 0)
        m->flags |= OOK_BATTERY_LOW;

    const int16_t value = n[3] | (n[4] << 4) | (n[5] << 8);
    return ookMessage_sensor(m, OOK_KIND_ACURITE,
                             n[0] | ((uint32_t)(n[1] >> 2) << 4),
                             channels[n[1] & 3U],
                             ((value & 0x800) != 0) ? (value - 0x1000) : value,
                             (n[7] * 10U) + n[6]);
}

static bool decode00606(const uint8_t *data, struct ookMessage *m)
{
    // All zero passes the hash
    if ((data[0] | data[1] | data[2]) == 0)
        return false;
    if (ookBits_hash(data, 3, HASH_KEY, 0) != data[3])
        return false;

    if ((data[1] & 0x80U) == 0)
        m->flags |= OOK_BATTERY_LOW;
    return ookMessage_sensor(m, OOK_KIND_ACURITE, data[0], 0,
                             ookBits_temperature(data, 12), OOK_NO_HUMIDITY);
}

/*
 * Channel, ID, status, humidity and two times 7 bits of temperature with
 * parity, sum of the bytes.
 */
static bool decodeTower(const uint8_t *data, struct ookMessage *m)
{
    static const uint8_t channels[4] = { 3, 0, 2, 1 };
    uint8_t sum = 0;

    for (size_t i = 0; i < TOWER_SUM_AT; i++)
        sum += data[i];
    if ((sum != data[TOWER_SUM_AT]) || ((data[0] & 0x3FU) != TOWER_ID)
        || (__builtin_parity(data[3]) != 0) || (__builtin_parity(data[4]) != 0)
        || (__builtin_parity(data[5]) != 0))
        return false;

    m->flags = OOK_VERIFIED;
    if (data[2] == TOWER_LOW)
        m->flags |= OOK_BATTERY_LOW;

    const int16_t value = ((data[4] & 0x7F) << 7) | (data[5] & 0x7F);
    return ookMessage_sensor(m, OOK_KIND_ACURITE, data[1],
                             channels[data[0] >> 6], value - TOWER_OFFSET,
                             data[3] & 0x7FU);
}

bool ookAcurite_decode(const struct ookTrain *train, struct ookMessage *m)
{
    static const struct ookLengths pauses = { 2000, 4000, 500 };
    static const struct ookLengths marks = { 214, 405, 310 };
    uint8_t data[8];

    if (ookTrain_pauseBits(train, &pauses, END_US, BITS_0964, data))
        return decode0964(data, m);
    if (ookTrain_pauseBits(train, &pauses, END_US, BITS_00606, data))
        return decode00606(data, m);

    return ookTrain_markBits(train, &marks, BITS_TOWER, data)
        && decodeTower(data, m);
}
