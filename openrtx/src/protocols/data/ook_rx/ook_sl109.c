/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ook_decoders.h"

/*
 * Oregon Scientific SL-109H, from the document that ook_oregon.c names:
 * marks of 0.5 ms, pauses of 2 ms for a 0, 4 ms for a 1 and 9 ms between
 * the frames. 38 bits: sum of the other nibbles, 2 bits of channel, humidity
 * in BCD, temperature, status, rolling code.
 */

#define BITS 38U
#define END_US 6500U

bool ookSl109_decode(const struct ookTrain *train, struct ookMessage *m)
{
    static const struct ookLengths lengths = { 2000, 4000, 500 };
    uint8_t data[5];

    if (!ookTrain_pauseBits(train, &lengths, END_US, BITS, data))
        return false;

    const uint8_t channel = ookBits_get(data, 4, 2);
    uint32_t sum = channel;
    for (size_t at = 6; at < BITS; at += 4)
        sum += ookBits_get(data, at, 4);

    const uint8_t tens = ookBits_get(data, 6, 4);
    const uint8_t ones = ookBits_get(data, 10, 4);
    if (((sum & 0x0FU) != ookBits_get(data, 0, 4)) || (tens > 9) || (ones > 9))
        return false;

    return ookMessage_sensor(m, OOK_KIND_SL109, ookBits_get(data, 30, 8),
                             channel + 1U, ookBits_temperature(data, 14),
                             (tens * 10U) + ones);
}
