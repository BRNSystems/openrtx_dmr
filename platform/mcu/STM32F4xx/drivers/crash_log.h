/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CRASH_LOG_H
#define CRASH_LOG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Crash log of the STM32F4: the kernel's error text (fault, stack overflow,
 * out of memory, with the faulting address) is kept in RAM that the startup
 * code does not clear (section .noinit), so that the next boot can report it
 * with the cause of the reset (RCC_CSR). Needs WITH_ERRLOG and
 * WITH_ERRLOG_HOOK for the kernel, and a .noinit section in the linker
 * script.
 */

/**
 * Take the record of the previous run and the reset flags, and start an
 * empty record for this one. Call once, early at boot.
 */
void crashLog_init(void);

/**
 * Report of the previous run: the cause of the reset, then the error text
 * the kernel wrote before it, if any.
 *
 * @param buf: destination, null terminated.
 * @param len: size of buf.
 * @return the length of the report, without the null byte.
 */
size_t crashLog_report(char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif // CRASH_LOG_H
