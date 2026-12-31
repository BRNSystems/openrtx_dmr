/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ook_decoders.h"

/*
 * Temperature and humidity sensor of the Nexus IW004 / 36-5136 weather
 * station and the many alike. Description: "More on observing the 433MHz
 * band, Nexus IW004", http://dephiox.blogspot.com/2013/12/
 * more-on-observing-433mhz-band-nexus.html: 12 times 36 bits, marks of
 * 0.47 ms, pauses of 0.99 ms for a 0, 1.98 ms for a 1 and 3.9 ms between.
 * Bits 1-10 ID, 11-12 channel, 13-24 temperature, 25-28 always 1, 29-36
 * humidity. No checksum: it has to come twice.
 */

#define BITS 36U
#define END_US 3000U
#define FIXED 0x0FU

bool ookNexus_decode(const struct ookTrain *train, struct ookMessage *m)
{
    static const struct ookLengths lengths = { 990, 1980, 470 };
    uint8_t data[5];

    if (!ookTrain_pauseBits(train, &lengths, END_US, BITS, data)
        || (ookBits_get(data, 24, 4) != FIXED))
        return false;

    return ookMessage_sensor(m, OOK_KIND_NEXUS, ookBits_get(data, 0, 10),
                             ookBits_get(data, 10, 2) + 1U,
                             ookBits_temperature(data, 12),
                             ookBits_get(data, 28, 8));
}
