/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_H
#define APRS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/data/ax25.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APRS_POSITION_MAX_LENGTH 160U
#define APRS_MESSAGE_MAX_LENGTH 67U

/**
 * Format a standard uncompressed APRS position information field.
 *
 * Coordinates use the OpenRTX GPS scale: signed decimal degrees multiplied by
 * 1,000,000. The result is `!DDMM.mmN/DDDMM.mmW<symbol><comment>`.
 *
 * @return true on success.
 */
bool aprs_format_position(int32_t latitude_microdegrees,
                          int32_t longitude_microdegrees, char symbol_table,
                          char symbol, const char *comment, char *output,
                          size_t capacity);

/** Format and AX.25-encode a position report for the APRS destination. */
bool aprs_encode_position_frame(const struct ax25_address *source,
                                int32_t latitude_microdegrees,
                                int32_t longitude_microdegrees,
                                char symbol_table, char symbol,
                                const char *comment, uint8_t *output,
                                size_t capacity, size_t *output_bits);

/** Format a directed APRS message information field. */
bool aprs_format_message(const char *addressee, const char *text, char *output,
                         size_t capacity);

/** Encode a directed APRS message in an AX.25 UI frame. */
bool aprs_encode_message_frame(const struct ax25_address *source,
                               const char *addressee, const char *text,
                               uint8_t *output, size_t capacity,
                               size_t *output_bits);

/** Parse a directed APRS message from an AX.25 information field. */
bool aprs_decode_message(const uint8_t *information, size_t information_length,
                         char *addressee, size_t addressee_capacity, char *text,
                         size_t text_capacity, size_t *text_length);

/**
 * Parse the position of an APRS position report: data types `!`, `=`, `/`
 * and `@`, uncompressed or compressed. Mic-E is not decoded.
 *
 * @param information: AX.25 information field.
 * @param information_length: its length.
 * @param latitude: receives the latitude, microdegrees, north positive.
 * @param longitude: receives the longitude, microdegrees, east positive.
 * @param comment: receives the text after the position, inside `information`.
 * @param comment_length: receives the length of that text.
 * @return 0 on success, -EINVAL when the field holds no position.
 */
int aprs_decode_position(const uint8_t *information, size_t information_length,
                         int32_t *latitude, int32_t *longitude,
                         const uint8_t **comment, size_t *comment_length);

/**
 * Parse an APRS status report, data type `>`.
 *
 * @param information: AX.25 information field.
 * @param information_length: its length.
 * @param text: receives the status text, inside `information`.
 * @param text_length: receives the length of that text.
 * @return 0 on success, -EINVAL when the field is not a status report.
 */
int aprs_decode_status(const uint8_t *information, size_t information_length,
                       const uint8_t **text, size_t *text_length);

#ifdef __cplusplus
}
#endif

#endif // APRS_H