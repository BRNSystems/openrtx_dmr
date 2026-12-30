/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/inet.h"

uint32_t inet_sum(uint32_t sum, const uint8_t *data, const size_t len)
{
    for (size_t i = 0; i < len; i += 2) {
        uint16_t word = data[i] << 8;
        if ((i + 1) < len)
            word |= data[i + 1];
        sum += word;
    }

    return sum;
}

uint16_t inet_fold(uint32_t sum)
{
    while ((sum >> 16) != 0)
        sum = (sum & 0xFFFF) + (sum >> 16);

    return ~sum & 0xFFFF;
}

uint16_t inet_checksum(const uint8_t *data, const size_t len)
{
    return inet_fold(inet_sum(0, data, len));
}
