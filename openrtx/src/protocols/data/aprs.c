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

// Mic-E, APRS 1.0.1 chapter 10
#define APRS_DTI_MICE '`'            ///< Current Mic-E data type.
#define APRS_DTI_MICE_OLD '\''       ///< Older Mic-E data type.
#define MICE_DEST_LENGTH 6U          ///< Destination characters used.
#define MICE_INFO_LENGTH 9U          ///< Type, 6 bytes, symbol, table.
#define MICE_OFFSET 28               ///< Added to each information byte.
#define MICE_LON_OFFSET_DEGREES 100  ///< Longitude offset bit.
#define MICE_SPEED_WRAP 800U         ///< Speeds from 800 knots wrap.
#define MICE_COURSE_WRAP 400U        ///< Courses from 400 degrees wrap.
#define MICE_ALTITUDE_LENGTH 4U      ///< Three base-91 digits and '}'.
#define MICE_ALTITUDE_BASE (-10000L) ///< Altitude of the value 0, metres.

/** One destination character: its digit and what its range says. */
struct miceChar {
    uint8_t digit;
    bool bit;    ///< Message bit 1, or N, +100 or W.
    bool custom; ///< 'A'-'K': a custom message bit.
};

static int mice_char(const char c, struct miceChar *out)
{
    out->custom = false;
    if ((c >= '0') && (c <= '9')) {
        out->digit = (uint8_t)(c - '0');
        out->bit = false;
    } else if ((c >= 'A') && (c <= 'J')) {
        out->digit = (uint8_t)(c - 'A');
        out->bit = true;
        out->custom = true;
    } else if (c == 'K') {
        out->digit = 0U; // Position ambiguity: a space
        out->bit = true;
        out->custom = true;
    } else if (c == 'L') {
        out->digit = 0U;
        out->bit = false;
    } else if ((c >= 'P') && (c <= 'Y')) {
        out->digit = (uint8_t)(c - 'P');
        out->bit = true;
    } else if (c == 'Z') {
        out->digit = 0U;
        out->bit = true;
    } else {
        return -EINVAL;
    }

    return 0;
}

/*
 * Latitude and message bits from the destination callsign; the longitude
 * offset and the hemisphere come back through offset and west.
 */
static int mice_destination(const char *destination, struct aprs_mice *report,
                            bool *offset, bool *west)
{
    struct miceChar chars[MICE_DEST_LENGTH];

    for (size_t i = 0U; i < MICE_DEST_LENGTH; i++) {
        if (mice_char(destination[i], &chars[i]) != 0)
            return -EINVAL;
    }

    int64_t minutes = 0; // Hundredths of a minute
    for (size_t i = 2U; i < MICE_DEST_LENGTH; i++)
        minutes = minutes * 10 + chars[i].digit;
    const int64_t degrees = chars[0].digit * 10 + chars[1].digit;
    if ((degrees > APRS_MAX_LATITUDE) || (minutes >= HUNDREDTHS_PER_DEGREE))
        return -EINVAL;

    int64_t lat = degrees * COORDINATE_SCALE
                + minutes * COORDINATE_SCALE / HUNDREDTHS_PER_DEGREE;
    if (!chars[3].bit)
        lat = -lat;
    report->latitude = (int32_t)lat;
    *offset = chars[4].bit;
    *west = chars[5].bit;

    // Message bits A, B, C; any custom bit makes it a custom message
    uint8_t bits = 0U;
    bool standard = false;
    bool custom = false;
    for (size_t i = 0U; i < 3U; i++) {
        bits = (uint8_t)((bits << 1) | (chars[i].bit ? 1U : 0U));
        if (chars[i].bit && chars[i].custom)
            custom = true;
        else if (chars[i].bit)
            standard = true;
    }

    report->message_index = (uint8_t)(7U - bits);
    if (bits == 0U)
        report->message = APRS_MICE_EMERGENCY;
    else if (standard && custom)
        report->message = APRS_MICE_UNKNOWN;
    else
        report->message = custom ? APRS_MICE_CUSTOM : APRS_MICE_STANDARD;
    return 0;
}

static int mice_longitude(const uint8_t *field, const bool offset,
                          const bool west, int32_t *longitude)
{
    int64_t degrees = (int64_t)field[0] - MICE_OFFSET;
    int64_t minutes = (int64_t)field[1] - MICE_OFFSET;
    const int64_t hundredths = (int64_t)field[2] - MICE_OFFSET;

    if (offset)
        degrees += MICE_LON_OFFSET_DEGREES;
    if ((degrees >= 180) && (degrees <= 189))
        degrees -= 80;
    else if ((degrees >= 190) && (degrees <= 199))
        degrees -= 190;
    if (minutes >= 60)
        minutes -= 60;

    if ((degrees < 0) || (degrees > APRS_MAX_LONGITUDE) || (minutes < 0)
        || (minutes >= 60) || (hundredths < 0) || (hundredths >= 100))
        return -EINVAL;

    int64_t lon = degrees * COORDINATE_SCALE
                + (minutes * 100 + hundredths) * COORDINATE_SCALE
                      / HUNDREDTHS_PER_DEGREE;
    *longitude = (int32_t)(west ? -lon : lon);
    return 0;
}

static void mice_speedCourse(const uint8_t *field, struct aprs_mice *report)
{
    const uint32_t sp = (uint32_t)(field[0] - MICE_OFFSET);
    const uint32_t dc = (uint32_t)(field[1] - MICE_OFFSET);
    const uint32_t se = (uint32_t)(field[2] - MICE_OFFSET);

    uint32_t speed = sp * 10U + dc / 10U;
    uint32_t course = (dc % 10U) * 100U + se;
    if (speed >= MICE_SPEED_WRAP)
        speed -= MICE_SPEED_WRAP;
    if (course >= MICE_COURSE_WRAP)
        course -= MICE_COURSE_WRAP;

    report->speed = (uint16_t)speed;
    report->course = (uint16_t)course;
}

/*
 * The status text, after an optional Kenwood type byte and an optional
 * altitude, three base-91 digits and '}'.
 */
static void mice_status(const uint8_t *text, size_t length,
                        struct aprs_mice *report)
{
    if ((length > 0U) && ((text[0] == '>') || (text[0] == ']'))) {
        text++;
        length--;
    }

    report->has_altitude = false;
    if ((length >= MICE_ALTITUDE_LENGTH) && (text[3] == '}')) {
        int32_t value = 0;
        bool valid = true;
        for (size_t i = 0U; i < 3U; i++) {
            const int digit = (int)text[i] - APRS_BASE91_OFFSET;
            valid = valid && (digit >= 0) && (digit < APRS_BASE91);
            value = value * APRS_BASE91 + digit;
        }
        if (valid) {
            report->altitude = (int32_t)(value + MICE_ALTITUDE_BASE);
            report->has_altitude = true;
            text += MICE_ALTITUDE_LENGTH;
            length -= MICE_ALTITUDE_LENGTH;
        }
    }

    report->comment = text;
    report->comment_length = length;
}

int aprs_decode_mice(const char *destination, const uint8_t *information,
                     const size_t information_length, struct aprs_mice *report)
{
    // A short destination ends at its NUL, which mice_char() refuses
    if ((information_length < MICE_INFO_LENGTH)
        || ((information[0] != APRS_DTI_MICE)
            && (information[0] != APRS_DTI_MICE_OLD)))
        return -EINVAL;

    // Every byte of longitude, speed and course is offset by 28
    for (size_t i = 1U; i < 7U; i++) {
        if (information[i] < MICE_OFFSET)
            return -EINVAL;
    }

    bool offset;
    bool west;
    if ((mice_destination(destination, report, &offset, &west) != 0)
        || (mice_longitude(information + 1U, offset, west, &report->longitude)
            != 0))
        return -EINVAL;

    mice_speedCourse(information + 4U, report);
    report->symbol = (char)information[7];
    report->symbol_table = (char)information[8];
    mice_status(information + MICE_INFO_LENGTH,
                information_length - MICE_INFO_LENGTH, report);
    return 0;
}

const char *aprs_mice_message_name(const struct aprs_mice *report)
{
    static const char *const standard[7] = {
        "Off Duty",  "En Route", "In Service", "Returning",
        "Committed", "Special",  "Priority",
    };
    static const char *const custom[7] = {
        "Custom-0", "Custom-1", "Custom-2", "Custom-3",
        "Custom-4", "Custom-5", "Custom-6",
    };

    switch (report->message) {
        case APRS_MICE_EMERGENCY:
            return "Emergency";
        case APRS_MICE_STANDARD:
            return standard[report->message_index];
        case APRS_MICE_CUSTOM:
            return custom[report->message_index];
        default:
            return "Unknown";
    }
}
