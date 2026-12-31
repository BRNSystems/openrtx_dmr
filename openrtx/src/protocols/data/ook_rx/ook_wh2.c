/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ook_decoders.h"

/*
 * Fine Offset WH2, from "Hacking the WH2 Wireless Weather Station Outdoor
 * Sensor, Part 2: Protocol Specification" by Luc Small,
 * https://lucsmall.com/2012/04/29/weather-station-hacking-part-2/: marks of
 * 0.5 ms for a 1 and 1.5 ms for a 0, pauses of 1 ms. 8 bits of 1, 12 bits
 * of type and ID, temperature with a sign bit, humidity, CRC-8 with
 * x8 + x5 + x4 + 1. The WH2C of Ambient Weather is the same
 * (ook_oregon.c names the document), its example is a test.
 */

#define BITS 48U
#define PREAMBLE 0xFFU
#define PAYLOAD 4U
#define CRC_POLY 0x31U
#define SIGN 0x800

static uint8_t crc8(const uint8_t *data, const size_t count)
{
    uint8_t crc = 0;

    for (size_t i = 0; i < count; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc << 1) ^ (((crc & 0x80U) != 0) ? CRC_POLY : 0U);
    }

    return crc;
}

bool ookWh2_decode(const struct ookTrain *train, struct ookMessage *m)
{
    static const struct ookLengths lengths = { 1500, 500, 1000 };
    uint8_t data[6];

    if (!ookTrain_markBits(train, &lengths, BITS, data) || (data[0] != PREAMBLE)
        || (crc8(&data[1], PAYLOAD) != data[5]))
        return false;

    const int16_t value = ookBits_get(data, 20, 12);
    const int16_t size = value & ~SIGN;

    m->flags = OOK_VERIFIED;
    return ookMessage_sensor(m, OOK_KIND_WH2, ookBits_get(data, 8, 12), 0,
                             ((value & SIGN) != 0) ? -size : size, data[4]);
}
