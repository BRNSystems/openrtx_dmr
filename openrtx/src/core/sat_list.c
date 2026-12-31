/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sat_list.h"
#include "core/fs.h"
#include "core/text_file.h"
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LINE_SIZE 90U ///< Of the files, with NUL: longer than an element line.
#define PATH_SIZE (sizeof(SAT_DIR) + 1U + FS_NAME_MAX + 1U)

/**
 * What a read needs, on the heap.
 */
struct reader {
    struct satList *list;
    struct fsInfo info;
    char path[PATH_SIZE];
    char line[LINE_SIZE];
    char title[LINE_SIZE]; ///< The last line that was no element line.
    char first[LINE_SIZE]; ///< Line 1 of a satellite, "" without.
};

static void add(struct reader *rd, const struct tle *tle)
{
    struct satList *list = rd->list;

    for (size_t i = 0; i < list->count; i++) {
        if ((tle->number == 0) || (list->sat[i].number != tle->number))
            continue;
        if (tle->epoch > list->sat[i].epoch)
            list->sat[i] = *tle;
        return;
    }

    if (list->count < SAT_LIST_MAX)
        list->sat[list->count++] = *tle;
    else
        list->left++;
}

static bool isElementLine(const char *line, const char number)
{
    return (line[0] == number) && (line[1] == ' ')
        && (strlen(line) >= TLE_LINE_CHARS);
}

static void takeLine(void *ctx, char *line, uint16_t lineNo)
{
    struct reader *rd = ctx;
    struct tle tle;

    (void)lineNo;
    if ((line == NULL) || (line[0] == '\0') || (line[0] == '#'))
        return;

    if (isElementLine(line, '1')) {
        snprintf(rd->first, sizeof(rd->first), "%s", line);
        return;
    }

    if (!isElementLine(line, '2')) {
        snprintf(rd->title, sizeof(rd->title), "%s", line);
        rd->first[0] = '\0';
        return;
    }

    if (tle_parse(rd->first, line, &tle) == 0) {
        if (rd->title[0] != '\0')
            tle_setName(&tle, rd->title);
        add(rd, &tle);
    } else {
        rd->list->skipped++;
    }
    rd->first[0] = '\0';
    rd->title[0] = '\0';
}

static bool isSatFile(const struct fsInfo *info)
{
    const char *dot = strrchr(info->name, '.');

    return (info->type == FS_TYPE_FILE) && (dot != NULL)
        && ((strcasecmp(dot, ".txt") == 0) || (strcasecmp(dot, ".tle") == 0));
}

int satList_load(struct satList *list)
{
    struct fsDir *dir;

    memset(list, 0, sizeof(*list));

    struct reader *rd = calloc(1, sizeof(*rd));
    if (rd == NULL)
        return -ENOMEM;
    rd->list = list;

    int ret = fs_dirOpen(&dir, SAT_DIR);
    if (ret == 0) {
        while ((ret = fs_dirRead(dir, &rd->info)) > 0) {
            if (!isSatFile(&rd->info))
                continue;
            snprintf(rd->path, sizeof(rd->path), "%s/%s", SAT_DIR,
                     rd->info.name);
            rd->title[0] = '\0';
            rd->first[0] = '\0';
            ret = textFile_read(rd->path, rd->line, sizeof(rd->line), takeLine,
                                rd);
            if (ret < 0)
                break;
        }
        fs_dirClose(dir);
    }

    free(rd);
    return ret;
}
