/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/aprs_beacon.h"
#include "core/position.h"
#include "core/utils.h"
#include "protocols/data/aprs.h"
#include <stdio.h>
#include <string.h>

#define MS_PER_S 1000U
#define FULL_CIRCLE 360U
#define STAYS_MAX 7U        ///< Doublings, more than the longest time needs.
#define M_PER_KM 1000U
#define M_PER_NMI 1852U     ///< International nautical mile.
#define TENTHS_PER_M 10000U ///< Tenths of a millimetre in a metre.
#define TENTHS_PER_FT 3048U ///< And in an international foot.
#define KNOTS_MAX 999U
#define WEATHER_CODE '_'    ///< Its data extension is the wind.
#define CODE_FIRST '!'
#define CODE_LAST '~'
#define DEFAULT_SYMBOL "/>"

/*
 * Seconds, so that the longest fits.
 */
static const uint16_t setSeconds[APRS_BEACON_NUM] = {
    [APRS_BEACON_OFF] = 0,    [APRS_BEACON_1M] = 60,    [APRS_BEACON_2M] = 120,
    [APRS_BEACON_5M] = 300,   [APRS_BEACON_10M] = 600,  [APRS_BEACON_15M] = 900,
    [APRS_BEACON_30M] = 1800, [APRS_BEACON_60M] = 3600,
};

static const uint16_t slowSeconds[APRS_SLOW_NUM] = {
    [APRS_SLOW_5M] = 300,   [APRS_SLOW_10M] = 600,  [APRS_SLOW_15M] = 900,
    [APRS_SLOW_20M] = 1200, [APRS_SLOW_30M] = 1800, [APRS_SLOW_60M] = 3600,
};

static const uint16_t fastSeconds[APRS_FAST_NUM] = {
    [APRS_FAST_30S] = 30, [APRS_FAST_1M] = 60,  [APRS_FAST_2M] = 120,
    [APRS_FAST_3M] = 180, [APRS_FAST_5M] = 300,
};

static const uint16_t moveMetres[APRS_MOVE_NUM] = {
    [APRS_MOVE_OFF] = 0,    [APRS_MOVE_100M] = 100, [APRS_MOVE_200M] = 200,
    [APRS_MOVE_300M] = 300, [APRS_MOVE_500M] = 500, [APRS_MOVE_1KM] = 1000,
    [APRS_MOVE_2KM] = 2000, [APRS_MOVE_3KM] = 3000,
};

/**
 * How somebody moves, docs/specs/aprs-beacons.md. The method is that of
 * http://www.hamhud.net/hh2/smartbeacon.html, the numbers are our own.
 */
struct profile {
    uint8_t low;    ///< km/h, slow below.
    uint8_t high;   ///< km/h, fast from here on.
    uint8_t angle;  ///< Degrees, least turn.
    uint8_t turnS;  ///< Least time to a beacon at a turn.
    uint16_t slope; ///< Degrees x km/h, more of a turn at a low speed.
};

static const struct profile profiles[APRS_SMART_NUM] = {
    [APRS_SMART_FOOT] = {
        .low = 3, .high = 6, .angle = 30, .turnS = 60, .slope = 100,
    },
    [APRS_SMART_BICYCLE] = {
        .low = 5, .high = 25, .angle = 28, .turnS = 30, .slope = 200,
    },
    [APRS_SMART_CAR] = {
        .low = 8, .high = 100, .angle = 25, .turnS = 15, .slope = 400,
    },
};

/*
 * Symbols in common use, APRS Protocol Reference 1.0.1, appendix 2:
 * https://hamwaves.com/aprs/doc/aprs101.pdf
 */
static const struct {
    char symbol[3];
    const char *name;
} symbols[] = {
    { "/>", "Car" },        { "/[", "Person" },    { "/b", "Bicycle" },
    { "/<", "Motorcycle" }, { "/v", "Van" },       { "/j", "Jeep" },
    { "/k", "Truck" },      { "/u", "Big truck" }, { "/R", "Camper" },
    { "/U", "Bus" },        { "/=", "Train" },     { "/s", "Motor boat" },
    { "/Y", "Sailboat" },   { "/'", "Aircraft" },  { "/^", "Jet" },
    { "/X", "Helicopter" }, { "/O", "Balloon" },   { "/-", "House" },
    { "/;", "Camp" },       { "/$", "Phone" },     { "/l", "Laptop" },
    { "/e", "Horse" },      { "/a", "Ambulance" }, { "/f", "Fire truck" },
};

static const struct profile *profileOf(const struct aprsBeaconPlan *plan)
{
    if ((plan->smart == APRS_SMART_OFF) || (plan->smart >= APRS_SMART_NUM))
        return NULL;

    return &profiles[plan->smart];
}

static uint32_t metresOf(const struct aprsBeaconPlan *plan)
{
    return (plan->move < APRS_MOVE_NUM) ? moveMetres[plan->move] : 0;
}

/*
 * An entry of a table of times, the last one for a value out of range.
 */
static uint32_t secondsOf(const uint16_t *table, const size_t size,
                          const uint8_t index)
{
    return table[(index < size) ? index : (size - 1)];
}

void aprsBeacon_fix(const gps_t *gps, const settings_t *s,
                    struct aprsFix *fix)
{
    struct position pos;
    const uint8_t source = position_toSend(&pos, gps, s);

    memset(fix, 0, sizeof(*fix));
    fix->valid = (source != POSITION_NONE);
    fix->latitude = pos.latitude;
    fix->longitude = pos.longitude;
    // Height and speed are those of the GPS
    if (source != POSITION_GPS)
        return;

    fix->altitude = gps->altitude;
    fix->hasAltitude = (gps->fix_type == FIX_TYPE_3D);
    fix->speed = gps->speed;
    // 0 stands for unknown in APRS, north is 360
    if ((gps->speed >= APRS_BEACON_MOVING_KMH) && (gps->tmg_true >= 0)) {
        fix->course = (uint16_t)gps->tmg_true % FULL_CIRCLE;
        if (fix->course == 0)
            fix->course = FULL_CIRCLE;
    }
}

void aprsBeacon_settings(const settings_t *s, struct aprsBeaconPlan *plan,
                         struct aprsBeaconText *text)
{
    plan->interval = s->aprsBeacon;
    plan->move = s->aprsMove;
    plan->smart = s->aprsSmart;
    plan->slow = s->aprsSlow;
    plan->fast = s->aprsFast;
    plan->decay = (s->aprsDecay != 0);
    text->symbol = s->aprsSymbol;
    text->comment = s->aprsComment;
    text->data = s->aprsData;
}

bool aprsBeacon_wanted(const struct aprsBeaconPlan *plan)
{
    return (profileOf(plan) != NULL) || (metresOf(plan) != 0)
        || ((plan->interval != APRS_BEACON_OFF)
            && (plan->interval < APRS_BEACON_NUM));
}

static uint32_t distanceTo(const struct aprsBeaconMemory *last,
                           const struct aprsFix *fix)
{
    return gps_distance(last->latitude, last->longitude, fix->latitude,
                        fix->longitude);
}

/*
 * Whether the longer times of standing still count: more than one beacon came
 * from here. The speed and the course a GPS gives in a house are noise.
 */
static bool isStanding(const struct aprsBeaconMemory *last,
                       const struct aprsBeaconPlan *plan,
                       const struct aprsFix *fix)
{
    return plan->decay && last->known && (last->stays != 0)
        && (!fix->valid || (distanceTo(last, fix) < APRS_BEACON_STAY_M));
}

static uint32_t smartSeconds(const struct profile *p,
                             const struct aprsBeaconPlan *plan,
                             const uint32_t speed, uint8_t *pace)
{
    const uint32_t slow = secondsOf(slowSeconds, APRS_SLOW_NUM, plan->slow);
    const uint32_t fast = secondsOf(fastSeconds, APRS_FAST_NUM, plan->fast);

    if (speed >= p->high) {
        *pace = APRS_PACE_FAST;
        return fast;
    }

    const uint32_t between = (speed != 0) ? ((fast * p->high) / speed) : slow;
    if ((speed < p->low) || (between >= slow)) {
        *pace = APRS_PACE_SLOW;
        return slow;
    }

    *pace = APRS_PACE_SPEED;
    return between;
}

uint32_t aprsBeacon_interval(const struct aprsBeaconMemory *last,
                             const struct aprsBeaconPlan *plan,
                             const struct aprsFix *fix, uint8_t *pace)
{
    const struct profile *p = profileOf(plan);
    const bool standing = isStanding(last, plan, fix);
    uint8_t found = APRS_PACE_SET;
    uint32_t ms;

    if (p != NULL)
        ms = smartSeconds(p, plan, (fix->valid && !standing) ? fix->speed : 0,
                          &found);
    else
        ms = secondsOf(setSeconds, APRS_BEACON_NUM, plan->interval);
    ms *= MS_PER_S;

    if (ms == 0) {
        found = APRS_PACE_NONE;
        ms = APRS_BEACON_NEVER;
    } else if (standing && (ms < APRS_BEACON_DECAY_MS)) {
        found = APRS_PACE_STANDING;
        for (uint8_t i = 0; (i < last->stays) && (ms < APRS_BEACON_DECAY_MS);
             i++)
            ms *= 2;
        if (ms > APRS_BEACON_DECAY_MS)
            ms = APRS_BEACON_DECAY_MS;
    }

    if (pace != NULL)
        *pace = found;
    return ms;
}

static bool isTurn(const struct aprsBeaconMemory *last,
                   const struct aprsBeaconPlan *plan, const struct aprsFix *fix,
                   const uint32_t age)
{
    const struct profile *p = profileOf(plan);

    if ((p == NULL) || isStanding(last, plan, fix)
        || (age < (p->turnS * MS_PER_S)) || (fix->speed < p->low)
        || (fix->course == APRS_BEACON_COURSE_NONE)
        || (last->course == APRS_BEACON_COURSE_NONE))
        return false;

    uint32_t turn = (fix->course > last->course) ?
                        (fix->course - last->course) :
                        (last->course - fix->course);
    if (turn > (FULL_CIRCLE / 2))
        turn = FULL_CIRCLE - turn;

    return turn > (p->angle + ((uint32_t)p->slope / fix->speed));
}

enum aprsBeaconReason aprsBeacon_due(const struct aprsBeaconMemory *last,
                                     const struct aprsBeaconPlan *plan,
                                     const struct aprsFix *fix,
                                     const uint32_t now)
{
    if (!fix->valid || !aprsBeacon_wanted(plan))
        return APRS_REASON_NONE;
    if (!last->known)
        return APRS_REASON_FIRST;

    const uint32_t age = now - last->at;
    if (isTurn(last, plan, fix, age))
        return APRS_REASON_TURN;
    if (age < APRS_BEACON_MIN_MS)
        return APRS_REASON_NONE;
    if (last->cut)
        return APRS_REASON_AGAIN;
    if (age >= aprsBeacon_interval(last, plan, fix, NULL))
        return APRS_REASON_TIME;

    const uint32_t metres = metresOf(plan);
    if ((metres != 0) && (distanceTo(last, fix) >= metres))
        return APRS_REASON_MOVE;

    return APRS_REASON_NONE;
}

void aprsBeacon_sent(struct aprsBeaconMemory *last, const struct aprsFix *fix,
                     const enum aprsBeaconReason reason, const uint32_t now)
{
    if (last->known && (distanceTo(last, fix) < APRS_BEACON_STAY_M)) {
        // The repetition of one cut off is the same beacon
        if ((last->stays < STAYS_MAX) && !last->cut)
            last->stays++;
    } else {
        last->stays = 0;
    }

    last->at = now;
    last->latitude = fix->latitude;
    last->longitude = fix->longitude;
    last->course = fix->course;
    last->reason = reason;
    last->known = true;
    last->cut = false;
}

void aprsBeacon_cut(struct aprsBeaconMemory *last)
{
    last->cut = last->known;
}

void aprsBeacon_status(const struct aprsBeaconMemory *last,
                       const struct aprsBeaconPlan *plan,
                       const struct aprsFix *fix, const uint32_t now,
                       struct aprsBeaconStatus *status)
{
    memset(status, 0, sizeof(*status));
    status->sent = last->known;
    status->last = last->reason;
    status->ageMs = last->known ? (now - last->at) : 0;
    status->intervalMs = aprsBeacon_interval(last, plan, fix, &status->pace);
    status->due = aprsBeacon_due(last, plan, fix, now);

    if (!aprsBeacon_wanted(plan))
        status->hold = APRS_HOLD_OFF;
    else if (!fix->valid)
        status->hold = APRS_HOLD_POSITION;

    if (last->known && last->cut)
        status->waitMs = APRS_BEACON_MIN_MS;
    else
        status->waitMs = status->intervalMs;
    if ((status->due != APRS_REASON_NONE) || !last->known)
        status->waitMs = 0;
    else if (status->waitMs != APRS_BEACON_NEVER)
        status->waitMs = (status->waitMs > status->ageMs) ?
                             (status->waitMs - status->ageMs) :
                             0;
}

/*
 * What follows the symbol: course and speed, the altitude, the text.
 */
static void formatRest(const struct aprsBeaconText *text,
                       const struct aprsFix *fix, const char code, char *rest,
                       const size_t size)
{
    size_t used = 0;

    rest[0] = '\0';
    if (((text->data & APRS_DATA_COURSE) != 0) && (code != WEATHER_CODE)
        && (fix->course != APRS_BEACON_COURSE_NONE)) {
        uint32_t knots = ((fix->speed * M_PER_KM) + (M_PER_NMI / 2))
                       / M_PER_NMI;
        if (knots > KNOTS_MAX)
            knots = KNOTS_MAX;
        used += (size_t)snprintf(rest, size, "%03u/%03lu", fix->course,
                                 (unsigned long)knots);
    }
    if (((text->data & APRS_DATA_ALTITUDE) != 0) && fix->hasAltitude
        && (fix->altitude >= 0)) {
        const uint32_t feet =
            (((uint32_t)fix->altitude * TENTHS_PER_M) + (TENTHS_PER_FT / 2))
            / TENTHS_PER_FT;
        used += (size_t)snprintf(rest + used, size - used, "/A=%06lu",
                                 (unsigned long)feet);
    }
    snprintf(rest + used, size - used, "%s", text->comment);

    // Kept for telemetry and other uses, chapters 6 and 13
    for (char *p = rest; *p != '\0'; p++) {
        if ((*p == '|') || (*p == '~'))
            *p = ' ';
    }
}

size_t aprsBeacon_format(const struct aprsBeaconText *text,
                         const struct aprsFix *fix, char *info)
{
    char rest[44]; // Longest comment, chapter 6, and the NUL
    const char *symbol = aprsBeacon_symbolValid(text->symbol) ? text->symbol :
                                                                DEFAULT_SYMBOL;

    formatRest(text, fix, symbol[1], rest, sizeof(rest));
    if (!aprs_format_position(fix->latitude, fix->longitude, symbol[0],
                              symbol[1], rest, info, APRS_BEACON_INFO_SIZE))
        return 0;

    return strlen(info);
}

static bool isTable(const char c)
{
    return (c == '/') || (c == '\\') || ((c >= '0') && (c <= '9'))
        || ((c >= 'A') && (c <= 'Z'));
}

bool aprsBeacon_symbolValid(const char *symbol)
{
    return isTable(symbol[0]) && (symbol[1] >= CODE_FIRST)
        && (symbol[1] <= CODE_LAST);
}

static size_t findSymbol(const char *symbol)
{
    size_t i = 0;

    while ((i < ARRAY_SIZE(symbols))
           && (strncmp(symbols[i].symbol, symbol, 2) != 0))
        i++;

    return i;
}

const char *aprsBeacon_symbolName(const char *symbol)
{
    const size_t i = findSymbol(symbol);

    return (i < ARRAY_SIZE(symbols)) ? symbols[i].name : NULL;
}

void aprsBeacon_symbolStep(char *symbol, const bool up)
{
    const size_t count = ARRAY_SIZE(symbols);
    size_t i = findSymbol(symbol);

    if (i == count)
        i = 0;
    else
        i = (i + (up ? 1 : (count - 1))) % count;
    memcpy(symbol, symbols[i].symbol, sizeof(symbols[i].symbol));
}

void aprsBeacon_symbolTurn(char *symbol, const bool code)
{
    if (!aprsBeacon_symbolValid(symbol))
        strcpy(symbol, DEFAULT_SYMBOL);

    if (code) {
        symbol[1] = (symbol[1] == CODE_LAST) ? CODE_FIRST : (symbol[1] + 1);
        return;
    }

    do {
        symbol[0] = (symbol[0] == '\\') ? '/' : (symbol[0] + 1);
    } while (!isTable(symbol[0]));
}
