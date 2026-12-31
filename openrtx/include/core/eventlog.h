/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef EVENTLOG_H
#define EVENTLOG_H

#include "core/datetime.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Event log: fixed records of the overs, queued in RAM and appended to
 * EVENTLOG_PATH by the log thread, see docs/specs/event-log.md.
 */

#define EVENTLOG_PATH "/log/events.bin"     ///< The file appended to.
#define EVENTLOG_PATH_OLD "/log/events.old" ///< The file before it.
#define EVENTLOG_QUEUE 8           ///< Records waiting for a flush, at most.
#define EVENTLOG_PARTY_LEN 9       ///< Bytes of a source or destination.
#define EVENTLOG_HEARD_MAX 8       ///< Entries of eventlog_lastHeard().
#define EVENTLOG_HEARD_DEPTH 64    ///< Records eventlog_lastHeard() looks at.
#define EVENTLOG_INFO_PRIVATE 0x80 ///< RX DMR info: a private call.
/// Bit of the frequency: tuned to it behind a converter, core/converter.h.
#define EVENTLOG_CONVERTER 0x80000000UL

/**
 * Kinds of record.
 */
enum eventKind {
    EVENT_TX = 1,      ///< A transmission.
    EVENT_RX = 2,      ///< A reception.
    EVENT_MESSAGE = 3, ///< A received message.
    EVENT_CRASH = 4,   ///< The radio restarted after an error.
};

/**
 * One record, 32 bytes, stored as it is (little endian).
 */
struct eventRecord {
    uint32_t time;      ///< UTC, eventlog_packTime(), 0 when unknown.
    uint32_t frequency; ///< Hz, tuned: TX of a TX, RX otherwise; or-ed with
                        ///< EVENTLOG_CONVERTER.
    uint16_t duration;  ///< 0.1 s.
    uint8_t kind;       ///< enum eventKind.
    uint8_t mode;       ///< enum opmode.
    int8_t level;       ///< RX: strongest RSSI, dBm.
    uint8_t info;       ///< TX: 50 mW units; RX: average level; transport.
    char src[EVENTLOG_PARTY_LEN]; ///< Source, NUL padded.
    char dst[EVENTLOG_PARTY_LEN]; ///< Destination, NUL padded.
} __attribute__((packed));

/**
 * Allocate the queue. Call once, before the threads start.
 *
 * @return 0, or -ENOMEM.
 */
int eventlog_init(void);

/**
 * Free the queue; records not flushed are lost.
 */
void eventlog_terminate(void);

/**
 * Switch the recording on or off, settings_t event_log.
 */
void eventlog_setEnabled(const bool enabled);

/**
 * Queue a record and wake the log thread. Never waits for the flash; safe
 * from the rtx thread. A full queue drops the record and counts it. Nothing
 * happens before eventlog_init() or while switched off.
 *
 * @param rec: the record.
 */
void eventlog_append(const struct eventRecord *rec);

/**
 * Append the queued records to EVENTLOG_PATH, first turning it into
 * EVENTLOG_PATH_OLD if it would reach CONFIG_EVENT_LOG_FILE_MAX bytes. The
 * records leave the queue once the file is closed. Waits for the flash:
 * only from the log thread, or at shutdown.
 *
 * @return 0, -ENODEV without a volume (records kept), or the error of the
 * file system.
 */
int eventlog_flush(void);

/**
 * Read records newest first: the queue, then EVENTLOG_PATH from its end,
 * then EVENTLOG_PATH_OLD. Serialised with eventlog_flush().
 *
 * @param index: records to skip, 0 for the newest.
 * @param recs: destination.
 * @param n: records wanted.
 * @return records read, fewer at the end of the log.
 */
size_t eventlog_read(const size_t index, struct eventRecord *recs,
                     const size_t n);

/**
 * @return records in the queue and the files.
 */
size_t eventlog_count(void);

/**
 * @return records appended since boot, wrapping; for the host link event.
 */
uint32_t eventlog_appended(void);

/**
 * @param rec: set to the record appended last.
 * @return false before the first one.
 */
bool eventlog_latest(struct eventRecord *rec);

/**
 * @return records dropped since boot, queue full.
 */
uint32_t eventlog_dropped(void);

/**
 * Remove the files and empty the queue.
 *
 * @return 0, or the error of the file system.
 */
int eventlog_clear(void);

/**
 * The newest receptions with a source, one per source and mode, newest
 * first, out of the newest EVENTLOG_HEARD_DEPTH records.
 *
 * @param out: destination, room for max records.
 * @param max: at most EVENTLOG_HEARD_MAX is useful.
 * @return entries in out.
 */
size_t eventlog_lastHeard(struct eventRecord *out, const size_t max);

/**
 * @param t: UTC time.
 * @return the record's time field: year - 2000 in bits 26-31, month 22-25,
 * day 17-21, hour 12-16, minute 6-11, second 0-5.
 */
uint32_t eventlog_packTime(const datetime_t *t);

/**
 * @param packed: the time field of a record.
 * @return UTC seconds since 2000, 0 when unknown.
 */
uint32_t eventlog_seconds(const uint32_t packed);

#ifdef __cplusplus
}
#endif

#endif // EVENTLOG_H
