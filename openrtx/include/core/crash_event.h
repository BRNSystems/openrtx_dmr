/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CRASH_EVENT_H
#define CRASH_EVENT_H

#include <stdbool.h>
#include "core/eventlog.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Turn the report of the last restart into a record of the event log
 * (docs/specs/event-log.md): the cause as its source, the address of the
 * instruction as its destination.
 *
 * @param report: text of platform_crashReport().
 * @param rec: filled, all but the time.
 * @return false if nothing went wrong: rec is unchanged.
 */
bool crashEvent_fill(const char *report, struct eventRecord *rec);

/**
 * Write a crash before this start to the log and the event log. Once at boot,
 * after eventlog_init().
 */
void crashEvent_report(void);

#ifdef __cplusplus
}
#endif

#endif // CRASH_EVENT_H
