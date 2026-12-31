/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/battery_log.h"
#include "core/csv_log.h"
#include "core/utils.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>

#define MINUTE_MS 60000U
#define FULL 100U
#define LINES 10     ///< Written at once.
#define LINE_SIZE 34 ///< Bytes of a line, NUL included.

BUILD_ASSERT((BATTERY_TREND_MAX_MIN / BATTERY_SAMPLE_MIN) < BATTERY_HISTORY,
             theTrendFitsTheHistory);

/**
 * A line of the file.
 */
struct batteryLine {
    uint32_t time;  ///< UTC, seconds since 2000.
    uint16_t mv;
    uint8_t charge; ///< Percent.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER; ///< Of current.
static struct batteryTrend current;
static struct batteryLine lines[LINES];
static uint8_t lineCount;
static uint32_t minuteStart; ///< Tick, 0 before the first reading.
static uint8_t highest;      ///< Of this minute: sending makes it drop.

uint8_t batteryTrend_sample(const struct batteryTrend *trend, const size_t age)
{
    return trend
        ->history[(trend->next + BATTERY_HISTORY - 1U - age) % BATTERY_HISTORY];
}

static void addSample(struct batteryTrend *trend, const uint8_t charge)
{
    trend->history[trend->next] = charge;
    trend->next = (uint8_t)((trend->next + 1U) % BATTERY_HISTORY);
    if (trend->count < BATTERY_HISTORY)
        trend->count++;
    trend->untilSample = BATTERY_SAMPLE_MIN;

    // Hours ago the radio may have been used for something else
    if (trend->minutes >= BATTERY_TREND_MAX_MIN) {
        trend->start = batteryTrend_sample(trend, BATTERY_TREND_MAX_MIN
                                                      / BATTERY_SAMPLE_MIN);
        trend->minutes = BATTERY_TREND_MAX_MIN;
    }
}

void batteryTrend_add(struct batteryTrend *trend, const uint8_t charge)
{
    const bool first = (trend->count == 0);

    trend->now = charge;
    trend->minutes++;
    if (first || (charge >= (trend->lowest + BATTERY_CHARGED))) {
        trend->start = charge;
        trend->lowest = charge;
        trend->minutes = 0;
    } else if (charge < trend->lowest) {
        trend->lowest = charge;
    }

    if (!first)
        trend->untilSample--;
    if (trend->untilSample == 0)
        addSample(trend, charge);
}

int batteryTrend_minutesLeft(const struct batteryTrend *trend)
{
    if ((trend->minutes < BATTERY_TREND_MIN)
        || (trend->start < (trend->now + BATTERY_TREND_DROP)))
        return -EAGAIN;

    return ((int)trend->now * trend->minutes) / (trend->start - trend->now);
}

void batteryLog_flush(void)
{
    char text[LINES * LINE_SIZE];
    char time[CSV_LOG_TIME_SIZE];
    size_t len = 0;

    if (lineCount == 0)
        return;

    for (uint8_t i = 0; i < lineCount; i++) {
        csvLog_time(time, lines[i].time);
        len += (size_t)snprintf(text + len, sizeof(text) - len, "%s,%u,%u\n",
                                time, lines[i].mv, lines[i].charge);
    }
    lineCount = 0;
    csvLog_append("battery", "time,mv,percent\n", text);
}

static void addLine(const uint16_t mv, const uint8_t charge,
                    const uint32_t time)
{
    // The channel was not quiet for a minute, or the squelch is always open
    if (lineCount == LINES)
        batteryLog_flush();

    lines[lineCount].time = time;
    lines[lineCount].mv = mv;
    lines[lineCount].charge = charge;
    lineCount++;
}

void batteryLog_update(const uint16_t mv, const uint8_t charge,
                       const uint32_t now, const uint32_t time,
                       const bool toFile, const bool quiet)
{
    if (charge > highest)
        highest = (charge < FULL) ? charge : FULL;

    if ((lineCount == LINES) && quiet)
        batteryLog_flush();
    if ((minuteStart != 0) && ((now - minuteStart) < MINUTE_MS))
        return;
    minuteStart = (now != 0) ? now : 1;

    pthread_mutex_lock(&mutex);
    batteryTrend_add(&current, highest);
    pthread_mutex_unlock(&mutex);
    if (toFile)
        addLine(mv, highest, time);
    highest = 0;
}

void batteryLog_get(struct batteryTrend *trend)
{
    pthread_mutex_lock(&mutex);
    *trend = current;
    pthread_mutex_unlock(&mutex);
}
