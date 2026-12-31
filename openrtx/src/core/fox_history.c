/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/fox_history.h"
#include "core/csv_log.h"
#include "core/settings.h"
#include "core/utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MINUTE_MS 60000U
#define LINE_PERIOD_MS 1000U
#define LINE_SIZE 72 ///< Longest line, NUL included.
#define TEXT_SIZE 1024
#define PLACE_SIZE 16
#define MICRO 1000000UL

/// By enum foxHistorySpan.
static const uint8_t minutes[] = { 1, 5, 15, 60 };

BUILD_ASSERT(ARRAY_SIZE(minutes) == FOX_HISTORY_SPANS, everySpanHasATime);

/**
 * Lines that wait to be written.
 */
struct foxLog {
    uint32_t last; ///< Tick of the last line, ms.
    size_t len;    ///< Characters in text.
    char text[TEXT_SIZE];
};

static struct foxLog *lines; ///< NULL while no hunt is logged.

uint8_t foxHistory_minutes(const uint8_t span)
{
    return minutes[(span < FOX_HISTORY_SPANS) ? span : 0];
}

static void start(struct foxHistory *h, const uint8_t span, const uint32_t now)
{
    memset(h->level, FOX_HISTORY_NOTHING, sizeof(h->level));
    h->started = now;
    h->span = span;
    h->now = 0;
    h->count = 1;
    h->running = true;
}

void foxHistory_add(struct foxHistory *h, const rssi_t level,
                    const uint8_t span, const uint32_t now)
{
    const uint32_t length = (foxHistory_minutes(span) * MINUTE_MS)
                          / FOX_HISTORY_COLUMNS;
    int8_t dbm = INT8_MAX;

    if (level <= FOX_HISTORY_NOTHING)
        dbm = FOX_HISTORY_NOTHING + 1;
    else if (level < INT8_MAX)
        dbm = (int8_t)level;

    if (!h->running || (h->span != span)
        || ((now - h->started) >= (length * FOX_HISTORY_COLUMNS)))
        start(h, span, now);

    // Columns without a level, as while transmitting, stay empty
    while ((now - h->started) >= length) {
        h->started += length;
        h->now = (uint8_t)((h->now + 1U) % FOX_HISTORY_COLUMNS);
        h->level[h->now] = FOX_HISTORY_NOTHING;
        if (h->count < FOX_HISTORY_COLUMNS)
            h->count++;
    }

    if (dbm > h->level[h->now])
        h->level[h->now] = dbm;
}

int8_t foxHistory_column(const struct foxHistory *h, const size_t age)
{
    if (age >= h->count)
        return FOX_HISTORY_NOTHING;

    return h->level[(h->now + FOX_HISTORY_COLUMNS - age) % FOX_HISTORY_COLUMNS];
}

/*
 * Millionths of a degree as decimal degrees.
 */
static void printMicro(char *buf, const int32_t value)
{
    const unsigned long size = labs((long)value);

    snprintf(buf, PLACE_SIZE, "%s%lu.%06lu", (value < 0) ? "-" : "",
             size / MICRO, size % MICRO);
}

static void addLine(const struct foxReading *reading)
{
    char time[CSV_LOG_TIME_SIZE];
    char lat[PLACE_SIZE] = "";
    char lon[PLACE_SIZE] = "";

    if ((reading->gps != NULL) && gps_hasPosition(reading->gps)) {
        printMicro(lat, reading->gps->latitude);
        printMicro(lon, reading->gps->longitude);
    }

    csvLog_time(time, reading->time);
    lines->len += (size_t)snprintf(lines->text + lines->len, LINE_SIZE,
                                   "%s,%lu,%ld,%s,%s\n", time,
                                   (unsigned long)reading->frequency,
                                   (long)reading->level, lat, lon);
}

static void writeLines(void)
{
    if (lines->len > 0)
        csvLog_append("foxhunt", "time,hz,dbm,latitude,longitude\n",
                      lines->text);
    lines->len = 0;
}

void foxLog_update(const bool on, const struct foxReading *reading,
                   const uint32_t now)
{
    if (!on) {
        if (lines != NULL)
            writeLines();
        free(lines);
        lines = NULL;
        return;
    }

    if (lines == NULL) {
        lines = calloc(1, sizeof(*lines));
        if (lines == NULL)
            return;
        lines->last = now - LINE_PERIOD_MS;
    }

    if ((now - lines->last) < LINE_PERIOD_MS)
        return;

    lines->last = now;
    addLine(reading);
    if ((lines->len + LINE_SIZE) > TEXT_SIZE)
        writeLines();
}
