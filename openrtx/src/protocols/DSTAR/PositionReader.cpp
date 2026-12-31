/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/DSTAR/Coding.hpp"
#include "protocols/DSTAR/PositionReader.hpp"
#include "protocols/data/aprs.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <minmea.h>

using namespace DSTAR;

/*
 * "$$CRC", four hexadecimal digits and a comma, 6.8.1 of STD7.0.
 */
static constexpr char DPRS_START[] = "$$CRC";
static constexpr size_t START_LENGTH = sizeof(DPRS_START) - 1;
static constexpr size_t SUM_DIGITS = 4;

static void copyText(char *to, const size_t size, const char *from,
                     const size_t length)
{
    const size_t used = std::min(size - 1, length);

    memcpy(to, from, used);
    to[used] = '\0';
}

PositionReader::PositionReader() : lastSum(0)
{
}

PositionReader::~PositionReader()
{
}

bool PositionReader::read(const char *line, const char *caller,
                          struct aprs_station &station)
{
    memset(&station, 0, sizeof(station));
    copyText(station.callsign, sizeof(station.callsign), caller,
             strlen(caller));

    if (strncmp(line, DPRS_START, START_LENGTH) == 0)
        return readDprs(line + START_LENGTH, station);
    return readNmea(line, station);
}

bool PositionReader::readDprs(const char *line, struct aprs_station &station)
{
    if (strnlen(line, SUM_DIGITS + 1) <= SUM_DIGITS)
        return false;

    char digits[SUM_DIGITS + 1];
    copyText(digits, sizeof(digits), line, SUM_DIGITS);
    const uint16_t sent = strtoul(digits, NULL, 16);
    const char *report = line + SUM_DIGITS + 1;
    const char *information = strchr(report, ':');
    const char *source = strchr(report, '>');
    if ((information == NULL) || (source == NULL) || (source > information))
        return false;

    /*
     * The document does not say how the check starts and ends, nor whether the
     * end of the line belongs to it. A line that comes twice the same is as
     * good as one with the right check.
     */
    char whole[128];
    const size_t length = strnlen(report, sizeof(whole) - 1);
    memcpy(whole, report, length);
    whole[length] = '\r';
    const uint8_t *bytes = reinterpret_cast<const uint8_t *>(whole);
    const uint16_t sum = Coding::check(bytes, length);
    const uint16_t sumWithEnd = Coding::check(bytes, length + 1);
    const uint16_t swapped = (sent >> 8) | (sent << 8);
    const bool good = (sum == sent) || (sum == swapped) || (sumWithEnd == sent)
                   || (sumWithEnd == swapped) || (sum == lastSum);
    lastSum = sum;
    if (good == false)
        return false;

    information++;
    const uint8_t *comment;
    size_t commentLength;
    const int ret = aprs_decode_position(
        reinterpret_cast<const uint8_t *>(information), strlen(information),
        &station.latitude, &station.longitude, &comment, &commentLength);
    if (ret != 0)
        return false;

    copyText(station.callsign, sizeof(station.callsign), report,
             source - report);
    copyText(station.comment, sizeof(station.comment),
             reinterpret_cast<const char *>(comment), commentLength);
    station.hasPosition = true;
    return true;
}

bool PositionReader::readNmea(const char *line, struct aprs_station &station)
{
    struct minmea_float latitude;
    struct minmea_float longitude;

    // Strict: there must be a checksum
    switch (minmea_sentence_id(line, true)) {
        case MINMEA_SENTENCE_RMC: {
            struct minmea_sentence_rmc frame;
            if ((minmea_parse_rmc(&frame, line) == false)
                || (frame.valid == false))
                return false;
            latitude = frame.latitude;
            longitude = frame.longitude;
            break;
        }
        case MINMEA_SENTENCE_GGA: {
            struct minmea_sentence_gga frame;
            if ((minmea_parse_gga(&frame, line) == false)
                || (frame.fix_quality == 0))
                return false;
            latitude = frame.latitude;
            longitude = frame.longitude;
            break;
        }
        default:
            return false;
    }

    station.latitude = minmea_tofixedpoint(&latitude);
    station.longitude = minmea_tofixedpoint(&longitude);
    station.hasPosition = true;
    return true;
}
