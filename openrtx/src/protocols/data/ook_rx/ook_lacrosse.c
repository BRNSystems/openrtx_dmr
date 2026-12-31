/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ook_decoders.h"

/*
 * La Crosse TX3-TH, TX4 and alike, from the description by Jean-Paul
 * Roubelat F6FBB, https://www.f6fbb.org/domo/sensors/tx3_th.php and
 * tx_signals.php: 44 bits, marks of 1.3 ms for a 0 and 0.5 ms for a 1,
 * pauses of 1 to 1.1 ms. Nibbles 0 A, type (0 temperature, E humidity), 7
 * bits of address and a parity bit, three BCD digits, the first two again,
 * sum of all nibbles. Temperatures have 50 degrees added.
 */

#define BITS 44U
#define NIBBLES 11U
#define TYPE_TEMPERATURE 0x0U
#define TYPE_HUMIDITY 0xEU
#define OFFSET 500

bool ookLacrosse_decode(const struct ookTrain *train, struct ookMessage *m)
{
    static const struct ookLengths lengths = { 1300, 500, 1050 };
    uint8_t data[6];
    uint8_t n[NIBBLES];
    uint32_t sum = 0;

    if (!ookTrain_markBits(train, &lengths, BITS, data))
        return false;

    for (size_t i = 0; i < NIBBLES; i++) {
        n[i] = ookBits_get(data, 4U * i, 4);
        if (i < (NIBBLES - 1U))
            sum += n[i];
    }

    if ((n[0] != 0x0) || (n[1] != 0xA) || ((sum & 0x0FU) != n[10])
        || (n[5] != n[8]) || (n[6] != n[9]) || (n[5] > 9) || (n[6] > 9)
        || (n[7] > 9) || (__builtin_parity(ookBits_get(data, 19, 13)) != 0))
        return false;

    const uint8_t id = ookBits_get(data, 12, 7);
    const int16_t value = (n[5] * 100) + (n[6] * 10) + n[7];
    m->flags = OOK_VERIFIED;

    if (n[2] == TYPE_TEMPERATURE)
        return ookMessage_sensor(m, OOK_KIND_LACROSSE, id, 0, value - OFFSET,
                                 OOK_NO_HUMIDITY);
    if (n[2] != TYPE_HUMIDITY)
        return false;

    m->kind = OOK_KIND_LACROSSE;
    m->id = id;
    m->humidity = value / 10;
    return m->humidity <= 100;
}
