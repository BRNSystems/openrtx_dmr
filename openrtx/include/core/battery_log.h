/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BATTERY_LOG_H
#define BATTERY_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * History of the battery and the time it still lasts, docs/specs/comfort.md.
 */

#define BATTERY_HISTORY 96             ///< Samples kept, one day.
#define BATTERY_SAMPLE_MIN 15          ///< Minutes between samples.
#define BATTERY_TREND_MIN 20           ///< Minutes before a time is told.
#define BATTERY_TREND_DROP 3           ///< Percent used before it is.
#define BATTERY_TREND_MAX_MIN (4 * 60) ///< Minutes that count.
#define BATTERY_CHARGED 5              ///< Rise that is a new battery, percent.

/**
 * What is known of the battery.
 */
struct batteryTrend {
    uint8_t history[BATTERY_HISTORY]; ///< Percent, a ring.
    uint8_t next;                     ///< Place of the next sample.
    uint8_t count;                    ///< Samples kept.
    uint8_t untilSample;              ///< Minutes to the next one.
    uint8_t start;                    ///< Percent when the discharge began.
    uint8_t now;                      ///< Percent, the last reading.
    uint8_t lowest;                   ///< Percent, since the start.
    uint16_t minutes;                 ///< Since the start.
};

/**
 * Add the reading of a minute.
 *
 * @param trend: all zero before the first one.
 * @param charge: percent.
 */
void batteryTrend_add(struct batteryTrend *trend, const uint8_t charge);

/**
 * Time to an empty battery with the use of the last hours.
 *
 * @param trend: the readings.
 * @return minutes, or -EAGAIN while too little is known.
 */
int batteryTrend_minutesLeft(const struct batteryTrend *trend);

/**
 * A sample of the history.
 *
 * @param trend: the readings.
 * @param age: 0 for the newest one, less than count.
 * @return percent.
 */
uint8_t batteryTrend_sample(const struct batteryTrend *trend, const size_t age);

/**
 * Follow the battery, at each pass of the device thread.
 *
 * @param mv: battery voltage.
 * @param charge: percent.
 * @param now: tick, ms.
 * @param time: UTC, seconds since 2000, 0 if the clock was never set.
 * @param toFile: write a line per minute to /log/battery.csv.
 * @param quiet: a good moment to write. The next line waits for none.
 */
void batteryLog_update(const uint16_t mv, const uint8_t charge,
                       const uint32_t now, const uint32_t time,
                       const bool toFile, const bool quiet);

/**
 * Write the lines that wait. Called at power off, before the volume is
 * unmounted.
 */
void batteryLog_flush(void);

/**
 * Copy what is known of the battery.
 *
 * @param trend: filled.
 */
void batteryLog_get(struct batteryTrend *trend);

#ifdef __cplusplus
}
#endif

#endif // BATTERY_LOG_H
