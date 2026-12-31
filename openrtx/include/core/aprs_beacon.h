/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_BEACON_H
#define APRS_BEACON_H

#include "core/gps.h"
#include "core/settings.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Own APRS position reports, docs/specs/aprs-beacons.md: when the next one is
 * due and what is in it. Pure logic: the caller has the time and the GPS.
 */

#define APRS_BEACON_MIN_MS 30000U     ///< Least time between two, turns aside.
#define APRS_BEACON_STAY_M 100U       ///< Within this the radio stands still.
#define APRS_BEACON_DECAY_MS 3600000U ///< Standing still: longest time.
#define APRS_BEACON_MOVING_KMH 3U     ///< From here on the course is one.
#define APRS_BEACON_COURSE_NONE 0U    ///< Course not known.
#define APRS_BEACON_NEVER UINT32_MAX  ///< No beacon by time.
#define APRS_BEACON_INFO_SIZE 64U     ///< Information field, with the NUL.

/**
 * Where the radio is, from the GPS.
 */
struct aprsFix {
    int32_t latitude;  ///< Microdegrees.
    int32_t longitude; ///< Microdegrees.
    int16_t altitude;  ///< Metres, with hasAltitude.
    uint16_t speed;    ///< km/h.
    uint16_t course;   ///< 1 to 360 degrees, or APRS_BEACON_COURSE_NONE.
    bool valid;        ///< There is a fix; without one nothing else counts.
    bool hasAltitude;
};

/**
 * When beacons are wanted, all zero for never.
 */
struct aprsBeaconPlan {
    uint8_t interval; ///< enum aprsBeacon.
    uint8_t move;     ///< enum aprsMove.
    uint8_t smart;    ///< enum aprsSmart, in place of interval.
    uint8_t slow;     ///< enum aprsSlow.
    uint8_t fast;     ///< enum aprsFast.
    bool decay;       ///< Longer and longer times standing still.
};

/**
 * What a position is sent with.
 */
struct aprsBeaconText {
    const char *symbol;  ///< Table and code.
    const char *comment; ///< Its text.
    uint8_t data;        ///< enum aprsData.
};

/**
 * Why a beacon is due, or the last one was.
 */
enum aprsBeaconReason {
    APRS_REASON_NONE = 0, ///< It is not.
    APRS_REASON_FIRST,    ///< None was sent since the switching on.
    APRS_REASON_TIME,     ///< The time is over.
    APRS_REASON_MOVE,     ///< Far enough from the last one.
    APRS_REASON_TURN,     ///< Another course.
    APRS_REASON_AGAIN,    ///< The last one was cut off.
    APRS_REASON_PTT,      ///< Sent with the PTT.
    APRS_REASON_SOS,      ///< It was an SOS beacon.
};

/**
 * Where the time between two beacons comes from.
 */
enum aprsBeaconPace {
    APRS_PACE_NONE = 0, ///< There is none.
    APRS_PACE_SET,      ///< The time set.
    APRS_PACE_SLOW,     ///< That of a low speed.
    APRS_PACE_SPEED,    ///< Between slow and fast.
    APRS_PACE_FAST,     ///< That of a high speed.
    APRS_PACE_STANDING, ///< Standing still, longer than the one set.
};

/**
 * What is kept of the last beacon, all zero at power-on.
 */
struct aprsBeaconMemory {
    uint32_t at;      ///< Tick, ms.
    int32_t latitude; ///< Microdegrees.
    int32_t longitude;
    uint16_t course;  ///< As of struct aprsFix.
    uint8_t stays;    ///< Beacons in a row sent from the same place.
    uint8_t reason;   ///< enum aprsBeaconReason.
    bool known;       ///< One was sent, the fields above are valid.
    bool cut;         ///< It was cut off.
};

/**
 * Why a beacon that is wanted does not go out.
 */
enum aprsBeaconHold {
    APRS_HOLD_NONE = 0,  ///< Nothing holds it.
    APRS_HOLD_OFF,       ///< None is wanted.
    APRS_HOLD_MODE,      ///< Not the APRS mode, and no frequency is set.
    APRS_HOLD_CALLSIGN,  ///< No callsign.
    APRS_HOLD_POSITION,  ///< No position.
    APRS_HOLD_TX,        ///< The radio may not transmit by itself.
    APRS_HOLD_FREQUENCY, ///< The frequency is outside the radio's bands.
    APRS_HOLD_RADIO,     ///< The radio is in use: a scan, a file.
    APRS_HOLD_CHANNEL,   ///< Due, waits for a quiet channel.
    APRS_HOLD_AWAY,      ///< On the frequency for it.
};

/**
 * When and why the next beacon goes out, for the UI.
 */
struct aprsBeaconStatus {
    uint32_t waitMs;     ///< To the next, or APRS_BEACON_NEVER: by moving.
    uint32_t intervalMs; ///< Between two, or APRS_BEACON_NEVER.
    uint32_t ageMs;      ///< Of the last one, with sent.
    uint8_t pace;        ///< enum aprsBeaconPace, of intervalMs.
    uint8_t due;         ///< enum aprsBeaconReason, of one that is due.
    uint8_t last;        ///< enum aprsBeaconReason, of the last one.
    uint8_t hold;        ///< enum aprsBeaconHold.
    bool sent;           ///< There was one.
};

/**
 * Take what a beacon needs from the GPS, or the fixed position where it may
 * be sent (position_toSend()).
 *
 * @param gps: the GPS.
 * @param s: the settings.
 * @param fix: filled.
 */
void aprsBeacon_fix(const gps_t *gps, const settings_t *s,
                    struct aprsFix *fix);

/**
 * The plan and the text of the settings.
 *
 * @param s: the settings.
 * @param plan: filled.
 * @param text: filled, its texts are those of s.
 */
void aprsBeacon_settings(const settings_t *s, struct aprsBeaconPlan *plan,
                         struct aprsBeaconText *text);

/**
 * @param plan: the plan.
 * @return true if it may ever ask for a beacon.
 */
bool aprsBeacon_wanted(const struct aprsBeaconPlan *plan);

/**
 * Time between two beacons, as things are now.
 *
 * @param last: the last beacon.
 * @param plan: when they are wanted.
 * @param fix: where the radio is.
 * @param pace: filled with the enum aprsBeaconPace, may be NULL.
 * @return ms, or APRS_BEACON_NEVER.
 */
uint32_t aprsBeacon_interval(const struct aprsBeaconMemory *last,
                             const struct aprsBeaconPlan *plan,
                             const struct aprsFix *fix, uint8_t *pace);

/**
 * Whether a beacon is due.
 *
 * @param last: the last beacon.
 * @param plan: when they are wanted.
 * @param fix: where the radio is.
 * @param now: tick, ms.
 * @return why, or APRS_REASON_NONE.
 */
enum aprsBeaconReason aprsBeacon_due(const struct aprsBeaconMemory *last,
                                     const struct aprsBeaconPlan *plan,
                                     const struct aprsFix *fix,
                                     const uint32_t now);

/**
 * Note a beacon that is being sent.
 *
 * @param last: the last beacon, becomes this one.
 * @param fix: the position in it.
 * @param reason: why it is sent.
 * @param now: tick, ms.
 */
void aprsBeacon_sent(struct aprsBeaconMemory *last, const struct aprsFix *fix,
                     const enum aprsBeaconReason reason, const uint32_t now);

/**
 * The last beacon was cut off: it is due again, not before APRS_BEACON_MIN_MS.
 *
 * @param last: the last beacon.
 */
void aprsBeacon_cut(struct aprsBeaconMemory *last);

/**
 * When and why the next beacon goes out. All but the hold is filled in, which
 * is APRS_HOLD_OFF, APRS_HOLD_POSITION or APRS_HOLD_NONE.
 *
 * @param last: the last beacon.
 * @param plan: when they are wanted.
 * @param fix: where the radio is.
 * @param now: tick, ms.
 * @param status: filled.
 */
void aprsBeacon_status(const struct aprsBeaconMemory *last,
                       const struct aprsBeaconPlan *plan,
                       const struct aprsFix *fix, const uint32_t now,
                       struct aprsBeaconStatus *status);

/**
 * Write the information field of a position report.
 *
 * @param text: what it is sent with.
 * @param fix: the position, valid.
 * @param info: filled, APRS_BEACON_INFO_SIZE bytes.
 * @return its length, 0 if there is no such position.
 */
size_t aprsBeacon_format(const struct aprsBeaconText *text,
                         const struct aprsFix *fix, char *info);

/**
 * Whether two characters are a symbol of APRS: the table / or \, or an
 * overlay 0-9 or A-Z, and a code ! to ~.
 *
 * @param symbol: table and code.
 * @return true if they are.
 */
bool aprsBeacon_symbolValid(const char *symbol);

/**
 * @param symbol: table and code.
 * @return the name of a common symbol, or NULL.
 */
const char *aprsBeacon_symbolName(const char *symbol);

/**
 * Step to the next common symbol; from any other one to the first.
 *
 * @param symbol: table and code, changed.
 * @param up: false for the one before.
 */
void aprsBeacon_symbolStep(char *symbol, const bool up);

/**
 * Step one of the two characters through all it can be.
 *
 * @param symbol: table and code, changed.
 * @param code: the code, else the table.
 */
void aprsBeacon_symbolTurn(char *symbol, const bool code);

#ifdef __cplusplus
}
#endif

#endif // APRS_BEACON_H
