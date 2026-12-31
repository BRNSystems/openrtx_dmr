/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/dfm.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define CODE_BITS 8U             ///< Bits of a code word, 4 of them data.
#define SENSOR_WORDS 7U          ///< Code words of the sensor block.
#define FIX_WORDS 13U            ///< Code words of a data block.
#define UNREADABLE 2U            ///< Errors a code word cannot correct.
#define ERRORS_MAX 16U           ///< In a frame; noise has some 45.
#define CHANNEL_DIGITS 6U        ///< Last sensor channel of a DFM-06.
#define PARTS_ALL 3U             ///< Both parts of a number.
#define REPORTS_WAIT 30U         ///< To wait for a number, about a second each.
#define CM_PER_M 100
#define SERIAL_MODULO 100000000U ///< Digits that are shown.

/**
 * What a data block is, its last nibble.
 */
enum fixBlock {
    FIX_COUNTER = 0,
    FIX_LATITUDE = 2,
    FIX_LONGITUDE = 3,
    FIX_ALTITUDE = 4,
    FIX_TIME = 8,
};

#define BLOCKS_POSITION ((1U << FIX_LATITUDE) | (1U << FIX_LONGITUDE))

/*
 * Correct a code word of the extended Hamming (8,4) code.
 *
 * @param errors: the wrong bits are added.
 * @param valid: cleared if they are too many.
 * @return its four data bits.
 */
static uint8_t correct(const uint8_t word, uint8_t *errors, bool *valid)
{
    // Parity bits that each data bit takes part in, the first one highest
    static const uint8_t SYNDROMES[] = { 0x7, 0xB, 0xD, 0xE };
    uint8_t data = word >> 4;
    uint8_t syndrome = word & 0x0FU;

    for (size_t i = 0; i < sizeof(SYNDROMES); i++) {
        if (data & (8U >> i))
            syndrome ^= SYNDROMES[i];
    }
    if (syndrome == 0U)
        return data;

    // A single one: that parity bit was wrong
    const bool parityBit = ((syndrome & (syndrome - 1U)) == 0U);
    for (size_t i = 0; i < sizeof(SYNDROMES); i++) {
        if (syndrome == SYNDROMES[i]) {
            *errors += 1U;
            return data ^ (8U >> i);
        }
    }
    if (!parityBit)
        *valid = false;
    *errors += parityBit ? 1U : UNREADABLE;

    return data;
}

/*
 * Read a block. Its code words are the columns of a table that is sent row
 * by row.
 *
 * @param start: first bit of the block.
 * @param words: number of code words.
 * @return a nibble for each of them, the first one highest.
 */
static uint64_t readBlock(const uint8_t *bits, const size_t start,
                          const size_t words, uint8_t *errors, bool *valid)
{
    uint64_t nibbles = 0;

    *valid = true;
    for (size_t column = 0; column < words; column++) {
        uint8_t word = 0;
        for (size_t row = 0; row < CODE_BITS; row++) {
            const size_t i = start + (row * words) + column;
            word = (word << 1) | ((bits[i / 8U] >> (7U - (i % 8U))) & 1U);
        }
        nibbles = (nibbles << 4) | correct(word, errors, valid);
    }

    return nibbles;
}

int dfm_decode(const uint8_t *bits, struct dfmFrame *frame)
{
    size_t start = SENSOR_WORDS * CODE_BITS;

    frame->errors = 0;
    frame->sensor = readBlock(bits, 0, SENSOR_WORDS, &frame->errors,
                              &frame->sensorValid);
    for (size_t i = 0; i < DFM_FIXES; i++) {
        frame->fixes[i] = readBlock(bits, start, FIX_WORDS, &frame->errors,
                                    &frame->fixValid[i]);
        start += FIX_WORDS * CODE_BITS;
    }

    return (frame->errors <= ERRORS_MAX) ? 0 : -EBADMSG;
}

/*
 * The serial number of a DFM-06: six decimal digits. It must come twice, as
 * a newer sonde has something else there and goes on to higher channels.
 */
static void trackDigits(struct dfmTracker *tracker, const uint32_t digits)
{
    for (size_t i = 0; i < CHANNEL_DIGITS; i++) {
        if (((digits >> (4U * i)) & 0x0FU) > 9U)
            return;
    }

    if ((tracker->parts != 0U) && (tracker->serial == digits))
        tracker->parts = PARTS_ALL;
    else
        tracker->parts = 1U;
    tracker->serial = digits;
}

/*
 * The other sondes: 16 bits and a nibble that is 0 with the upper half of the
 * number and 1 with the lower one.
 */
static void trackHalf(struct dfmTracker *tracker, const uint32_t sensor)
{
    const uint8_t half = sensor & 0x0FU;
    const uint32_t value = (sensor >> 4) & 0xFFFFU;

    if (half > 1U)
        return;
    if (half == 0U)
        tracker->serial = (tracker->serial & 0xFFFFU) | (value << 16);
    else
        tracker->serial = (tracker->serial & 0xFFFF0000U) | value;
    tracker->parts |= 1U << half;
}

/*
 * The number is in the highest channel, which depends on the type. Channels
 * take turns, so when one comes the second time it is known.
 */
static void trackSensor(struct dfmTracker *tracker, const uint32_t sensor)
{
    const uint8_t channel = sensor >> 24;

    if ((channel < CHANNEL_DIGITS) || (channel < tracker->highest))
        return;
    if (channel > tracker->highest) {
        tracker->highest = channel;
        tracker->parts = 0;
        tracker->serial = 0;
    }
    if (tracker->parts == PARTS_ALL)
        return;

    if (channel == CHANNEL_DIGITS)
        trackDigits(tracker, sensor & 0xFFFFFFU);
    else
        trackHalf(tracker, sensor);
}

/*
 * Take a data block.
 *
 * @return true if it was the last one of a report.
 */
static bool trackFix(struct dfmTracker *tracker, const uint64_t block)
{
    struct sondeData *data = &tracker->data;
    const uint8_t kind = block & 0x0FU;
    const uint32_t value = (uint32_t)(block >> 20);
    const uint16_t extra = (uint16_t)(block >> 4);

    switch (kind) {
        case FIX_COUNTER:
            data->number = value & 0xFFU;
            tracker->blocks = 0;
            return false;

        case FIX_LATITUDE:
            data->latitude = (int32_t)value / 10;
            data->speed = extra;
            break;

        case FIX_LONGITUDE:
            data->longitude = (int32_t)value / 10;
            data->heading = extra / 100U;
            break;

        case FIX_ALTITUDE:
            data->altitude = (int32_t)value / CM_PER_M;
            data->climb = (int16_t)extra;
            break;

        case FIX_TIME:
            data->satellites = extra >> 8;
            return false;

        default:
            return false;
    }
    tracker->blocks |= 1U << kind;

    // Latitude and longitude of the same second come before the height
    const bool complete = (kind == FIX_ALTITUDE)
                       && ((tracker->blocks & BLOCKS_POSITION)
                           == BLOCKS_POSITION);
    if (kind == FIX_ALTITUDE)
        tracker->blocks = 0;
    return complete;
}

static bool isPossible(const struct sondeData *data)
{
    return (data->latitude >= -90000000) && (data->latitude <= 90000000)
        && (data->longitude >= -180000000) && (data->longitude <= 180000000)
        && ((data->latitude != 0) || (data->longitude != 0))
        && (data->altitude > -1000) && (data->altitude < 60000)
        && (data->heading <= 360U);
}

static void finish(struct dfmTracker *tracker, struct sondeData *data)
{
    *data = tracker->data;
    data->make = SONDE_DFM;
    data->hasPosition = isPossible(data);
    data->inFlight = 0;
    data->falling = 0;

    if (tracker->parts != PARTS_ALL)
        strcpy(data->serial, "DFM");
    else if (tracker->highest == CHANNEL_DIGITS)
        sniprintf(data->serial, sizeof(data->serial), "%06lX",
                  (unsigned long)tracker->serial);
    else
        sniprintf(data->serial, sizeof(data->serial), "%lu",
                  (unsigned long)(tracker->serial % SERIAL_MODULO));
}

bool dfm_track(struct dfmTracker *tracker, const struct dfmFrame *frame,
               struct sondeData *data)
{
    bool complete = false;

    if (frame->sensorValid)
        trackSensor(tracker, frame->sensor);

    for (size_t i = 0; i < DFM_FIXES; i++) {
        if (!frame->fixValid[i])
            tracker->blocks = 0;
        else if (trackFix(tracker, frame->fixes[i]))
            complete = true;
    }
    if (!complete)
        return false;

    // One sonde under two names would be two in the list
    if ((tracker->parts != PARTS_ALL) && (tracker->reports < REPORTS_WAIT)) {
        tracker->reports++;
        return false;
    }

    finish(tracker, data);
    return true;
}
