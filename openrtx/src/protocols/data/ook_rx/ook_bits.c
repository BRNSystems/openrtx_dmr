/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdlib.h>
#include <string.h>

#include "protocols/data/ook_decoders.h"

#define TEMPERATURE_MIN (-500) ///< Tenths of a degree a sensor may say.
#define TEMPERATURE_MAX 800
#define HUMIDITY_MAX 100
#define HASH_TAPS 0x18 ///< Of the hash's shift register.

/*
 * Limits of half and whole bits at 1024 bits a second, us: section
 * "Classifying Time Intervals" of the document named in ook_oregon.c. The
 * same for marks and pauses, as this reader does not shorten the marks.
 */
#define HALF_MIN 250
#define HALF_MAX 730
#define WHOLE_MAX 1400

bool ookTime_near(const int16_t time, const uint32_t expected)
{
    const uint32_t length = abs(time);
    const uint32_t slack = (expected * 3U / 10U) + 90U;

    return ((length + slack) >= expected) && (length <= (expected + slack));
}

/*
 * Whether a time is nearer to one length than to the other: -1 if it fits
 * neither.
 */
static int bitOf(const int16_t time, const struct ookLengths *l)
{
    const int32_t length = abs(time);
    const bool one = labs(length - l->one) < labs(length - l->zero);

    if (!ookTime_near(time, one ? l->one : l->zero))
        return -1;
    return one ? 1 : 0;
}

/*
 * Read a bit from every second time.
 */
static bool readBits(const int16_t *times, const struct ookLengths *l,
                     const size_t bits, uint8_t *data)
{
    memset(data, 0, (bits + 7U) / 8U);

    for (size_t i = 0; i < bits; i++) {
        const int bit = bitOf(times[2U * i], l);

        if (bit < 0)
            return false;
        // Between two bits; the caller knows what is after the last
        if ((i > 0) && !ookTime_near(times[2U * i - 1U], l->other))
            return false;
        if (bit != 0)
            data[i / 8U] |= 0x80U >> (i % 8U);
    }

    return true;
}

bool ookTrain_markBits(const struct ookTrain *train, const struct ookLengths *l,
                       const size_t bits, uint8_t *data)
{
    const size_t need = 2U * bits;

    if (train->count < need)
        return false;

    const int16_t *first = &train->times[train->count - need];
    return (first[0] > 0) && readBits(first, l, bits, data);
}

bool ookTrain_pauseBits(const struct ookTrain *train,
                        const struct ookLengths *l, const uint16_t end,
                        const size_t bits, uint8_t *data)
{
    const size_t need = (2U * bits) + 2U;

    if ((train->count < need) || (train->times[train->count - 1U] > -end))
        return false;

    // Not the end of a longer frame
    const int16_t *first = &train->times[train->count - need];
    if ((train->count > need) && (first[-1] > -end))
        return false;

    return (first[0] > 0) && ookTime_near(first[0], l->other)
        && readBits(&first[1], l, bits, data);
}

size_t ookTrain_halves(const struct ookTrain *train, uint8_t *halves)
{
    size_t first = train->count - 1U;
    size_t count = 0;

    memset(halves, 0, OOK_HALVES_MAX / 8U);
    while ((first > 0) && (train->times[first - 1U] >= -WHOLE_MAX)
           && (train->times[first - 1U] <= WHOLE_MAX))
        first--;

    for (size_t i = first; i < (train->count - 1U); i++) {
        const uint16_t length = abs(train->times[i]);
        const size_t n = (length > HALF_MAX) ? 2U : 1U;

        if ((length < HALF_MIN) || ((count + n + 1U) > OOK_HALVES_MAX))
            return 0;
        for (size_t k = 0; k < n; k++, count++) {
            if (train->times[i] > 0)
                halves[count / 8U] |= 0x80U >> (count % 8U);
        }
    }

    // The pause at the end may start with half a bit
    return count + 1U;
}

uint32_t ookBits_get(const uint8_t *data, const size_t first,
                     const size_t count)
{
    uint32_t value = 0;

    for (size_t i = first; i < (first + count); i++)
        value = (value << 1) | ((data[i / 8U] >> (7U - (i % 8U))) & 1U);

    return value;
}

int16_t ookBits_temperature(const uint8_t *data, const size_t first)
{
    const int16_t value = (int16_t)ookBits_get(data, first, 12);

    return ((value & 0x800) != 0) ? (value - 0x1000) : value;
}

bool ookMessage_sensor(struct ookMessage *m, const uint8_t kind,
                       const uint32_t id, const uint8_t channel,
                       const int16_t temperature, const uint8_t humidity)
{
    m->kind = kind;
    m->id = id;
    m->channel = channel;
    m->temperature = temperature;
    m->humidity = humidity;
    m->flags |= OOK_HAS_TEMPERATURE;

    return (temperature >= TEMPERATURE_MIN) && (temperature <= TEMPERATURE_MAX)
        && ((humidity <= HUMIDITY_MAX) || (humidity == OOK_NO_HUMIDITY));
}

uint8_t ookBits_hash(const uint8_t *data, const size_t count, uint8_t key,
                     uint8_t hash)
{
    for (size_t i = 0; i < (8U * count); i++) {
        if (ookBits_get(data, i, 1) != 0)
            hash ^= key;

        const bool carry = (key & 1U) != 0;
        key = (uint8_t)((key >> 1) | (carry ? 0x80U : 0U));
        if (carry)
            key ^= HASH_TAPS;
    }

    return hash;
}
