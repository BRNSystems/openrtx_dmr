/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#define CONFIG_WATCHDOG
#include "openrtx/src/core/threads.c"

bool test_threadStalled(const long long now)
{
    return threadStalled(now);
}
