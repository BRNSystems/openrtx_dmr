/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/aprs.h"

#include <stdio.h>
#include <string.h>

#define COORDINATE_SCALE 1000000LL

static void format_coordinate(const int32_t coordinate,
                              const uint8_t degree_digits,
                              char *output, const char positiveHemisphere,
                              const char negativeHemisphere)
{
    int64_t absolute = coordinate;
    if (absolute < 0)
        absolute = -absolute;

    uint32_t degrees = (uint32_t)(absolute / COORDINATE_SCALE);
    int64_t remainder = absolute % COORDINATE_SCALE;
    uint32_t minutesHundredths = (uint32_t)(
        (remainder * 6000LL + COORDINATE_SCALE / 2LL) / COORDINATE_SCALE);
    if (minutesHundredths >= 6000U) {
        degrees++;
        minutesHundredths = 0U;
    }

    const uint32_t minutes = minutesHundredths / 100U;
    const uint32_t hundredths = minutesHundredths % 100U;
    const char hemisphere = coordinate < 0 ? negativeHemisphere
                                           : positiveHemisphere;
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
    if ((output == NULL) || (capacity == 0U) || (comment == NULL) ||
        (latitude_microdegrees < -90000000 ||
         latitude_microdegrees > 90000000) ||
        (longitude_microdegrees < -180000000 ||
         longitude_microdegrees > 180000000) ||
        (symbol_table < 33) || (symbol_table > 126) ||
        (symbol < 33) || (symbol > 126))
        return false;

    char latitude[10];
    char longitude[11];
    format_coordinate(latitude_microdegrees, 2U, latitude, 'N', 'S');
    format_coordinate(longitude_microdegrees, 3U, longitude, 'E', 'W');

    const int written = snprintf(output, capacity, "!%s%c%s%c%s",
                                 latitude, symbol_table, longitude,
                                 symbol, comment);
    return (written >= 0) && ((size_t)written < capacity) &&
           ((size_t)written <= APRS_POSITION_MAX_LENGTH);
}

bool aprs_encode_position_frame(const struct ax25_address *source,
                                const int32_t latitude_microdegrees,
                                const int32_t longitude_microdegrees,
                                const char symbol_table, const char symbol,
                                const char *comment, uint8_t *output,
                                const size_t capacity, size_t *output_bits)
{
    static const struct ax25_address destination = {{"APRS"}, 0U};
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
        if (!(((character >= 'A') && (character <= 'Z')) ||
              ((character >= 'a') && (character <= 'z')) ||
              ((character >= '0') && (character <= '9')) ||
              (character == '-')))
            return false;
    }
    return true;
}

bool aprs_format_message(const char *addressee, const char *text,
                         char *output, const size_t capacity)
{
    size_t addresseeLength = 0U;
    if (!valid_addressee(addressee, &addresseeLength) || (text == NULL) ||
        (output == NULL) || (capacity == 0U))
        return false;

    size_t textLength = 0U;
    while ((textLength <= APRS_MESSAGE_MAX_LENGTH) &&
           (text[textLength] != '\0'))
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
    return (written >= 0) && ((size_t)written < capacity) &&
           ((size_t)written <= 11U + APRS_MESSAGE_MAX_LENGTH) &&
           (addresseeLength <= 9U);
}

bool aprs_encode_message_frame(const struct ax25_address *source,
                               const char *addressee, const char *text,
                               uint8_t *output, const size_t capacity,
                               size_t *output_bits)
{
    static const struct ax25_address destination = {{"APRS"}, 0U};
    char information[12U + APRS_MESSAGE_MAX_LENGTH];
    if (!aprs_format_message(addressee, text, information,
                             sizeof(information)))
        return false;

    return ax25_encode_ui(&destination, source, NULL, 0U,
                          (const uint8_t *)information, strlen(information),
                          output, capacity, output_bits);
}

bool aprs_decode_message(const uint8_t *information,
                         const size_t information_length,
                         char *addressee, const size_t addressee_capacity,
                         char *text, const size_t text_capacity,
                         size_t *text_length)
{
    if ((text_length != NULL) && (text_capacity > 0U))
        *text_length = 0U;
    if ((information == NULL) || (addressee == NULL) || (text == NULL) ||
        (text_length == NULL) || (information_length < 12U) ||
        (addressee_capacity < 2U) || (information[0] != ':') ||
        (information[10] != ':'))
        return false;

    size_t addresseeLength = 9U;
    while ((addresseeLength > 0U) &&
           (information[addresseeLength] == ' '))
        addresseeLength--;
    if ((addresseeLength == 0U) ||
        (addresseeLength + 1U > addressee_capacity))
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
    if ((bodyLength == 0U) || (bodyLength >= text_capacity) ||
        (bodyLength > APRS_MESSAGE_MAX_LENGTH))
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