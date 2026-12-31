/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/over_report.h"
#include "core/settings.h"
#include "rtx/overlog.h"
#include <stdio.h>

#define TENTHS_PER_MINUTE 600U

void overReport_length(char *buf, const size_t size, const uint16_t tenths)
{
    const unsigned int minutes = tenths / TENTHS_PER_MINUTE;
    const unsigned int rest = tenths % TENTHS_PER_MINUTE;

    if (minutes == 0)
        snprintf(buf, size, "%u.%u s", rest / 10U, rest % 10U);
    else
        snprintf(buf, size, "%u:%02u", minutes, rest / 10U);
}

void overReport_line(char *buf, const size_t size,
                     const struct eventRecord *rec)
{
    const int average = overlog_average(rec);
    char length[OVER_REPORT_LENGTH_SIZE];

    overReport_length(length, sizeof(length), rec->duration);
    if (average == 0)
        snprintf(buf, size, "%s max %d dBm", length, rec->level);
    else
        snprintf(buf, size, "%s avg %d max %d dBm", length, average,
                 rec->level);
}

const struct eventRecord *overReport_newest(const struct eventRecord *recs,
                                            const size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (recs[i].kind == EVENT_RX)
            return &recs[i];
    }

    return NULL;
}

uint32_t overReport_shownMs(const uint8_t choice)
{
    switch (choice) {
        case OVER_REPORT_5S:
            return 5000;
        case OVER_REPORT_10S:
            return 10000;
        default:
            return 0;
    }
}
