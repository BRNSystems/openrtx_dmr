/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/dsc.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INFO_BITS 7U    ///< Information bits of a symbol.
#define ID_SYMBOLS 5U   ///< Two digits each.
#define DIGITS_MAX 100U ///< Symbols from here on are not digits.
#define NATURE_FIRST 100U
#define NATURE_EPIRB 112U
#define VHF_CHANNEL 90U      ///< First symbol of a channel number.
#define CHANNEL_MODULO 1000U ///< Above it is how a duplex channel is used.

/*
 * ITU-R M.493-16, annex 1, 8.1.1; 112 stands for an EPIRB in table A1-4.2.
 */
static const char *const natures[] = {
    "fire, explosion", "flooding", "collision",    "grounding",       "listing",
    "sinking",         "adrift",   "undesignated", "abandoning ship", "piracy",
    "man overboard",   "unknown",  "EPIRB",
};

uint8_t dsc_symbol(const uint16_t bits)
{
    uint8_t value = 0;
    uint8_t zeros = 0;

    // The lowest information bit comes first, the highest check bit first
    for (size_t i = 0; i < INFO_BITS; i++) {
        if ((bits >> (DSC_SYMBOL_BITS - 1U - i)) & 1U)
            value |= 1U << i;
        else
            zeros++;
    }

    return (zeros == (bits & 7U)) ? value : DSC_SYMBOL_BAD;
}

static bool isEnd(const uint8_t symbol)
{
    return (symbol == DSC_END_REQUEST) || (symbol == DSC_END_ANSWER)
        || (symbol == DSC_END_OTHER);
}

/*
 * Correct the one symbol whose copies are both valid but different.
 */
static int tryOther(const uint8_t *first, const uint8_t *second, uint8_t *call,
                    const size_t length, const uint8_t wrong)
{
    for (size_t i = 0; i < length; i++) {
        const uint8_t other = second[i + 1U];
        if ((first[i + 1U] == DSC_SYMBOL_BAD) || (other == DSC_SYMBOL_BAD))
            continue;
        if ((call[i] ^ other) == wrong) {
            call[i] = other;
            return length;
        }
    }

    return -EBADMSG;
}

int dsc_assemble(const uint8_t *first, const uint8_t *second,
                 const size_t count, uint8_t *call)
{
    uint8_t check = 0;
    size_t length = 0;

    // Only one of the two format specifiers is under the error check
    for (size_t i = 1; i < count; i++) {
        uint8_t symbol = first[i];
        if (symbol == DSC_SYMBOL_BAD)
            symbol = second[i];

        if ((length > 0) && isEnd(call[length - 1U])) {
            if (symbol == DSC_SYMBOL_BAD)
                return -EBADMSG;
            check ^= symbol;
            if (check == 0)
                return length;
            return tryOther(first, second, call, length, check);
        }

        if (symbol == DSC_SYMBOL_BAD)
            return -EBADMSG;
        call[length] = symbol;
        length++;
        check ^= symbol;
    }

    return -EAGAIN;
}

/*
 * Read an identity.
 *
 * @param digits: digits kept of the ten.
 * @return false if it is none; five symbols of 126 are none, but allowed.
 */
static bool readId(const uint8_t *symbols, char id[DSC_ID_SIZE],
                   const size_t digits)
{
    id[0] = '\0';
    if (symbols[0] == DSC_COMMAND_NONE)
        return true;

    for (size_t i = 0; i < ID_SYMBOLS; i++) {
        if (symbols[i] >= DIGITS_MAX)
            return false;
        id[i * 2U] = '0' + (symbols[i] / 10U);
        id[(i * 2U) + 1U] = '0' + (symbols[i] % 10U);
    }
    id[digits] = '\0';

    return true;
}

#define MMSI_DIGITS 9U
#define ATIS_DIGITS 10U

/*
 * Degrees and minutes to microdegrees.
 */
static int32_t microdegrees(const uint32_t degrees, const uint32_t minutes)
{
    return (int32_t)((degrees * 1000000U) + ((minutes * 1000000U) + 30U) / 60U);
}

/*
 * Read a position: quadrant, latitude DDMM, longitude DDDMM. Nines stand for
 * none.
 */
static void readPosition(const uint8_t *symbols, struct dscCall *call)
{
    uint8_t digits[ID_SYMBOLS * 2U];

    for (size_t i = 0; i < ID_SYMBOLS; i++) {
        if (symbols[i] >= DIGITS_MAX)
            return;
        digits[i * 2U] = symbols[i] / 10U;
        digits[(i * 2U) + 1U] = symbols[i] % 10U;
    }

    const uint32_t lat = (digits[1] * 10U) + digits[2];
    const uint32_t latMin = (digits[3] * 10U) + digits[4];
    const uint32_t lon = (digits[5] * 100U) + (digits[6] * 10U) + digits[7];
    const uint32_t lonMin = (digits[8] * 10U) + digits[9];
    if ((digits[0] > 3U) || (lat > 90U) || (latMin > 59U) || (lon > 180U)
        || (lonMin > 59U))
        return;

    call->latitude = microdegrees(lat, latMin);
    call->longitude = microdegrees(lon, lonMin);
    if (digits[0] & 2U)
        call->latitude = -call->latitude;
    if (digits[0] & 1U)
        call->longitude = -call->longitude;
    call->hasPosition = true;
}

static void readTime(const uint8_t *symbols, struct dscCall *call)
{
    if ((symbols[0] > 23U) || (symbols[1] > 59U))
        return;

    call->hour = symbols[0];
    call->minute = symbols[1];
    call->hasTime = true;
}

/*
 * What all calls about a distress have: its nature, the position, the time
 * and how to go on.
 */
#define DISTRESS_SYMBOLS 9U

static bool readDistress(const uint8_t *symbols, struct dscCall *call)
{
    if ((symbols[0] < NATURE_FIRST) || (symbols[0] > NATURE_EPIRB))
        return false;

    call->nature = symbols[0];
    readPosition(&symbols[1], call);
    readTime(&symbols[6], call);
    return true;
}

/*
 * The rest of a call that is not about a distress.
 */
static void readMessage(const uint8_t *symbols, const size_t count,
                        struct dscCall *call)
{
    if (call->command == DSC_COMMAND_POSITION) {
        if (count >= ID_SYMBOLS)
            readPosition(symbols, call);
        if (count >= (ID_SYMBOLS + 3U))
            readTime(&symbols[ID_SYMBOLS + 1U], call);
    } else if ((count >= 3U) && (symbols[0] == VHF_CHANNEL)
               && (symbols[1] < DIGITS_MAX) && (symbols[2] < DIGITS_MAX)) {
        call->channel = (symbols[1] * 100U) + symbols[2];
    }
}

/*
 * Symbols from the category on, without the end.
 */
static bool readCall(const uint8_t *symbols, const size_t count,
                     struct dscCall *call)
{
    const size_t header = 1U + ID_SYMBOLS + 1U;
    if ((count < header) || !readId(&symbols[1], call->self, MMSI_DIGITS))
        return false;

    call->category = symbols[0];
    call->command = symbols[header - 1U];
    symbols += header;

    const size_t left = count - header;
    switch (call->category) {
        case DSC_CATEGORY_DISTRESS:
            return (left == (ID_SYMBOLS + DISTRESS_SYMBOLS))
                && readId(symbols, call->distress, MMSI_DIGITS)
                && readDistress(&symbols[ID_SYMBOLS], call);

        case DSC_CATEGORY_ROUTINE:
        case DSC_CATEGORY_SAFETY:
        case DSC_CATEGORY_URGENCY:
            if (left < 1U)
                return false;
            readMessage(&symbols[1], left - 1U, call);
            return true;

        default:
            return false;
    }
}

int dsc_parse(const uint8_t *symbols, const size_t count, struct dscCall *call)
{
    memset(call, 0, sizeof(*call));
    if (count < 2U)
        return -EBADMSG;

    call->format = symbols[0];
    call->end = symbols[count - 1U];
    symbols++;
    const size_t left = count - 2U;
    bool valid = false;

    switch (call->format) {
        case DSC_FORMAT_ATIS:
            valid = (left == ID_SYMBOLS)
                 && readId(symbols, call->self, ATIS_DIGITS);
            break;

        case DSC_FORMAT_DISTRESS:
            call->category = DSC_CATEGORY_DISTRESS;
            valid = (left == (ID_SYMBOLS + DISTRESS_SYMBOLS))
                 && readId(symbols, call->self, MMSI_DIGITS)
                 && readDistress(&symbols[ID_SYMBOLS], call);
            break;

        case DSC_FORMAT_ALL:
            valid = readCall(symbols, left, call);
            break;

        case DSC_FORMAT_AREA:
            valid = (left > ID_SYMBOLS)
                 && readCall(&symbols[ID_SYMBOLS], left - ID_SYMBOLS, call);
            break;

        case DSC_FORMAT_GROUP:
        case DSC_FORMAT_SHIP:
        case DSC_FORMAT_AUTOMATIC:
            valid = (left > ID_SYMBOLS)
                 && readId(symbols, call->address, MMSI_DIGITS)
                 && readCall(&symbols[ID_SYMBOLS], left - ID_SYMBOLS, call);
            break;

        default:
            break;
    }

    return (valid && (call->self[0] != '\0')) ? 0 : -EBADMSG;
}

bool dsc_isDistress(const struct dscCall *call)
{
    return call->category == DSC_CATEGORY_DISTRESS;
}

/*
 * Add to a text; what does not fit is cut.
 */
__attribute__((format(printf, 3, 4))) static void
append(char *text, const size_t size, const char *format, ...)
{
    const size_t used = strlen(text);
    va_list args;

    va_start(args, format);
    vsniprintf(text + used, size - used, format, args);
    va_end(args);
}

static void appendPosition(const struct dscCall *call, char *text,
                           const size_t size)
{
    if (call->hasPosition) {
        // Whole minutes were sent
        const uint32_t lat = ((labs(call->latitude) * 6L) + 50000L) / 100000L;
        const uint32_t lon = ((labs(call->longitude) * 6L) + 50000L) / 100000L;
        append(text, size, " %02u %02u%c %03u %02u%c", (unsigned)(lat / 60U),
               (unsigned)(lat % 60U), (call->latitude < 0) ? 'S' : 'N',
               (unsigned)(lon / 60U), (unsigned)(lon % 60U),
               (call->longitude < 0) ? 'W' : 'E');
    } else {
        append(text, size, " no position");
    }

    if (call->hasTime)
        append(text, size, " %02u:%02u UTC", call->hour, call->minute);
}

static void describeDistress(const struct dscCall *call, char *text,
                             const size_t size)
{
    const char *kind = "relay";

    if (call->command == DSC_COMMAND_DISTRESS_ACK) {
        // A station that acknowledges its own alert takes it back
        const bool own = (strcmp(call->self, call->distress) == 0);
        kind = own ? "cancelled" : "ack";
    } else if (call->end == DSC_END_ANSWER) {
        kind = "relay ack";
    }

    if (call->format == DSC_FORMAT_DISTRESS)
        append(text, size, "Distress:");
    else
        append(text, size, "Distress %s: %s", kind, call->distress);
    append(text, size, " %s", natures[call->nature - NATURE_FIRST]);
    appendPosition(call, text, size);
}

static const char *categoryName(const uint8_t category)
{
    switch (category) {
        case DSC_CATEGORY_URGENCY:
            return "Urgency";
        case DSC_CATEGORY_SAFETY:
            return "Safety";
        default:
            return "Routine";
    }
}

void dsc_describe(const struct dscCall *call, char *text, const size_t size)
{
    text[0] = '\0';
    if (dsc_isDistress(call)) {
        describeDistress(call, text, size);
        return;
    }

    append(text, size, "%s to ", categoryName(call->category));
    if (call->format == DSC_FORMAT_ALL)
        append(text, size, "all");
    else if (call->format == DSC_FORMAT_AREA)
        append(text, size, "an area");
    else
        append(text, size, "%s", call->address);

    if (call->command == DSC_COMMAND_TEST)
        append(text, size, ": test");
    else if (call->command == DSC_COMMAND_POSITION)
        append(text, size, ": position");
    else if (call->command == DSC_COMMAND_UNABLE)
        append(text, size, ": unable to comply");
    else if (call->channel != 0U)
        append(text, size, ": channel %u", call->channel % CHANNEL_MODULO);
    else
        append(text, size, ": call");

    if (call->end == DSC_END_ANSWER)
        append(text, size, ", answer");
    if (call->hasPosition)
        appendPosition(call, text, size);
}
