/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MISSED_CALLS_H
#define MISSED_CALLS_H

#include "core/eventlog.h"
#include "core/rec_file.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Calls to this radio that nobody answered, docs/specs/missed-calls.md: found
 * out of the records of the event log, kept in a file with the name of their
 * recording. Called by the UI thread only.
 */

#define MISSED_PATH "/log/missed.bin" ///< The list, newest first.
#define MISSED_MAX 16U                ///< Calls kept, the oldest dropped.
#define MISSED_ANSWER_MS 60000        ///< Time to answer a call.
#define MISSED_ANSWER_MIN 10U         ///< Shortest answer, 0.1 s.
#define MISSED_FROM_SIZE (EVENTLOG_PARTY_LEN + 1U)

/**
 * One call, stored as it is.
 */
struct missedCall {
    uint32_t time;                 ///< Start, UTC seconds since 2000, or 0.
    uint16_t duration;             ///< Of the longest over, 0.1 s.
    uint8_t mode;                  ///< enum opmode.
    uint8_t overs;                 ///< Overs of the caller, at most 255.
    char from[MISSED_FROM_SIZE];   ///< DMR ID or callsign.
    char recording[REC_NAME_SIZE]; ///< File in REC_DIR, or empty.
    uint8_t seen;                  ///< Not 0 once the list was looked at.
    uint8_t _reserved;             ///< 0.
};

/**
 * The calls kept.
 */
struct missedList {
    struct missedCall call[MISSED_MAX]; ///< Newest first.
    size_t count;
};

/**
 * Who this radio is.
 */
struct missedOwner {
    uint32_t dmrId;       ///< 0 for none.
    const char *callsign; ///< NUL terminated, may be empty.
};

/**
 * What is going on. Zero it before use.
 */
struct missedTracker {
    long long heard;        ///< Tick of the end of the last over of the call.
    long long sent;         ///< Tick of the end of our last transmission.
    struct missedCall call; ///< Waiting for an answer.
    uint8_t sentMode;       ///< Its enum opmode, 0 for none yet.
    bool pending;           ///< call is valid.
};

/**
 * Whether a record is a call to this radio alone: a private DMR call to its
 * ID, or an M17 transmission to its callsign.
 *
 * @param rec: a record of the event log.
 * @param owner: this radio.
 */
bool missedCalls_isToUs(const struct eventRecord *rec,
                        const struct missedOwner *owner);

/**
 * Take a record of the event log. A transmission in the same mode answers the
 * call; a call within MISSED_ANSWER_MS after our transmission belongs to a
 * conversation and is not a new one.
 *
 * @param tracker: the tracker.
 * @param rec: the record.
 * @param owner: this radio.
 * @param now: tick, ms.
 * @param time: UTC seconds since 2000, 0 if not known.
 * @param recording: file name of the automatic recording last made, or "".
 * @param missed: set to an earlier call of somebody else, not answered.
 * @return true when missed holds a call.
 */
bool missedCalls_over(struct missedTracker *tracker,
                      const struct eventRecord *rec,
                      const struct missedOwner *owner, const long long now,
                      const uint32_t time, const char *recording,
                      struct missedCall *missed);

/**
 * Look whether the time to answer is over.
 *
 * @param tracker: the tracker.
 * @param now: tick, ms.
 * @param missed: set to the call.
 * @return true when missed holds a call.
 */
bool missedCalls_due(struct missedTracker *tracker, const long long now,
                     struct missedCall *missed);

/**
 * Read the list.
 *
 * @param list: the list, empty if there is no file.
 * @return 0, or the error of the file system.
 */
int missedCalls_load(struct missedList *list);

/**
 * Write the list.
 *
 * @param list: the list.
 * @return 0, or the error of the file system.
 */
int missedCalls_save(const struct missedList *list);

/**
 * Put a call at the top of the file. Its recording is looked at first: the
 * name is dropped unless it is that of a call to this radio.
 *
 * @param call: the call.
 * @return the calls not seen yet, or a negative errno value.
 */
int missedCalls_add(const struct missedCall *call);

/**
 * @param list: the list.
 * @return the calls not seen yet.
 */
size_t missedCalls_unseen(const struct missedList *list);

#ifdef __cplusplus
}
#endif

#endif // MISSED_CALLS_H
