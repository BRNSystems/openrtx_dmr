/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef THREADS_H
#define THREADS_H

#include <stddef.h>
#include "hwconfig.h"

/**
 * Threads' stack sizes
 */
#ifndef CONFIG_FLASH_FS
#define UI_THREAD_STKSIZE     2048
#else
/*
 * With the codeplug in files (drivers/CPS/cps_io_fs.h) the UI thread reads
 * and writes channels through littlefs: its deepest path, a channel write
 * that compacts a directory, is 2808 B of Cortex-M4 frames (see
 * docs/progress/m11-littlefs.md), against 1312 B without.
 */
#define UI_THREAD_STKSIZE     3584
#endif
#define RTX_THREAD_STKSIZE    2048
#define CODEC2_THREAD_STKSIZE 16384
#define AUDIO_THREAD_STKSIZE  512

/*
 * Log flush thread (CONFIG_FLASH_FS): its deepest path, log_flush() through
 * a littlefs rename that compacts a directory down to the SPI driver, is
 * 1840 B of Cortex-M4 frames (-fstack-usage and the call graph, see
 * docs/progress/m11-littlefs.md), about 2 KB with the thread entry and an
 * exception frame. 3 KB leaves half of that again as margin.
 */
#define LOG_THREAD_STKSIZE    3072

/*
 * Voice recorder (core/recorder.h): its file writes take the log thread's
 * littlefs path, and the same stack. The audio loop (core/audio_loop.h)
 * filters samples and hands a frame of them to its tap.
 */
#define RECORDER_THREAD_STKSIZE   3072
#define AUDIO_LOOP_THREAD_STKSIZE 1536

/**
 * Thread priority levels, UNIX-like: lower level, higher thread priority
 */
#ifdef _MIOSIX
#define THREAD_PRIO_RT      0
#define THREAD_PRIO_HIGH    1
#define THREAD_PRIO_NORMAL  2
#define THREAD_PRIO_LOW     3
#endif

/**
 * Spawn all the threads for the various functionalities.
 */
void create_threads();

/** Wait for the UI and RTX threads to stop after SHUTDOWN is requested. */
void join_threads();

#endif /* THREADS_H */
