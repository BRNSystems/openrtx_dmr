/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/rtty_sms.h"

#include <string.h>

#define RTTY_SMS_PREFIX_SIZE 38U

static const char HEX_DIGITS[] = "0123456789ABCDEF";

static uint16_t crc16_ccitt(const uint8_t *data, const size_t length)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < length; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (uint8_t bit = 0; bit < 8U; bit++)
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U)
                                  : (uint16_t)(crc << 1);
    }
    return crc;
}

static char upper_ascii(const char value)
{
    if ((value >= 'a') && (value <= 'z'))
        return (char)(value - 'a' + 'A');
    return value;
}

static bool supported_character(const char value)
{
    const char character = upper_ascii(value);
    return ((character >= 'A') && (character <= 'Z')) ||
           ((character >= '0') && (character <= '9')) ||
           (strchr(" '\".,?!-/:;()#$&", character) != NULL);
}

static void write_hex(char *output, const uint32_t value, const uint8_t digits)
{
    for (uint8_t i = 0; i < digits; i++) {
        const uint8_t shift = (uint8_t)((digits - i - 1U) * 4U);
        output[i] = HEX_DIGITS[(value >> shift) & 0x0FU];
    }
}

static int hex_value(const char value)
{
    if ((value >= '0') && (value <= '9'))
        return value - '0';
    if ((value >= 'A') && (value <= 'F'))
        return value - 'A' + 10;
    if ((value >= 'a') && (value <= 'f'))
        return value - 'a' + 10;
    return -1;
}

static bool read_hex(const char *input, const uint8_t digits, uint32_t *value)
{
    uint32_t result = 0U;
    for (uint8_t i = 0; i < digits; i++) {
        const int nibble = hex_value(input[i]);
        if (nibble < 0)
            return false;
        result = (result << 4) | (uint32_t)nibble;
    }
    *value = result;
    return true;
}

bool rtty_sms_encode(const struct rtty_sms_packet *packet, char *output,
                     const size_t capacity)
{
    if ((packet == NULL) || (output == NULL) ||
        (capacity < RTTY_SMS_FRAME_SIZE + 1U) ||
        (packet->source > RTTY_SMS_BROADCAST) ||
        (packet->destination > RTTY_SMS_BROADCAST) ||
        (packet->text_length == 0U) ||
        (packet->text_length > RTTY_SMS_TEXT_MAX))
        return false;

    output[0] = 'S';
    output[1] = '1';
    write_hex(output + 2, packet->source, 6U);
    write_hex(output + 8, packet->destination, 6U);
    write_hex(output + 14, packet->sequence, 2U);
    write_hex(output + 16, packet->text_length, 2U);
    memset(output + 18, ' ', RTTY_SMS_TEXT_MAX);
    for (uint8_t i = 0; i < packet->text_length; i++) {
        if (!supported_character(packet->text[i]))
            return false;
        output[18U + i] = upper_ascii(packet->text[i]);
    }

    const uint16_t crc = crc16_ccitt((const uint8_t *)output,
                                     RTTY_SMS_PREFIX_SIZE);
    write_hex(output + RTTY_SMS_PREFIX_SIZE, crc, 4U);
    output[RTTY_SMS_FRAME_SIZE] = '\0';
    return true;
}

bool rtty_sms_decode(const char *input, const size_t length,
                     struct rtty_sms_packet *packet)
{
    uint32_t source;
    uint32_t destination;
    uint32_t sequence;
    uint32_t text_length;
    uint32_t received_crc;

    if ((input == NULL) || (packet == NULL) ||
        (length != RTTY_SMS_FRAME_SIZE) || (input[0] != 'S') ||
        (input[1] != '1') ||
        !read_hex(input + 2, 6U, &source) ||
        !read_hex(input + 8, 6U, &destination) ||
        !read_hex(input + 14, 2U, &sequence) ||
        !read_hex(input + 16, 2U, &text_length) ||
        !read_hex(input + RTTY_SMS_PREFIX_SIZE, 4U, &received_crc) ||
        (text_length == 0U) || (text_length > RTTY_SMS_TEXT_MAX) ||
        (crc16_ccitt((const uint8_t *)input, RTTY_SMS_PREFIX_SIZE) !=
         received_crc))
        return false;

    for (uint32_t i = 0U; i < text_length; i++)
        if (!supported_character(input[18U + i]))
            return false;

    packet->source = source;
    packet->destination = destination;
    packet->sequence = (uint8_t)sequence;
    packet->text_length = (uint8_t)text_length;
    memcpy(packet->text, input + 18, text_length);
    packet->text[text_length] = '\0';
    return true;
}