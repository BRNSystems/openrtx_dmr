/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/crash_event.h"
#include "core/log.h"
#include "core/state.h"
#include "core/utils.h"
#include "hwconfig.h"
#include "interfaces/platform.h"
#include <stddef.h>
#include <string.h>

#define REPORT_SIZE 320U ///< The text of a crash, and the reset flags.
#define PC_DIGITS 8U     ///< Of an address.

/*
 * What the texts of the kernel and of the reset flags mean; the first that is
 * found counts.
 */
static const struct {
    const char *text;
    const char *cause; ///< At most EVENTLOG_PARTY_LEN characters.
} causes[] = {
    { "Stack overflow", "STACK" },
    { "Out of memory", "NO MEMORY" },
    { "HardFault", "HARDFAULT" },
    { "MemManage", "MEMFAULT" },
    { "BusFault", "BUSFAULT" },
    { "UsageFault", "USEFAULT" },
    { "Deadlock", "DEADLOCK" },
    { "***", "ERROR" },
    { "watchdog", "WATCHDOG" },
};

/*
 * The address behind a mark, "" if there is none.
 */
static void copyAddress(char *out, const char *report, const char *mark)
{
    const char *pos = strstr(report, mark);

    if (pos == NULL)
        return;

    pos += strlen(mark);
    if (strspn(pos, "0123456789abcdefABCDEF") >= PC_DIGITS)
        memcpy(out, pos, PC_DIGITS);
}

bool crashEvent_fill(const char *report, struct eventRecord *rec)
{
    for (size_t i = 0; i < ARRAY_SIZE(causes); i++) {
        if (strstr(report, causes[i].text) == NULL)
            continue;

        memset(rec, 0, sizeof(*rec));
        rec->kind = EVENT_CRASH;
        memcpy(rec->src, causes[i].cause, strlen(causes[i].cause));
        copyAddress(rec->dst, report, "@ 0x");
        return true;
    }

    return false;
}

void crashEvent_report(void)
{
#ifdef CONFIG_CRASH_LOG
    char report[REPORT_SIZE];
    struct eventRecord rec;

    platform_crashReport(report, sizeof(report));
    if (!crashEvent_fill(report, &rec))
        return;

    rec.time = eventlog_packTime(&state.time);
    eventlog_append(&rec);
    log_write(LOG_LEVEL_ERROR, "crash", "%.9s %.9s", rec.src, rec.dst);
#endif
}
