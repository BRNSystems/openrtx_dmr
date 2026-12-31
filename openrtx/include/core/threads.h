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
 * docs/progress/m11-littlefs.md), against 1312 B without. With the screens
 * added since, scripts/stack_depth.py finds 3916 B.
 */
#define UI_THREAD_STKSIZE     4608
#endif
#define RTX_THREAD_STKSIZE    2048
#define CODEC2_THREAD_STKSIZE 16384
#define AUDIO_THREAD_STKSIZE  512

/*
 * Log flush thread (CONFIG_FLASH_FS): its deepest path, log_flush() through
 * a littlefs rename that compacts a directory down to the SPI driver, is
 * 2012 B of Cortex-M4 frames (scripts/stack_depth.py, with the calls by
 * pointer into the driver). A quarter of that is kept as reserve.
 */
#define LOG_THREAD_STKSIZE    2560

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

#ifdef _MIOSIX
#include <stdint.h>

/**
 * Bytes a Miosix thread takes beyond its stack when it runs in memory of its
 * own: the Thread, the stack watermark and the saved context (268 bytes on
 * the Cortex-M4), rounded up.
 */
#define THREAD_MEMORY_EXTRA 288

/**
 * Declare static memory for a thread with a stack of the given size, for
 * pthread_attr_setstack(). For threads that run as long as the firmware: on
 * STM32F4 .bss is the core-coupled RAM, which leaves the heap, in the main
 * RAM, to the buffers that come and go. The stack must not hold buffers a
 * DMA reads or writes, which the core-coupled RAM does not allow.
 */
#define THREAD_MEMORY(name, stack) \
    static uint64_t name[((stack) + THREAD_MEMORY_EXTRA) / sizeof(uint64_t)]
#endif

#endif /* THREADS_H */
