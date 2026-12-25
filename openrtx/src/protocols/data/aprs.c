/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/aprs.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define COORDINATE_SCALE 1000000LL

static void format_coordinate(const int32_t coordinate,
                              const uint8_t degree_digits, char *output,
                              const char positiveHemisphere,
                              const char negativeHemisphere)
{
    int64_t absolute = coordinate;
    if (absolute < 0)
        absolute = -absolute;

    uint32_t degrees = (uint32_t)(absolute / COORDINATE_SCALE);
    int64_t remainder = absolute % COORDINATE_SCALE;
    uint32_t minutesHundredths =
        (uint32_t)((remainder * 6000LL + COORDINATE_SCALE / 2LL)
                   / COORDINATE_SCALE);
    if (minutesHundredths >= 6000U) {
        degrees++;
        minutesHundredths = 0U;
    }

    const uint32_t minutes = minutesHundredths / 100U;
    const uint32_t hundredths = minutesHundredths % 100U;
    const char hemisphere = coordinate < 0 ? negativeHemisphere :
                                             positiveHemisphere;
    if (degree_digits == 2U) {
        output[0] = (char)('0' + (degrees / 10U) % 10U);
        output[1] = (char)('0' + degrees % 10U);
        output[2] = (char)('0' + minutes / 10U);
        output[3] = (char)('0' + minutes % 10U);
        output[4] = '.';
        output[5] = (char)('0' + hundredths / 10U);
        output[6] = (char)('0' + hundredths % 10U);
        output[7] = hemisphere;
        output[8] = '\0';
    } else {
        output[0] = (char)('0' + degrees / 100U);
        output[1] = (char)('0' + (degrees / 10U) % 10U);
        output[2] = (char)('0' + degrees % 10U);
        output[3] = (char)('0' + minutes / 10U);
        output[4] = (char)('0' + minutes % 10U);
        output[5] = '.';
        output[6] = (char)('0' + hundredths / 10U);
        output[7] = (char)('0' + hundredths % 10U);
        output[8] = hemisphere;
        output[9] = '\0';
    }
}

bool aprs_format_position(const int32_t latitude_microdegrees,
                          const int32_t longitude_microdegrees,
                          const char symbol_table, const char symbol,
                          const char *comment, char *output,
                          const size_t capacity)
{
    if ((output == NULL) || (capacity == 0U) || (comment == NULL)
        || (latitude_microdegrees < -90000000
            || latitude_microdegrees > 90000000)
        || (longitude_microdegrees < -180000000
            || longitude_microdegrees > 180000000)
        || (symbol_table < 33) || (symbol_table > 126) || (symbol < 33)
        || (symbol > 126))
        return false;

    char latitude[10];
    char longitude[11];
    format_coordinate(latitude_microdegrees, 2U, latitude, 'N', 'S');
    format_coordinate(longitude_microdegrees, 3U, longitude, 'E', 'W');

    const int written = snprintf(output, capacity, "!%s%c%s%c%s", latitude,
                                 symbol_table, longitude, symbol, comment);
    return (written >= 0) && ((size_t)written < capacity)
        && ((size_t)written <= APRS_POSITION_MAX_LENGTH);
}

bool aprs_encode_position_frame(const struct ax25_address *source,
                                const int32_t latitude_microdegrees,
                                const int32_t longitude_microdegrees,
                                const char symbol_table, const char symbol,
                                const char *comment, uint8_t *output,
                                const size_t capacity, size_t *output_bits)
{
    static const struct ax25_address destination = { { "APRS" }, 0U, false };
    char information[APRS_POSITION_MAX_LENGTH + 1U];

    if (!aprs_format_position(latitude_microdegrees, longitude_microdegrees,
                              symbol_table, symbol, comment, information,
                              sizeof(information)))
        return false;

    return ax25_encode_ui(&destination, source, NULL, 0U,
                          (const uint8_t *)information, strlen(information),
                          output, capacity, output_bits);
}

static bool valid_addressee(const char *addressee, size_t *length)
{
    if (addressee == NULL)
        return false;

    *length = 0U;
    while ((*length < 10U) && (addressee[*length] != '\0'))
        (*length)++;
    if ((*length == 0U) || (*length > 9U))
        return false;
    for (size_t i = 0U; i < *length; i++) {
        const char character = addressee[i];
        if (!(((character >= 'A') && (character <= 'Z'))
              || ((character >= 'a') && (character <= 'z'))
              || ((character >= '0') && (character <= '9'))
              || (character == '-')))
            return false;
    }
    return true;
}

bool aprs_format_message(const char *addressee, const char *text, char *output,
                         const size_t capacity)
{
    size_t addresseeLength = 0U;
    if (!valid_addressee(addressee, &addresseeLength) || (text == NULL)
        || (output == NULL) || (capacity == 0U))
        return false;

    size_t textLength = 0U;
    while ((textLength <= APRS_MESSAGE_MAX_LENGTH)
           && (text[textLength] != '\0'))
        textLength++;
    if ((textLength == 0U) || (textLength > APRS_MESSAGE_MAX_LENGTH))
        return false;
    for (size_t i = 0U; i < textLength; i++)
        if ((text[i] < ' ') || (text[i] > '~'))
            return false;

    char normalizedAddressee[10];
    for (size_t i = 0U; i < addresseeLength; i++) {
        char character = addressee[i];
        if ((character >= 'a') && (character <= 'z'))
            character = (char)(character - 'a' + 'A');
        normalizedAddressee[i] = character;
    }
    normalizedAddressee[addresseeLength] = '\0';

    const int written = snprintf(output, capacity, ":%-9.9s:%s",
                                 normalizedAddressee, text);
    return (written >= 0) && ((size_t)written < capacity)
        && ((size_t)written <= 11U + APRS_MESSAGE_MAX_LENGTH)
        && (addresseeLength <= 9U);
}

bool aprs_encode_message_frame(const struct ax25_address *source,
                               const char *addressee, const char *text,
                               uint8_t *output, const size_t capacity,
                               size_t *output_bits)
{
    static const struct ax25_address destination = { { "APRS" }, 0U, false };
    char information[12U + APRS_MESSAGE_MAX_LENGTH];
    if (!aprs_format_message(addressee, text, information, sizeof(information)))
        return false;

    return ax25_encode_ui(&destination, source, NULL, 0U,
                          (const uint8_t *)information, strlen(information),
                          output, capacity, output_bits);
}

bool aprs_decode_message(const uint8_t *information,
                         const size_t information_length, char *addressee,
                         const size_t addressee_capacity, char *text,
                         const size_t text_capacity, size_t *text_length)
{
    if ((text_length != NULL) && (text_capacity > 0U))
        *text_length = 0U;
    if ((information == NULL) || (addressee == NULL) || (text == NULL)
        || (text_length == NULL) || (information_length < 12U)
        || (addressee_capacity < 2U) || (information[0] != ':')
        || (information[10] != ':'))
        return false;

    size_t addresseeLength = 9U;
    while ((addresseeLength > 0U) && (information[addresseeLength] == ' '))
        addresseeLength--;
    if ((addresseeLength == 0U) || (addresseeLength + 1U > addressee_capacity))
        return false;

    char parsedAddressee[10];
    memcpy(parsedAddressee, information + 1U, addresseeLength);
    parsedAddressee[addresseeLength] = '\0';
    size_t validatedLength = 0U;
    if (!valid_addressee(parsedAddressee, &validatedLength))
        return false;

    size_t bodyLength = information_length - 11U;
    for (size_t i = 0U; i < bodyLength; i++) {
        if (information[11U + i] == '{') {
            bodyLength = i;
            break;
        }
    }
    if ((bodyLength == 0U) || (bodyLength >= text_capacity)
        || (bodyLength > APRS_MESSAGE_MAX_LENGTH))
        return false;
    for (size_t i = 0U; i < bodyLength; i++)
        if ((information[11U + i] < ' ') || (information[11U + i] > '~'))
            return false;

    memcpy(addressee, parsedAddressee, addresseeLength + 1U);
    memcpy(text, information + 11U, bodyLength);
    text[bodyLength] = '\0';
    *text_length = bodyLength;
    return true;
}
// Data type identifiers and field sizes, APRS Protocol Reference 1.0.1,
// chapters 5, 8 and 9: http://www.aprs.org/doc/APRS101.PDF
#define APRS_DTI_POSITION '!'
#define APRS_DTI_POSITION_MSG '='
#define APRS_DTI_POSITION_TIME '/'
#define APRS_DTI_POSITION_TIME_MSG '@'
#define APRS_DTI_STATUS '>'
#define APRS_TIMESTAMP_LENGTH 7U
#define APRS_UNCOMPRESSED_LENGTH 19U
#define APRS_COMPRESSED_LENGTH 13U
#define APRS_BASE91_OFFSET 33
#define APRS_BASE91 91
#define APRS_LAT_PER_DEGREE 380926LL ///< Compressed latitude units, chapter 9
#define APRS_LON_PER_DEGREE 190463LL ///< Compressed longitude units
#define APRS_MAX_LATITUDE 90LL
#define APRS_MAX_LONGITUDE 180LL
#define HUNDREDTHS_PER_DEGREE 6000LL ///< Hundredths of a minute

/**
 * Parse `digits` decimal digits followed by `.mm`, the degrees and minutes of
 * an uncompressed coordinate. A space, position ambiguity, counts as zero.
 */
static int parse_dm(const uint8_t *field, const size_t digits,
                    int64_t *microdegrees)
{
    int64_t degrees = 0;
    int64_t hundredths = 0;

    for (size_t i = 0U; i < digits + 5U; i++) {
        const uint8_t character = field[i];
        if (i == digits + 2U) {
            if (character != '.')
                return -EINVAL;
            continue;
        }

        int64_t value = 0;
        if ((character >= '0') && (character <= '9'))
            value = character - '0';
        else if (character != ' ')
            return -EINVAL;

        if (i < digits)
            degrees = degrees * 10 + value;
        else
            hundredths = hundredths * 10 + value;
    }

    if (hundredths >= HUNDREDTHS_PER_DEGREE)
        return -EINVAL;

    *microdegrees = degrees * COORDINATE_SCALE
                  + hundredths * COORDINATE_SCALE / HUNDREDTHS_PER_DEGREE;
    return 0;
}

static int parse_uncompressed(const uint8_t *field, int32_t *latitude,
                              int32_t *longitude)
{
    int64_t lat = 0;
    int64_t lon = 0;

    if ((parse_dm(field, 2U, &lat) != 0)
        || (parse_dm(field + 9U, 3U, &lon) != 0))
        return -EINVAL;

    if (field[7] == 'S')
        lat = -lat;
    else if (field[7] != 'N')
        return -EINVAL;

    if (field[17] == 'W')
        lon = -lon;
    else if (field[17] != 'E')
        return -EINVAL;

    if ((lat > APRS_MAX_LATITUDE * COORDINATE_SCALE)
        || (lat < -APRS_MAX_LATITUDE * COORDINATE_SCALE)
        || (lon > APRS_MAX_LONGITUDE * COORDINATE_SCALE)
        || (lon < -APRS_MAX_LONGITUDE * COORDINATE_SCALE))
        return -EINVAL;

    *latitude = (int32_t)lat;
    *longitude = (int32_t)lon;
    return 0;
}

static int parse_base91(const uint8_t *field, int64_t *value)
{
    *value = 0;
    for (size_t i = 0U; i < 4U; i++) {
        const int digit = (int)field[i] - APRS_BASE91_OFFSET;
        if ((digit < 0) || (digit >= APRS_BASE91))
            return -EINVAL;
        *value = *value * APRS_BASE91 + digit;
    }
    return 0;
}

static int parse_compressed(const uint8_t *field, int32_t *latitude,
                            int32_t *longitude)
{
    int64_t y = 0;
    int64_t x = 0;

    if ((parse_base91(field + 1U, &y) != 0)
        || (parse_base91(field + 5U, &x) != 0))
        return -EINVAL;

    const int64_t lat = APRS_MAX_LATITUDE * COORDINATE_SCALE
                      - y * COORDINATE_SCALE / APRS_LAT_PER_DEGREE;
    const int64_t lon = x * COORDINATE_SCALE / APRS_LON_PER_DEGREE
                      - APRS_MAX_LONGITUDE * COORDINATE_SCALE;
    if ((lat < -APRS_MAX_LATITUDE * COORDINATE_SCALE)
        || (lon > APRS_MAX_LONGITUDE * COORDINATE_SCALE))
        return -EINVAL;

    *latitude = (int32_t)lat;
    *longitude = (int32_t)lon;
    return 0;
}

int aprs_decode_position(const uint8_t *information,
                         const size_t information_length, int32_t *latitude,
                         int32_t *longitude, const uint8_t **comment,
                         size_t *comment_length)
{
    if (information_length == 0U)
        return -EINVAL;

    size_t start = 1U;
    switch (information[0]) {
        case APRS_DTI_POSITION:
        case APRS_DTI_POSITION_MSG:
            break;
        case APRS_DTI_POSITION_TIME:
        case APRS_DTI_POSITION_TIME_MSG:
            start += APRS_TIMESTAMP_LENGTH;
            break;
        default:
            return -EINVAL;
    }

    if (information_length < start + APRS_COMPRESSED_LENGTH)
        return -EINVAL;

    // An uncompressed latitude starts with a digit, or a space when ambiguous
    const uint8_t *field = information + start;
    const bool uncompressed = ((field[0] >= '0') && (field[0] <= '9'))
                           || (field[0] == ' ');
    size_t length = APRS_COMPRESSED_LENGTH;
    int ret;
    if (uncompressed) {
        length = APRS_UNCOMPRESSED_LENGTH;
        if (information_length < start + length)
            return -EINVAL;
        ret = parse_uncompressed(field, latitude, longitude);
    } else {
        ret = parse_compressed(field, latitude, longitude);
    }

    if (ret != 0)
        return ret;

    *comment = field + length;
    *comment_length = information_length - start - length;
    return 0;
}

int aprs_decode_status(const uint8_t *information,
                       const size_t information_length, const uint8_t **text,
                       size_t *text_length)
{
    if ((information_length == 0U) || (information[0] != APRS_DTI_STATUS))
        return -EINVAL;

    *text = information + 1U;
    *text_length = information_length - 1U;
    return 0;
}
