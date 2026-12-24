/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LOG_H
#define LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Text log: lines collect in a RAM ring buffer and go to LOG_PATH_CURRENT on
 * the flash file system (core/fs.h) when log_flush() is called, see
 * docs/specs/log.md. A line reads
 *
 *         12.345 I fs: mounted
 *
 * seconds since boot, level letter, module, text.
 */

#define LOG_LINE_MAX 96     ///< Bytes of a line, newline included.
#define LOG_PATH_DIR "/log" ///< Directory of the log.
#define LOG_PATH_CURRENT "/log/current.txt"   ///< The file written to.
#define LOG_PATH_PREVIOUS "/log/previous.txt" ///< The file before it.
#define LOG_RING_DEFAULT 2048 ///< Bytes of the ring unless set otherwise.

/**
 * Levels, most severe first.
 */
enum logLevel {
    LOG_LEVEL_ERROR = 0, ///< E: something failed.
    LOG_LEVEL_WARN,      ///< W: something unexpected, handled.
    LOG_LEVEL_INFO,      ///< I: a normal event.
    LOG_LEVEL_DEBUG,     ///< D: detail for developers.
};

/**
 * Allocate the ring buffer. Call once, before the threads start.
 *
 * @param size: bytes of the ring, LOG_RING_DEFAULT unless the user set
 * another size.
 * @return 0 on success, -ENOMEM.
 */
int log_init(const size_t size);

/**
 * Free the ring buffer; lines not flushed are lost. Call once, after the
 * threads stopped.
 */
void log_terminate(void);

/**
 * Add a line to the log. Never waits for the flash: the log mutex is held
 * only to copy the line into the ring. A line that does not fit in the ring
 * is dropped and counted; longer text than a line holds is cut. Does
 * nothing before log_init(). The line is built on the caller's stack
 * (LOG_LINE_MAX bytes plus vsnprintf()).
 *
 * @param level: enum logLevel.
 * @param module: name of the module writing, e.g. "fs".
 * @param fmt: printf format of the text, without a newline.
 */
void log_write(const enum logLevel level, const char *module, const char *fmt,
               ...) __attribute__((format(printf, 3, 4)));

/**
 * Write the lines in the ring to LOG_PATH_CURRENT, creating LOG_PATH_DIR if
 * needed. If the file would reach CONFIG_LOG_FILE_MAX bytes, it becomes
 * LOG_PATH_PREVIOUS first. A count of dropped lines is written as a line of
 * its own. Waits for the flash: never call it from the rtx thread. Flushes
 * from two threads are serialised.
 *
 * @return 0 on success, -ENODEV with the lines kept if no volume is mounted,
 * -ECANCELED after log_stop(), or the error of the file system, with the
 * lines not written kept.
 */
int log_flush(void);

/**
 * Wait until a line was written or dropped since the last call, or until
 * log_stop(). Wakes on the line itself, without polling. For the one thread
 * that flushes the log.
 *
 * @return true when there are lines to flush, false after log_stop().
 */
bool log_waitLines(void);

/**
 * Flush the log a last time, then make log_flush() refuse and
 * log_waitLines() return false, so that the flushing thread ends. Call once
 * at shutdown, before unmounting the volume.
 *
 * @return the result of the last flush, as log_flush().
 */
int log_stop(void);

/**
 * Keep only lines up to a level, the most severe first: LOG_LEVEL_DEBUG,
 * the default, keeps every line. Lines above it are dropped without being
 * formatted or counted.
 *
 * @param level: the least severe level kept.
 */
void log_setLevel(const enum logLevel level);

/**
 * @return how full the ring is, in percent, 0 before log_init().
 */
uint8_t log_fill(void);

#ifdef __cplusplus
}
#endif

#endif // LOG_H
