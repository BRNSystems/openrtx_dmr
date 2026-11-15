/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RTTY_SMS_H
#define RTTY_SMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RTTY_SMS_TEXT_MAX 20U
#define RTTY_SMS_FRAME_SIZE 42U
#define RTTY_SMS_BROADCAST 0xFFFFFFU

/** Printable SMS packet carried as an ITA2 RTTY text frame. */
struct rtty_sms_packet
{
    uint32_t source;
    uint32_t destination;
    uint8_t sequence;
    uint8_t text_length;
    char text[RTTY_SMS_TEXT_MAX + 1U];
};

/** Encode one SMS packet into its fixed-width printable RTTY envelope. */
bool rtty_sms_encode(const struct rtty_sms_packet *packet, char *output,
                     size_t capacity);

/** Decode an envelope and verify its CRC before returning a packet. */
bool rtty_sms_decode(const char *input, size_t length,
                     struct rtty_sms_packet *packet);

#ifdef __cplusplus
}
#endif

#endif // RTTY_SMS_H