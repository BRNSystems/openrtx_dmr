/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCHEDULE_H
#define SCHEDULE_H

#include "core/tune_target.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Times to listen, docs/specs/emcom.md. A line of the file is
 * `time,days,minutes,where,note`, quoted as core/csv.h; '#' begins a comment:
 *
 *     19:00,daily,30,Local repeater,Evening net
 *     08:15,mon-fri sun,10,145.500,
 *
 * The times are those the radio shows: local time, UTC with the time zone 0.
 * A slot may run past midnight; its day is that of its start.
 */

#define SCHEDULE_FILE "/config/schedule.txt" ///< The slots.
#define SCHEDULE_MAX 16U                     ///< Slots, further are refused.
#define SCHEDULE_NOTE_SIZE 32U               ///< Bytes of a note.
#define SCHEDULE_MINUTES_MAX 1440U           ///< Longest slot.
#define SCHEDULE_DAILY 0x7FU                 ///< Every day, as days.
#define SCHEDULE_DAYS_SIZE 28U ///< Bytes of schedule_formatDays().

/**
 * A slot that comes again and again.
 */
struct scheduleEntry {
    uint16_t start;               ///< Minute of the day.
    uint16_t minutes;             ///< Length, 1 to SCHEDULE_MINUTES_MAX.
    uint8_t days;                 ///< Bit per day, Monday the lowest.
    char where[TUNE_TARGET_SIZE]; ///< core/tune_target.h, empty: only a note.
    char note[SCHEDULE_NOTE_SIZE];
};

/**
 * The slots of the file.
 */
struct scheduleList {
    struct scheduleEntry entry[SCHEDULE_MAX]; ///< The first count are valid.
    size_t count;
    uint16_t skipped;                         ///< Lines of the file refused.
};

/**
 * A slot that runs now.
 */
struct scheduleSlot {
    struct scheduleEntry entry;
    uint32_t start; ///< Local time, seconds since 2000.
    uint8_t others; ///< Further slots that started at the same time.
};

/**
 * Take a line of the file.
 *
 * @param line: the line, changed.
 * @param entry: filled with the slot.
 * @return 0, 1 for a comment or an empty line, or -EINVAL.
 */
int schedule_parseLine(char *line, struct scheduleEntry *entry);

/**
 * Write days as the file has them: "daily", or "mon wed".
 *
 * @param buf: room for SCHEDULE_DAYS_SIZE bytes.
 * @param days: bit per day, Monday the lowest.
 */
void schedule_formatDays(char *buf, const uint8_t days);

/**
 * Read the file.
 *
 * @param list: filled with the slots.
 * @return 0, -ENOENT without the file, -ENOMEM or the file system's error.
 */
int schedule_load(struct scheduleList *list);

/**
 * When the run of a slot that is under way began.
 *
 * @param entry: the slot.
 * @param now: local time, seconds since 2000.
 * @return local time, 0 if it does not run now.
 */
uint32_t schedule_running(const struct scheduleEntry *entry,
                          const uint32_t now);

/**
 * Look in the file for a slot that runs now and began after a time: the
 * earliest of them, the first in the file if several began together.
 *
 * @param now: local time, seconds since 2000.
 * @param after: local time; 0 for any that runs now.
 * @param slot: filled with the slot.
 * @return 1 for a slot, 0 for none, -ENOENT without the file, -ENOMEM or the
 * file system's error.
 */
int schedule_look(const uint32_t now, const uint32_t after,
                  struct scheduleSlot *slot);

#ifdef __cplusplus
}
#endif

#endif // SCHEDULE_H
