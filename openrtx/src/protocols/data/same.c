/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/same.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "core/utils.h"

#define EVENT_POS 9U     ///< Of the event in the header.
#define PLACES_POS 12U   ///< Of the dash before the first place.
#define PLACE_LENGTH 7U  ///< A place and the dash before it.
#define PLACES_MAX 31U
#define WANTED_STATE 2U  ///< Digits of a state wanted.
#define WANTED_COUNTY 5U ///< Digits of a state and its county.
#define COUNTRY 0U       ///< State number of the whole country.
#define TAIL_SIZE 28     ///< ", 99:59 from 23:59 UTC" and spare.
#define PLACE_SIZE 10
#define MORE_SIZE 5U     ///< " +31" and a NUL.
#define MINUTES_PER_HOUR 60U

struct eventName {
    char code[4];     ///< Three letters.
    const char *name; ///< What it means.
};

struct stateName {
    uint8_t number; ///< ANSI number.
    char name[3];   ///< Letters, or two of our own for a sea or lake.
};

// 47 CFR 11.31 (e)
static const struct eventName events[] = {
    { "ADR", "Administrative Message" },
    { "AVA", "Avalanche Watch" },
    { "AVW", "Avalanche Warning" },
    { "BLU", "Blue Alert" },
    { "BZW", "Blizzard Warning" },
    { "CAE", "Child Abduction Emergency" },
    { "CDW", "Civil Danger Warning" },
    { "CEM", "Civil Emergency Message" },
    { "CFA", "Coastal Flood Watch" },
    { "CFW", "Coastal Flood Warning" },
    { "DMO", "Practice/Demo Warning" },
    { "DSW", "Dust Storm Warning" },
    { "EAN", "Emergency Action Notification" },
    { "EQW", "Earthquake Warning" },
    { "EVI", "Evacuation Immediate" },
    { "EWW", "Extreme Wind Warning" },
    { "FFA", "Flash Flood Watch" },
    { "FFS", "Flash Flood Statement" },
    { "FFW", "Flash Flood Warning" },
    { "FLA", "Flood Watch" },
    { "FLS", "Flood Statement" },
    { "FLW", "Flood Warning" },
    { "FRW", "Fire Warning" },
    { "HLS", "Hurricane Statement" },
    { "HMW", "Hazardous Materials Warning" },
    { "HUA", "Hurricane Watch" },
    { "HUW", "Hurricane Warning" },
    { "HWA", "High Wind Watch" },
    { "HWW", "High Wind Warning" },
    { "LAE", "Local Area Emergency" },
    { "LEW", "Law Enforcement Warning" },
    { "MEP", "Missing Endangered Persons" },
    { "NIC", "National Information Center" },
    { "NMN", "Network Message Notification" },
    { "NPT", "National Periodic Test" },
    { "NUW", "Nuclear Power Plant Warning" },
    { "RHW", "Radiological Hazard Warning" },
    { "RMT", "Required Monthly Test" },
    { "RWT", "Required Weekly Test" },
    { "SMW", "Special Marine Warning" },
    { "SPS", "Special Weather Statement" },
    { "SPW", "Shelter in Place Warning" },
    { "SQW", "Snow Squall Warning" },
    { "SSA", "Storm Surge Watch" },
    { "SSW", "Storm Surge Warning" },
    { "SVA", "Severe Thunderstorm Watch" },
    { "SVR", "Severe Thunderstorm Warning" },
    { "SVS", "Severe Weather Statement" },
    { "TOA", "Tornado Watch" },
    { "TOE", "911 Telephone Outage" },
    { "TOR", "Tornado Warning" },
    { "TRA", "Tropical Storm Watch" },
    { "TRW", "Tropical Storm Warning" },
    { "TSA", "Tsunami Watch" },
    { "TSW", "Tsunami Warning" },
    { "VOW", "Volcano Warning" },
    { "WSA", "Winter Storm Watch" },
    { "WSW", "Winter Storm Warning" },
};

// 47 CFR 11.31 (f); the marine areas, 57 to 98, stay numbers
static const struct stateName states[] = {
    { 1, "AL" },  { 2, "AK" },  { 4, "AZ" },  { 5, "AR" },  { 6, "CA" },
    { 8, "CO" },  { 9, "CT" },  { 10, "DE" }, { 11, "DC" }, { 12, "FL" },
    { 13, "GA" }, { 15, "HI" }, { 16, "ID" }, { 17, "IL" }, { 18, "IN" },
    { 19, "IA" }, { 20, "KS" }, { 21, "KY" }, { 22, "LA" }, { 23, "ME" },
    { 24, "MD" }, { 25, "MA" }, { 26, "MI" }, { 27, "MN" }, { 28, "MS" },
    { 29, "MO" }, { 30, "MT" }, { 31, "NE" }, { 32, "NV" }, { 33, "NH" },
    { 34, "NJ" }, { 35, "NM" }, { 36, "NY" }, { 37, "NC" }, { 38, "ND" },
    { 39, "OH" }, { 40, "OK" }, { 41, "OR" }, { 42, "PA" }, { 44, "RI" },
    { 45, "SC" }, { 46, "SD" }, { 47, "TN" }, { 48, "TX" }, { 49, "UT" },
    { 50, "VT" }, { 51, "VA" }, { 53, "WA" }, { 54, "WV" }, { 55, "WI" },
    { 56, "WY" }, { 60, "AS" }, { 64, "FM" }, { 66, "GU" }, { 68, "MH" },
    { 70, "PW" }, { 72, "PR" }, { 74, "UM" }, { 78, "VI" },
};

static const char originators[][4] = { "WXR", "EAS", "CIV", "PEP" };

/// Events which are no warning, besides those that end with T.
static const char noWarnings[][4] = { "ADR", "DMO", "NMN" };

/// Parts of a county, by the first digit of a place.
static const char *const parts[] = {
    "", "NW", "N", "NE", "W", "C", "E", "SW", "S", "SE",
};

/*
 * Compare with a pattern: 'A' is a capital letter, '0' a digit, '.' any
 * character that prints, all others themselves. A NUL matches nothing.
 */
static bool matches(const char *text, const char *pattern)
{
    for (; *pattern != '\0'; text++, pattern++) {
        const unsigned char c = (unsigned char)*text;
        bool good = (c == (unsigned char)*pattern);

        if (*pattern == 'A')
            good = isupper(c);
        else if (*pattern == '0')
            good = isdigit(c);
        else if (*pattern == '.')
            good = (c < 0x80U) && isprint(c);
        if (!good)
            return false;
    }

    return true;
}

static uint16_t number(const char *text, const size_t digits)
{
    uint16_t value = 0U;

    for (size_t i = 0U; i < digits; i++)
        value = (uint16_t)((value * 10U) + (uint16_t)(text[i] - '0'));

    return value;
}

static bool isOneOf(const char *code, const char list[][4], const size_t count)
{
    for (size_t i = 0U; i < count; i++) {
        if (memcmp(code, list[i], 3U) == 0)
            return true;
    }

    return false;
}

int same_parse(const char *header, struct sameAlert *alert)
{
    if (!matches(header, SAME_START "-AAA-AAA-")
        || !isOneOf(header + SAME_START_LENGTH + 1U, originators,
                    ARRAY_SIZE(originators)))
        return -EBADMSG;

    const char *pos = header + PLACES_POS;
    size_t count = 0U;
    while ((count < PLACES_MAX) && matches(pos, "-000000")) {
        pos += PLACE_LENGTH;
        count++;
    }
    if ((count == 0U) || !matches(pos, "+0000-0000000-........-"))
        return -EBADMSG;

    pos++;
    alert->places = header + PLACES_POS + 1U;
    alert->placeCount = (uint8_t)count;
    alert->minutes =
        (uint16_t)((number(pos, 2U) * MINUTES_PER_HOUR) + number(pos + 2U, 2U));
    alert->day = number(pos + 5U, 3U);
    alert->hour = (uint8_t)number(pos + 8U, 2U);
    alert->minute = (uint8_t)number(pos + 10U, 2U);
    if ((alert->day < 1U) || (alert->day > 366U) || (alert->hour > 23U)
        || (alert->minute > 59U))
        return -EBADMSG;

    memcpy(alert->event, header + EVENT_POS, 3U);
    alert->event[3] = '\0';
    memcpy(alert->sender, pos + 13U, SAME_SENDER_LENGTH);
    size_t length = SAME_SENDER_LENGTH;
    while ((length > 0U) && (alert->sender[length - 1U] == ' '))
        length--;
    alert->sender[length] = '\0';

    return (int)((size_t)(pos - header) + SAME_AFTER_PLACES);
}

bool same_isTest(const char *event)
{
    return (event[2] == 'T')
        || isOneOf(event, noWarnings, ARRAY_SIZE(noWarnings));
}

/*
 * Whether an alert names a county, or the whole state it is in; county 0 is
 * any of the state.
 */
static bool names(const struct sameAlert *alert, const uint16_t state,
                  const uint16_t county)
{
    for (size_t i = 0U; i < alert->placeCount; i++) {
        const char *place = alert->places + (i * PLACE_LENGTH);
        const uint16_t placeState = number(place + 1U, 2U);
        const uint16_t placeCounty = number(place + 3U, 3U);

        if ((placeState == COUNTRY) && (placeCounty == 0U))
            return true;
        if ((placeState == state)
            && ((placeCounty == county) || (placeCounty == 0U)
                || (county == 0U)))
            return true;
    }

    return false;
}

bool same_isFor(const struct sameAlert *alert, const char *wanted)
{
    bool any = false;

    while (*wanted != '\0') {
        const size_t digits = strspn(wanted, "0123456789");
        size_t used = 1U;

        if (digits >= WANTED_COUNTY) {
            used = WANTED_COUNTY;
        } else if (digits != 0U) {
            used = digits;
        }
        if ((digits >= WANTED_COUNTY) || (digits == WANTED_STATE)) {
            const uint16_t county = (used == WANTED_COUNTY) ?
                                        number(wanted + WANTED_STATE, 3U) :
                                        0U;
            any = true;
            if (names(alert, number(wanted, WANTED_STATE), county))
                return true;
        }
        wanted += used;
    }

    return !any;
}

static const char *eventText(const char *event)
{
    for (size_t i = 0U; i < ARRAY_SIZE(events); i++) {
        if (memcmp(events[i].code, event, 3U) == 0)
            return events[i].name;
    }

    return NULL;
}

/*
 * A place in letters and digits: OH173, OH069NW, OH, US.
 */
static void placeText(const char *place, char text[PLACE_SIZE])
{
    const uint16_t state = number(place + 1U, 2U);
    const uint16_t county = number(place + 3U, 3U);
    char name[3] = { place[1], place[2], '\0' };

    for (size_t i = 0U; i < ARRAY_SIZE(states); i++) {
        if (states[i].number == state)
            memcpy(name, states[i].name, sizeof(name));
    }

    if ((state == COUNTRY) && (county == 0U))
        sniprintf(text, PLACE_SIZE, "US");
    else if ((county == 0U) && isupper((unsigned char)name[0]))
        sniprintf(text, PLACE_SIZE, "%s", name);
    else
        sniprintf(text, PLACE_SIZE, "%s%.3s%s", name, place + 3U,
                  parts[place[0] - '0']);
}

void same_describe(const struct sameAlert *alert, char *text, const size_t size)
{
    char tail[TAIL_SIZE];
    const int tailLength = sniprintf(tail, sizeof(tail),
                                     ", %u:%02u from %02u:%02u UTC",
                                     alert->minutes / MINUTES_PER_HOUR,
                                     alert->minutes % MINUTES_PER_HOUR,
                                     alert->hour, alert->minute);

    const char *name = eventText(alert->event);
    int used = sniprintf(text, size,
                         "%s:", (name != NULL) ? name : alert->event);

    // Room for the places and for the count of the others
    const size_t room = size - (size_t)tailLength;
    size_t shown = 0U;
    while (shown < alert->placeCount) {
        char place[PLACE_SIZE];
        placeText(alert->places + (shown * PLACE_LENGTH), place);

        const bool last = (shown + 1U) == alert->placeCount;
        const size_t needed = (size_t)used + 1U + strlen(place)
                            + (last ? 1U : MORE_SIZE);
        if (needed > room)
            break;
        used += sniprintf(text + used, size - (size_t)used, " %s", place);
        shown++;
    }

    const unsigned int more = (unsigned int)(alert->placeCount - shown);
    if (more != 0U)
        used += sniprintf(text + used, size - (size_t)used, " +%u", more);
    sniprintf(text + used, size - (size_t)used, "%s", tail);
}
