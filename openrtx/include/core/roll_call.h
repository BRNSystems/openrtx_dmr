/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ROLL_CALL_H
#define ROLL_CALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The stations checked in to a net, docs/specs/emcom.md. The list is a CSV
 * file on the volume, read when the tool opens and written after a change:
 *
 *     number,station,state,time_utc,heard_utc
 *     1,OM0ABC,traffic,2026-12-31 19:02:11,2026-12-31 19:20:45
 */

#define ROLL_DIR "/nets"
#define ROLL_FILE ROLL_DIR "/current.csv" ///< The net under way.
#define ROLL_MAX 60U                      ///< Stations of a net.
#define ROLL_STATION_SIZE 13U             ///< Bytes of a callsign or DMR ID.
#define ROLL_PATH_SIZE 32U                ///< Bytes of a path of a net.

/**
 * What a station said when it checked in, or since.
 */
enum rollState {
    ROLL_IN = 0,   ///< Checked in.
    ROLL_TRAFFIC,  ///< Has messages to pass.
    ROLL_PRIORITY, ///< Has something urgent.
    ROLL_LEFT,     ///< Has left the net.
    ROLL_STATES,   ///< Number of states, not a state.
};

/**
 * A station.
 */
struct rollEntry {
    uint32_t time;                   ///< UTC seconds since 2000, 0 unknown.
    uint32_t heard;                  ///< The same, when it was heard last.
    char station[ROLL_STATION_SIZE]; ///< Callsign or DMR ID, upper case.
    uint8_t state;                   ///< enum rollState.
};

/**
 * The stations in the order they checked in.
 */
struct rollCall {
    struct rollEntry entry[ROLL_MAX]; ///< The first count are valid.
    size_t count;
    uint16_t skipped;                 ///< Lines of the file refused.
};

/**
 * @param state: enum rollState.
 * @return its name, as in the file.
 */
const char *roll_stateName(const uint8_t state);

/**
 * Check a station in. One that has left is in again.
 *
 * @param roll: the list.
 * @param station: letters, digits, '/' and '-', in any case.
 * @param time: UTC seconds since 2000, 0 if not known.
 * @param index: set to its place in the list.
 * @return 0, 1 if it was in the list, -EINVAL for a bad name, -ENOSPC for a
 * full list.
 */
int roll_checkIn(struct rollCall *roll, const char *station,
                 const uint32_t time, size_t *index);

/**
 * A station was heard. Nothing happens for one that is not in the list or
 * was heard later than that already.
 *
 * @param roll: the list.
 * @param station: its callsign or DMR ID, in any case.
 * @param time: UTC seconds since 2000, 0 if not known.
 * @return true if it changed the list.
 */
bool roll_heard(struct rollCall *roll, const char *station,
                const uint32_t time);

/**
 * How long a station has been quiet.
 *
 * @param entry: the station.
 * @param now: UTC seconds since 2000, 0 if not known.
 * @return minutes, 0 if a time is not known or the station has left.
 */
uint32_t roll_quietMinutes(const struct rollEntry *entry, const uint32_t now);

/**
 * @param choice: enum rollQuiet.
 * @return minutes after which a station counts as quiet, 0 for never.
 */
uint32_t roll_quietLimit(const uint8_t choice);

/**
 * Find a station that has been quiet for long.
 *
 * @param roll: the list.
 * @param from: place of the first one looked at, wrapping around.
 * @param now: UTC seconds since 2000.
 * @param limit: minutes, 0 for never.
 * @return its place, or -ENOENT.
 */
int roll_nextQuiet(const struct rollCall *roll, const size_t from,
                   const uint32_t now, const uint32_t limit);

/**
 * @param roll: the list.
 * @param now: UTC seconds since 2000.
 * @param limit: minutes, 0 for never.
 * @return stations that have been quiet for so long.
 */
size_t roll_countQuiet(const struct rollCall *roll, const uint32_t now,
                       const uint32_t limit);

/**
 * Take a station out of the list.
 *
 * @param roll: the list.
 * @param index: its place, below count.
 */
void roll_remove(struct rollCall *roll, const size_t index);

/**
 * @param roll: the list.
 * @param state: enum rollState.
 * @return stations in this state.
 */
size_t roll_count(const struct rollCall *roll, const uint8_t state);

/**
 * Read the net under way.
 *
 * @param roll: the list, empty without a file.
 * @return 0, -ENOMEM, or the file system's error.
 */
int roll_load(struct rollCall *roll);

/**
 * Write the net under way.
 *
 * @param roll: the list.
 * @return 0, -ENOMEM, -ENODEV without a volume, or the file system's error.
 */
int roll_save(const struct rollCall *roll);

/**
 * End the net: its file gets the name of the time of the first check-in,
 * "/nets/20261231-1902.csv", or "/nets/net.csv" without the clock, with a
 * number if that is taken. The list is empty then.
 *
 * @param roll: the list, saved.
 * @param path: set to the path, ROLL_PATH_SIZE bytes.
 * @return 0, -ENOENT without a file, -EEXIST without a free name, or the file
 * system's error.
 */
int roll_close(struct rollCall *roll, char *path);

#ifdef __cplusplus
}
#endif

#endif // ROLL_CALL_H
