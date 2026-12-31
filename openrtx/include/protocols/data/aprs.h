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
#define APRS_MESSAGE_NUMBER_MAX 999U ///< Largest number of an own message.
#define APRS_MESSAGE_NUMBER_SIZE 4U  ///< Characters of `{NNN`.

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

/**
 * Add a number to a formatted message, which asks its addressee to
 * acknowledge it: `{NNN`, APRS Protocol Reference 1.0.1 chapter 14.
 *
 * @param information: the message, NUL terminated.
 * @param capacity: its size, room for the number included.
 * @param number: 1 to APRS_MESSAGE_NUMBER_MAX.
 * @return true on success.
 */
bool aprs_add_message_number(char *information, const size_t capacity,
                             const uint16_t number);

/**
 * Read the text of a message as the answer to a numbered one: `ackNNN` or
 * `rejNNN`, a number and nothing after it.
 *
 * @param text: text of the message, NUL terminated.
 * @param number: filled with the number.
 * @param rejected: filled with true for `rej`.
 * @return true if it is one.
 */
bool aprs_decode_ack(const char *text, uint32_t *number, bool *rejected);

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
 * and `@`, uncompressed or compressed. Mic-E is aprs_decode_mice().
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
 * Mic-E message codes, from the three message bits of the destination
 * address (APRS 1.0.1, chapter 10).
 */
enum aprs_mice_message {
    APRS_MICE_EMERGENCY = 0, ///< All three bits clear.
    APRS_MICE_STANDARD,      ///< M0-M6: Off Duty ... Priority.
    APRS_MICE_CUSTOM,        ///< C0-C6, meaning agreed by the users.
    APRS_MICE_UNKNOWN,       ///< Standard and custom bits mixed.
};

#define APRS_TELEMETRY_CHANNELS 5 ///< Analog channels, at most.

/**
 * Telemetry carried by a position report: raw values, their meaning is known
 * to the sender only.
 */
struct aprs_telemetry {
    uint16_t value[APRS_TELEMETRY_CHANNELS]; ///< Channels 1 to 5.
    uint8_t channels; ///< Bit n set: channel n + 1 was sent. 0: none.
    uint8_t bits;     ///< Digital channels, B1 is bit 0.
    bool has_bits;    ///< The digital channels were sent.
};

/**
 * Position report in Mic-E format.
 */
struct aprs_mice {
    const uint8_t *comment; ///< Status text, inside the information field.
    size_t comment_length;  ///< Its length.
    struct aprs_telemetry telemetry; ///< In place of a status text.
    int32_t latitude;       ///< Microdegrees, north positive.
    int32_t longitude;      ///< Microdegrees, east positive.
    int32_t altitude;       ///< Metres, valid with has_altitude.
    uint16_t speed;         ///< Knots.
    uint16_t course;        ///< Degrees, 0 when unknown.
    uint8_t message;        ///< enum aprs_mice_message.
    uint8_t message_index;  ///< 0-6: M0/C0 to M6/C6.
    char symbol_table;      ///< Symbol table identifier.
    char symbol;            ///< Symbol code.
    bool has_altitude;      ///< The status text started with an altitude.
};

/**
 * Parse a Mic-E position report, data types ` and ' (APRS 1.0.1, chapter
 * 10): latitude and message bits from the destination callsign, the rest
 * from the information field.
 * @param destination: AX.25 destination callsign, NUL terminated.
 * @param information: AX.25 information field.
 * @param information_length: its length.
 * @param report: filled with the report.
 * @return 0 on success, -EINVAL when the frame is not a valid Mic-E report.
 */
int aprs_decode_mice(const char *destination, const uint8_t *information,
                     size_t information_length, struct aprs_mice *report);

/**
 * Text of a comment for the display: its telemetry, when it carries some
 * between two '|' in base 91, then the rest of it. Only printable characters
 * are kept, and what does not fit is cut.
 *
 * @param comment: comment or status text.
 * @param length: its length.
 * @param output: filled with the text, NUL terminated.
 * @param capacity: bytes of output, at least 1.
 */
void aprs_format_comment(const uint8_t *comment, size_t length, char *output,
                         size_t capacity);

/**
 * Text of telemetry: "T 114,-,113", a '-' for a channel not sent between
 * others, then the digital channels as " B" and two hex digits.
 *
 * @param telemetry: the telemetry.
 * @param output: filled with the text, empty without telemetry.
 * @param capacity: bytes of output, at least 1.
 */
void aprs_format_telemetry(const struct aprs_telemetry *telemetry,
                           char *output, size_t capacity);

/**
 * Name of a Mic-E message, as the APRS specification gives it.
 * @param report: a decoded report.
 * @return "Off Duty", "En Route", ..., "Custom-3", "Emergency" or "Unknown".
 */
const char *aprs_mice_message_name(const struct aprs_mice *report);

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