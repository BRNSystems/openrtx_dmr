/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/schedule.h"
#include "core/csv.h"
#include "core/text_file.h"
#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LINE_SIZE 160U
#define DAYS 7U
#define DAY_NAME 3U    ///< Letters of the name of a day.
#define DAY_OF_2000 5U ///< 2000-01-01 was a Saturday, Monday is 0.
#define DAY_S 86400U
#define MINUTE_S 60U
#define HOURS 24U
#define MINUTES 60U
#define DECIMAL 10

enum scheduleField {
    FIELD_TIME = 0,
    FIELD_DAYS,
    FIELD_MINUTES,
    FIELD_WHERE,
    FIELD_NOTE,
    FIELDS, ///< Number of fields, not a field.
};

/**
 * What schedule_look() looks for, and the line read.
 */
struct look {
    struct scheduleSlot *slot; ///< The best so far.
    uint32_t now;
    uint32_t after;
    bool found;
    char line[LINE_SIZE];
};

static const char *const dayNames[DAYS] = {
    "mon", "tue", "wed", "thu", "fri", "sat", "sun",
};

/*
 * A number that the text consists of, or starts with if end is not NULL.
 */
static int parseNumber(const char *text, const char **end, const uint32_t max,
                       uint16_t *value)
{
    char *rest;

    if (!isdigit((unsigned char)text[0]))
        return -EINVAL;

    const unsigned long number = strtoul(text, &rest, DECIMAL);
    if ((number > max) || ((end == NULL) && (*rest != '\0')))
        return -EINVAL;

    if (end != NULL)
        *end = rest;
    *value = (uint16_t)number;
    return 0;
}

static int parseTime(const char *text, uint16_t *minute)
{
    const char *rest;
    uint16_t hours;
    uint16_t minutes;

    if ((parseNumber(text, &rest, HOURS - 1U, &hours) < 0) || (*rest != ':')
        || (parseNumber(rest + 1, NULL, MINUTES - 1U, &minutes) < 0))
        return -EINVAL;

    *minute = (uint16_t)((hours * MINUTES) + minutes);
    return 0;
}

/*
 * The day a text begins with, DAYS for none.
 */
static uint8_t findDay(const char *text)
{
    uint8_t day = 0;

    while ((day < DAYS) && (strncasecmp(text, dayNames[day], DAY_NAME) != 0))
        day++;

    return day;
}

/*
 * "daily", or days and ranges of days between spaces: "mon-fri sun".
 */
static int parseDays(const char *text, uint8_t *days)
{
    *days = 0;
    if (strcasecmp(text, "daily") == 0) {
        *days = SCHEDULE_DAILY;
        return 0;
    }

    while (*text != '\0') {
        const uint8_t first = findDay(text);
        uint8_t last = first;

        if (first == DAYS)
            return -EINVAL;
        text += DAY_NAME;
        if (*text == '-') {
            last = findDay(text + 1);
            if (last == DAYS)
                return -EINVAL;
            text += 1U + DAY_NAME;
        }

        // "sat-mon" goes over the end of the week
        *days |= (uint8_t)(1U << last);
        for (uint8_t day = first; day != last; day = (day + 1U) % DAYS)
            *days |= (uint8_t)(1U << day);

        if ((*text != '\0') && (*text != ' '))
            return -EINVAL;
        while (*text == ' ')
            text++;
    }

    return (*days == 0) ? -EINVAL : 0;
}

int schedule_parseLine(char *line, struct scheduleEntry *entry)
{
    char *field[FIELDS];

    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;

    const int count = csv_split(line, field, FIELDS);
    if (count <= FIELD_MINUTES)
        return -EINVAL;

    const char *where = (count > FIELD_WHERE) ? field[FIELD_WHERE] : "";
    const char *note = (count > FIELD_NOTE) ? field[FIELD_NOTE] : "";

    memset(entry, 0, sizeof(*entry));
    if ((parseTime(field[FIELD_TIME], &entry->start) < 0)
        || (parseDays(field[FIELD_DAYS], &entry->days) < 0)
        || (parseNumber(field[FIELD_MINUTES], NULL, SCHEDULE_MINUTES_MAX,
                        &entry->minutes)
            < 0)
        || (entry->minutes == 0))
        return -EINVAL;
    if ((where[0] != '\0') && (tuneTarget_check(where) < 0))
        return -EINVAL;

    snprintf(entry->where, sizeof(entry->where), "%s", where);
    snprintf(entry->note, sizeof(entry->note), "%s", note);
    return 0;
}

void schedule_formatDays(char *buf, const uint8_t days)
{
    buf[0] = '\0';
    if (days == SCHEDULE_DAILY) {
        strcpy(buf, "daily");
        return;
    }

    for (uint8_t day = 0; day < DAYS; day++) {
        if ((days & (1U << day)) == 0)
            continue;
        if (buf[0] != '\0')
            strcat(buf, " ");
        strcat(buf, dayNames[day]);
    }
}

static void listLine(void *ctx, char *line, uint16_t lineNo)
{
    struct scheduleList *list = ctx;
    struct scheduleEntry entry;

    (void)lineNo;
    const int ret = (line == NULL) ? -EINVAL : schedule_parseLine(line, &entry);
    if (ret > 0)
        return;

    if ((ret == 0) && (list->count < SCHEDULE_MAX))
        list->entry[list->count++] = entry;
    else
        list->skipped++;
}

int schedule_load(struct scheduleList *list)
{
    char *line = malloc(LINE_SIZE);

    memset(list, 0, sizeof(*list));
    if (line == NULL)
        return -ENOMEM;

    const int ret = textFile_read(SCHEDULE_FILE, line, LINE_SIZE, listLine,
                                  list);
    free(line);
    return ret;
}

uint32_t schedule_running(const struct scheduleEntry *entry, const uint32_t now)
{
    const uint32_t today = now / DAY_S;

    // The run that began today, else the one of yesterday
    for (uint32_t ago = 0; (ago < 2U) && (ago <= today); ago++) {
        const uint32_t day = today - ago;
        const uint32_t start = (day * DAY_S) + (entry->start * MINUTE_S);
        const uint8_t weekday = (uint8_t)((day + DAY_OF_2000) % DAYS);

        if (((entry->days & (1U << weekday)) != 0) && (now >= start)
            && ((now - start) < (entry->minutes * MINUTE_S)))
            return start;
    }

    return 0;
}

static void lookLine(void *ctx, char *line, uint16_t lineNo)
{
    struct look *look = ctx;
    struct scheduleSlot *slot = look->slot;
    struct scheduleEntry entry;

    (void)lineNo;
    if ((line == NULL) || (schedule_parseLine(line, &entry) != 0))
        return;

    const uint32_t start = schedule_running(&entry, look->now);
    if ((start == 0) || (start <= look->after))
        return;

    if (look->found && (start == slot->start)) {
        slot->others++;
    } else if (!look->found || (start < slot->start)) {
        look->found = true;
        slot->entry = entry;
        slot->start = start;
        slot->others = 0;
    }
}

int schedule_look(const uint32_t now, const uint32_t after,
                  struct scheduleSlot *slot)
{
    struct look *look = malloc(sizeof(*look));

    if (look == NULL)
        return -ENOMEM;

    look->slot = slot;
    look->now = now;
    look->after = after;
    look->found = false;
    const int ret = textFile_read(SCHEDULE_FILE, look->line, sizeof(look->line),
                                  lookLine, look);
    const bool found = look->found;
    free(look);
    if (ret < 0)
        return ret;

    return found ? 1 : 0;
}
