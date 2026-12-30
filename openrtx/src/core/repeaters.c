/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/repeaters.h"
#include "core/channel_text.h"
#include "core/csv.h"
#include "core/gps.h"
#include "core/text_file.h"
#include "core/waypoints.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define COLUMNS_MAX 32U ///< Columns read; those past it are ignored.
#define LINE_MAX_SIZE 256U

/**
 * What a column holds, or the field of core/channel_text.h.
 */
enum column {
    COL_IGNORED = -3,
    COL_LATITUDE = -2,
    COL_LONGITUDE = -1,
};

/**
 * What a read of the file needs, on the heap.
 */
struct reader {
    char line[LINE_MAX_SIZE];
    char *field[COLUMNS_MAX];
    int8_t map[COLUMNS_MAX]; ///< enum column or a channel field.
    int columns;             ///< Columns of the header, 0 before it.
    int32_t latitude;        ///< Of the position looked up.
    int32_t longitude;
    const channel_t *base;
    struct repeater found; ///< The line being read.
    struct repeaters *list;
    struct textReport report;
    int ret; ///< Set if the header is no good.
};

static int parseHeader(struct reader *rd, const int count)
{
    bool latitude = false;
    bool longitude = false;
    bool frequency = false;

    for (int i = 0; i < count; i++) {
        const char *name = rd->field[i];
        const size_t field = chtext_find(name, strlen(name));

        rd->map[i] = COL_IGNORED;
        if (strcasecmp(name, "latitude") == 0) {
            rd->map[i] = COL_LATITUDE;
            latitude = true;
        } else if (strcasecmp(name, "longitude") == 0) {
            rd->map[i] = COL_LONGITUDE;
            longitude = true;
        } else if (field < chtext_count()) {
            rd->map[i] = (int8_t)field;
            frequency = frequency || (strcasecmp(name, "rx_hz") == 0);
        }
    }

    rd->columns = count;
    if (!latitude || !longitude || !frequency)
        rd->ret = -EINVAL;

    return 1;
}

static int parsePosition(struct reader *rd, const int count)
{
    bool latitude = false;
    bool longitude = false;

    for (int i = 0; i < count; i++) {
        const char *text = rd->field[i];
        if (rd->map[i] == COL_LATITUDE)
            latitude = waypoints_parseLatitude(text, &rd->found.latitude) == 0;
        else if (rd->map[i] == COL_LONGITUDE)
            longitude = waypoints_parseLongitude(text, &rd->found.longitude)
                     == 0;
    }

    return (latitude && longitude) ? 0 : -EINVAL;
}

/*
 * The mode first: it decides which of the others apply.
 */
static int parseChannel(struct reader *rd, const int count)
{
    const int mode = (int)chtext_find("mode", strlen("mode"));
    channel_t *ch = &rd->found.channel;

    *ch = *rd->base;
    ch->name[0] = '\0';
    ch->rx_frequency = 0;
    ch->tx_frequency = 0;

    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < count; i++) {
            const int field = rd->map[i];
            const char *text = rd->field[i];
            if ((field < 0) || ((field == mode) != (pass == 0)))
                continue;

            const int ret = chtext_parse(ch, (size_t)field, text, strlen(text));
            if (ret < 0)
                return ret;
        }
    }

    return ((ch->name[0] == '\0') || (ch->rx_frequency == 0)) ? -EINVAL : 0;
}

/*
 * Put the repeater read at its place, the farthest one drops out.
 */
static void insert(struct repeaters *list, const struct repeater *found)
{
    size_t pos = list->count;

    while ((pos > 0) && (list->entry[pos - 1U].metres > found->metres))
        pos--;
    if (pos >= REPEATERS_MAX)
        return;

    if (list->count < REPEATERS_MAX)
        list->count++;
    memmove(&list->entry[pos + 1U], &list->entry[pos],
            (list->count - pos - 1U) * sizeof(list->entry[0]));
    list->entry[pos] = *found;
}

static int parseLine(struct reader *rd, char *line)
{
    while (*line == ' ')
        line++;
    if ((line[0] == '\0') || (line[0] == '#') || (rd->ret < 0))
        return 1;

    int count = csv_split(line, rd->field, COLUMNS_MAX);
    if (count < 0)
        return count;
    if (rd->columns == 0)
        return parseHeader(rd, count);
    if (count > rd->columns)
        count = rd->columns;

    int ret = parsePosition(rd, count);
    if (ret == 0)
        ret = parseChannel(rd, count);
    if (ret < 0)
        return ret;

    rd->found.metres = gps_distance(rd->latitude, rd->longitude,
                                    rd->found.latitude, rd->found.longitude);
    insert(rd->list, &rd->found);
    return 0;
}

static void onLine(void *ctx, char *line, uint16_t lineNo)
{
    struct reader *rd = ctx;
    const int ret = (line != NULL) ? parseLine(rd, line) : -E2BIG;

    textFile_count(&rd->report, ret, REPEATERS_FILE, lineNo);
}

int repeaters_nearest(const int32_t latitude, const int32_t longitude,
                      const channel_t *base, struct repeaters *list)
{
    list->count = 0;
    list->skipped = 0;

    struct reader *rd = calloc(1, sizeof(*rd));
    if (rd == NULL)
        return -ENOMEM;

    rd->latitude = latitude;
    rd->longitude = longitude;
    rd->base = base;
    rd->list = list;

    int ret = textFile_read(REPEATERS_FILE, rd->line, sizeof(rd->line), onLine,
                            rd);
    if (ret == 0)
        ret = (rd->columns == 0) ? -EINVAL : rd->ret;
    list->skipped = rd->report.skipped;
    free(rd);

    return ret;
}
