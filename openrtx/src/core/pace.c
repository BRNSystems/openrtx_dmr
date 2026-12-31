/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/pace.h"
#include "core/csv.h"
#include "core/text_file.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LINE_SIZE 160U
#define FIELDS 3U

static const char *const names[PACE_WAYS] = {
    [PACE_PRIMARY] = "Primary",
    [PACE_ALTERNATE] = "Alternate",
    [PACE_CONTINGENCY] = "Contingency",
    [PACE_EMERGENCY] = "Emergency",
};

const char *pace_name(const uint8_t way)
{
    return (way < PACE_WAYS) ? names[way] : "";
}

/*
 * A way by its letter or its name, PACE_WAYS for neither.
 */
static uint8_t findWay(const char *text)
{
    uint8_t way = 0;

    while (way < PACE_WAYS) {
        const char letter[] = { names[way][0], '\0' };
        if ((strcasecmp(text, letter) == 0)
            || (strcasecmp(text, names[way]) == 0))
            break;
        way++;
    }

    return way;
}

int pace_parseLine(char *line, struct pacePlan *plan)
{
    char *field[FIELDS];

    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;

    const int count = csv_split(line, field, FIELDS);
    if (count < 2)
        return -EINVAL;

    const uint8_t way = findWay(field[0]);
    if ((way == PACE_WAYS) || (tuneTarget_check(field[1]) < 0))
        return -EINVAL;

    struct paceEntry *entry = &plan->entry[way];
    if (entry->where[0] != '\0')
        return -EEXIST;

    snprintf(entry->where, sizeof(entry->where), "%s", field[1]);
    snprintf(entry->note, sizeof(entry->note), "%s",
             (count > 2) ? field[2] : "");
    return 0;
}

static void takeLine(void *ctx, char *line, uint16_t lineNo)
{
    struct pacePlan *plan = ctx;

    (void)lineNo;
    if ((line == NULL) || (pace_parseLine(line, plan) < 0))
        plan->skipped++;
}

int pace_load(struct pacePlan *plan)
{
    char *line = malloc(LINE_SIZE);

    memset(plan, 0, sizeof(*plan));
    if (line == NULL)
        return -ENOMEM;

    const int ret = textFile_read(PACE_FILE, line, LINE_SIZE, takeLine, plan);
    free(line);
    return ret;
}
