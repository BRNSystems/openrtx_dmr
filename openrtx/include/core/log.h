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
 * @param size: bytes of the ring, log_ringSize() of the setting.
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
 * Wake the thread waiting in log_waitLines() as a line would, without
 * writing one: for another store flushed by the same thread, the event log.
 */
void log_wake(void);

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

/**
 * When the log may be written while the squelch is open, settings_t
 * log_flush_rx. Flash writes hold the SPI bus.
 */
enum logFlushRx {
    LOG_FLUSH_RX_NEVER = 0, ///< Wait for the squelch to close.
    LOG_FLUSH_RX_ALWAYS,    ///< As on a quiet channel.
    LOG_FLUSH_RX_FILL_50,   ///< Once the ring is half full.
    LOG_FLUSH_RX_FILL_75,   ///< Once the ring is three quarters full.
    LOG_FLUSH_RX_FILL_90,   ///< Once the ring is 90 % full.
    LOG_FLUSH_RX_COUNT,     ///< Number of choices.
};

#define LOG_PERIOD_COUNT 4 ///< Choices of settings_t log_period.
#define LOG_RING_COUNT 4   ///< Choices of settings_t log_ring.

/**
 * @param mode: enum logFlushRx.
 * @return the ring fill, in percent, from which log_fill() allows a flush
 * with the squelch open: 0 always, above 100 never.
 */
uint8_t log_rxFlushFill(const uint8_t mode);

/**
 * @param index: settings_t log_period, below LOG_PERIOD_COUNT.
 * @return the time between flushes: 1, 5, 15 or 60 s.
 */
uint32_t log_periodMs(const uint8_t index);

/**
 * @param index: settings_t log_ring, below LOG_RING_COUNT.
 * @return bytes of the ring: 1, 2, 4 or 8 KB.
 */
size_t log_ringSize(const uint8_t index);

#ifdef __cplusplus
}
#endif

#endif // LOG_H
