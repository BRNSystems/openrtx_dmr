/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/roll_call.h"
#include "core/csv.h"
#include "core/datetime.h"
#include "core/fs.h"
#include "core/text_file.h"
#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TMP_FILE ROLL_DIR "/current.tmp"
#define LINE_SIZE 80U
#define TIME_SIZE 20U  ///< "2026-12-31 19:02:11" and its NUL.
#define NAMES_MAX 100U ///< Names tried for a net that ends.
#define CENTURY 2000U

enum rollField {
    FIELD_NUMBER = 0,
    FIELD_STATION,
    FIELD_STATE,
    FIELD_TIME,
    FIELDS, ///< Number of fields, not a field.
};

static const char header[] = "number,station,state,time_utc\n";

static const char *const stateNames[ROLL_STATES] = {
    [ROLL_IN] = "in",
    [ROLL_TRAFFIC] = "traffic",
    [ROLL_PRIORITY] = "priority",
    [ROLL_LEFT] = "left",
};

const char *roll_stateName(const uint8_t state)
{
    return (state < ROLL_STATES) ? stateNames[state] : "";
}

/*
 * Copy a station's name in upper case, or return false for one that is none.
 */
static bool copyStation(char *station, const char *text)
{
    const size_t length = strlen(text);

    if ((length == 0) || (length >= ROLL_STATION_SIZE))
        return false;

    for (size_t i = 0; i <= length; i++) {
        const unsigned char c = (unsigned char)text[i];
        if ((c != '\0') && !isalnum(c) && (c != '/') && (c != '-'))
            return false;
        station[i] = (char)toupper(c);
    }

    return true;
}

int roll_checkIn(struct rollCall *roll, const char *station,
                 const uint32_t time, size_t *index)
{
    char name[ROLL_STATION_SIZE];

    if (!copyStation(name, station))
        return -EINVAL;

    for (size_t i = 0; i < roll->count; i++) {
        struct rollEntry *entry = &roll->entry[i];
        if (strcmp(entry->station, name) != 0)
            continue;
        if (entry->state == ROLL_LEFT)
            entry->state = ROLL_IN;
        *index = i;
        return 1;
    }

    if (roll->count >= ROLL_MAX)
        return -ENOSPC;

    struct rollEntry *entry = &roll->entry[roll->count];
    entry->time = time;
    entry->state = ROLL_IN;
    memcpy(entry->station, name, sizeof(entry->station));
    *index = roll->count;
    roll->count++;
    return 0;
}

void roll_remove(struct rollCall *roll, const size_t index)
{
    roll->count--;
    memmove(&roll->entry[index], &roll->entry[index + 1U],
            (roll->count - index) * sizeof(roll->entry[0]));
}

size_t roll_count(const struct rollCall *roll, const uint8_t state)
{
    size_t count = 0;

    for (size_t i = 0; i < roll->count; i++) {
        if (roll->entry[i].state == state)
            count++;
    }

    return count;
}

/*
 * "2026-12-31 19:02:11" to seconds since 2000, 0 for anything else.
 */
static uint32_t parseTime(const char *text)
{
    static const char form[] = "0000-00-00 00:00:00";
    uint32_t part[6] = { 0 };
    size_t current = 0;

    if (strlen(text) != (sizeof(form) - 1U))
        return 0;

    for (size_t i = 0; text[i] != '\0'; i++) {
        if (form[i] != '0') {
            if (text[i] != form[i])
                return 0;
            current++;
        } else if (isdigit((unsigned char)text[i])) {
            part[current] = (part[current] * 10U) + (uint32_t)(text[i] - '0');
        } else {
            return 0;
        }
    }

    if ((part[0] < CENTURY) || (part[0] > (CENTURY + 99U)) || (part[1] > 12U)
        || (part[2] > 31U) || (part[3] > 23U) || (part[4] > 59U)
        || (part[5] > 59U))
        return 0;

    const datetime_t time = {
        .hour = (int8_t)part[3],
        .minute = (int8_t)part[4],
        .second = (int8_t)part[5],
        .date = (int8_t)part[2],
        .month = (int8_t)part[1],
        .year = (uint8_t)(part[0] - CENTURY),
    };
    return datetime_toSeconds(&time);
}

/*
 * A station twice in the file is taken once, with its last state.
 */
static bool parseLine(char *line, struct rollCall *roll)
{
    char *field[FIELDS];
    size_t index;
    uint8_t state = 0;

    if (csv_split(line, field, FIELDS) != FIELDS)
        return false;

    while ((state < ROLL_STATES)
           && (strcmp(field[FIELD_STATE], stateNames[state]) != 0))
        state++;
    if ((state == ROLL_STATES)
        || (roll_checkIn(roll, field[FIELD_STATION],
                         parseTime(field[FIELD_TIME]), &index)
            < 0))
        return false;

    roll->entry[index].state = state;
    return true;
}

static void takeLine(void *ctx, char *line, uint16_t lineNo)
{
    struct rollCall *roll = ctx;

    // The first line names the columns
    if ((lineNo == 1U) || ((line != NULL) && (line[0] == '\0')))
        return;
    if ((line == NULL) || !parseLine(line, roll))
        roll->skipped++;
}

int roll_load(struct rollCall *roll)
{
    char *line = malloc(LINE_SIZE);

    memset(roll, 0, sizeof(*roll));
    if (line == NULL)
        return -ENOMEM;

    const int ret = textFile_read(ROLL_FILE, line, LINE_SIZE, takeLine, roll);
    free(line);
    return (ret == -ENOENT) ? 0 : ret;
}

static int putEntry(struct fsFile *file, const size_t number,
                    const struct rollEntry *entry)
{
    char time[TIME_SIZE] = "";
    char line[LINE_SIZE];

    if (entry->time != 0) {
        const datetime_t t = datetime_fromSeconds(entry->time);
        snprintf(time, sizeof(time), "20%02u-%02u-%02u %02u:%02u:%02u",
                 t.year % 100U, (uint8_t)t.month % 100U, (uint8_t)t.date % 100U,
                 (uint8_t)t.hour % 100U, (uint8_t)t.minute % 100U,
                 (uint8_t)t.second % 100U);
    }
    snprintf(line, sizeof(line), "%u,%s,%s,%s\n", (unsigned int)number,
             entry->station, roll_stateName(entry->state), time);
    return textFile_put(file, line);
}

int roll_save(const struct rollCall *roll)
{
    struct fsFile *file;

    int ret = textFile_create(&file, ROLL_DIR, TMP_FILE);
    if (ret < 0)
        return ret;

    ret = textFile_put(file, header);
    for (size_t i = 0; (i < roll->count) && (ret == 0); i++)
        ret = putEntry(file, i + 1U, &roll->entry[i]);

    return textFile_commit(file, TMP_FILE, ROLL_FILE, ret);
}

int roll_close(struct rollCall *roll, char *path)
{
    const uint32_t time = (roll->count > 0) ? roll->entry[0].time : 0;
    const datetime_t t = datetime_fromSeconds(time);
    char name[16] = "net";
    struct fsInfo info;
    int ret = 0;

    if (time != 0)
        snprintf(name, sizeof(name), "20%02u%02u%02u-%02u%02u", t.year % 100U,
                 (uint8_t)t.month % 100U, (uint8_t)t.date % 100U,
                 (uint8_t)t.hour % 100U, (uint8_t)t.minute % 100U);

    snprintf(path, ROLL_PATH_SIZE, ROLL_DIR "/%s.csv", name);
    for (unsigned int i = 2; (ret = fs_stat(path, &info)) == 0; i++) {
        if (i > NAMES_MAX)
            return -EEXIST;
        snprintf(path, ROLL_PATH_SIZE, ROLL_DIR "/%s-%u.csv", name, i);
    }
    if (ret != -ENOENT)
        return ret;

    ret = fs_rename(ROLL_FILE, path);
    if (ret == 0)
        memset(roll, 0, sizeof(*roll));
    return ret;
}
