/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/locator.h"
#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <string.h>

/*
 * Pairs of characters, longitude first, each dividing the area of the pair
 * before: 18 fields of 20 by 10 degrees, 10 squares, 24 subsquares, 10 again.
 */
#define PAIRS 4U
#define PAIRS_MIN 2U
#define DEGREE 1000000L      ///< Microdegrees.
#define AREA (360L * DEGREE) ///< Of all fields, in the direction of longitude.
#define FINE 24              ///< Units in a microdegree.
#define LON_START (180L * DEGREE)
#define LAT_START (90L * DEGREE)

static const struct {
    char first;    ///< Character of the first part.
    uint8_t parts; ///< In each direction.
} PAIR[PAIRS] = {
    { 'A', 18 },
    { '0', 10 },
    { 'A', 24 },
    { '0', 10 },
};

/*
 * The characters of one coordinate. It is counted from the start in units of
 * 1/24 of a microdegree, so that the parts are whole numbers.
 */
static void printAxis(char *buf, const int64_t value, const int64_t area)
{
    int64_t rest = value;
    int64_t part = area;

    // The far edge belongs to the last field
    if (rest >= area)
        rest = area - 1;
    if (rest < 0)
        rest = 0;

    for (size_t i = 0; i < PAIRS; i++) {
        part /= PAIR[i].parts;
        buf[2 * i] = (char)(PAIR[i].first + (rest / part));
        rest %= part;
    }
}

void locator_print(char *buf, const int32_t latitude, const int32_t longitude)
{
    printAxis(buf, ((int64_t)longitude + LON_START) * FINE,
              (int64_t)AREA * FINE);
    printAxis(buf + 1, ((int64_t)latitude + LAT_START) * FINE,
              (int64_t)AREA / 2 * FINE);
    buf[LOCATOR_SIZE - 1U] = '\0';
}

static int parseAxis(const char *text, const size_t pairs, const int64_t area,
                     int64_t *value)
{
    int64_t part = area;

    *value = 0;
    for (size_t i = 0; i < pairs; i++) {
        const int digit = toupper((unsigned char)text[2 * i]) - PAIR[i].first;
        if ((digit < 0) || (digit >= PAIR[i].parts))
            return -EINVAL;
        part /= PAIR[i].parts;
        *value += digit * part;
    }

    *value += part / 2;
    return 0;
}

int locator_parse(const char *text, int32_t *latitude, int32_t *longitude)
{
    const size_t length = strlen(text);
    const size_t pairs = length / 2U;
    int64_t lon;
    int64_t lat;

    if (((length % 2U) != 0) || (pairs < PAIRS_MIN) || (pairs > PAIRS))
        return -EINVAL;

    if ((parseAxis(text, pairs, (int64_t)AREA * FINE, &lon) < 0)
        || (parseAxis(text + 1, pairs, (int64_t)AREA / 2 * FINE, &lat) < 0))
        return -EINVAL;

    *longitude = (int32_t)((lon / FINE) - LON_START);
    *latitude = (int32_t)((lat / FINE) - LAT_START);
    return 0;
}
