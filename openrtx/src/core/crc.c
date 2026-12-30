/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/crc.h"
#include <stdbool.h>

uint16_t crc_m17(const void *data, const size_t len)
{
    static const uint16_t CRC_M17_TABLE[] = { 0x0000, 0x5935, 0xb26a, 0xeb5f,
                                              0x3de1, 0x64d4, 0x8f8b, 0xd6be,
                                              0x7bc2, 0x22f7, 0xc9a8, 0x909d,
                                              0x4623, 0x1f16, 0xf449, 0xad7c };
    uint16_t crc = 0xFFFF;
    const uint8_t *d = (const uint8_t *)data;

    for (size_t i = 0; i < len; i++) {
        uint8_t tbl_idx = (crc >> 12) ^ (d[i] >> 4);
        crc = CRC_M17_TABLE[tbl_idx & 0x0f] ^ (crc << 4);
        tbl_idx = (crc >> 12) ^ d[i];
        crc = CRC_M17_TABLE[tbl_idx & 0x0f] ^ (crc << 4);
    }
    return crc;
}

uint16_t crc_ccitt(const void *data, const size_t len)
{
    return crc_ccittUpdate(0, data, len);
}

uint16_t crc_ccittUpdate(uint16_t crc, const void *data, const size_t len)
{
    uint16_t x = 0;
    const uint8_t *buf = ((const uint8_t *)data);

    for (size_t i = 0; i < len; i++) {
        x = (crc >> 8) ^ buf[i];
        x ^= x >> 4;
        crc = (crc << 8) ^ (x << 12) ^ (x << 5) ^ x;
    }

    return crc;
}

uint8_t crc_itu8(const void *data, const size_t len)
{
    static const uint8_t POLY = 0x07;
    static const uint8_t XOR_OUT = 0x55;
    const uint8_t *buf = ((const uint8_t *)data);
    uint8_t crc = 0;

    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (uint8_t bit = 0; bit < 8; bit++) {
            uint8_t msb = crc & 0x80;
            crc <<= 1;
            if (msb)
                crc ^= POLY;
        }
    }

    return crc ^ XOR_OUT;
}

uint32_t crc_dmr32(const void *data, const size_t len)
{
    static const uint32_t POLY = 0x04C11DB7;
    const uint8_t *buf = ((const uint8_t *)data);
    uint32_t crc = 0;

    for (size_t i = 0; i < len; i++) {
        // Octets in swapped pairs, the last one alone when len is odd
        size_t pos = i ^ 1;
        if (pos >= len)
            pos = i;

        crc ^= ((uint32_t)buf[pos]) << 24;
        for (uint8_t bit = 0; bit < 8; bit++) {
            uint32_t msb = crc & 0x80000000;
            crc <<= 1;
            if (msb)
                crc ^= POLY;
        }
    }

    return crc;
}

/*
 * Add the upper bits of an octet to a CRC-9.
 */
static uint16_t crc9Bits(uint16_t crc, uint8_t octet, const uint8_t bits)
{
    static const uint16_t POLY = 0x059;

    for (uint8_t i = 0; i < bits; i++) {
        bool feedback = ((crc >> 8) ^ (octet >> 7)) & 0x01;
        crc = (crc << 1) & 0x1FF;
        if (feedback)
            crc ^= POLY;
        octet <<= 1;
    }

    return crc;
}

uint16_t crc_dmr9(const void *data, const size_t len, const uint8_t serial)
{
    const uint8_t *buf = ((const uint8_t *)data);
    uint16_t crc = 0;

    for (size_t i = 0; i < len; i++)
        crc = crc9Bits(crc, buf[i], 8);

    return ~crc9Bits(crc, serial << 1, 7) & 0x1FF;
}

uint32_t crc_ieee32Update(uint32_t crc, const void *data, const size_t len)
{
    static const uint32_t POLY_REFLECTED = 0xEDB88320;
    const uint8_t *buf = ((const uint8_t *)data);

    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (uint8_t bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ ((crc & 1U) ? POLY_REFLECTED : 0U);
    }

    return ~crc;
}

uint16_t crc_mdc1200(const void *data, const size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint16_t crc = 0;

    for (size_t i = 0; i < len; i++) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (((crc & 1) != 0) ? 0x8408 : 0);
    }

    return crc ^ 0xFFFF;
}

uint16_t crc_mpt1327(const void *data, const size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint16_t crc = 0; // The CRC in the upper 15 bits
    uint16_t ones = 0;

    for (size_t i = 0; i < len; i++) {
        crc ^= bytes[i] << 8;
        ones ^= bytes[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc << 1) ^ (((crc & 0x8000) != 0) ? (0x6815 << 1) : 0);
    }

    crc ^= 1 << 1;
    ones ^= crc ^ (crc >> 8);
    ones ^= ones >> 4;
    ones ^= ones >> 2;
    ones ^= ones >> 1;
    return crc | (ones & 1);
}
