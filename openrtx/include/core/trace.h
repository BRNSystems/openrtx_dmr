/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TRACE_H
#define TRACE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * A short trace of what the firmware did last, kept across a reset where the
 * target has memory that survives one (CONFIG_CRASH_LOG): after a crash or a
 * restart it tells what ran just before. Events are a few words each, in a
 * ring of TRACE_ENTRIES; a heartbeat each second records the time, the
 * battery voltage and the free heap, so the last one tells when the firmware
 * stopped. Without CONFIG_TRACE the calls do nothing.
 */

#define TRACE_ENTRIES 48  ///< Events kept.
#define TRACE_TEXT_MAX 27 ///< Bytes of an event's text, null included.

/**
 * Threads that mark when they last ran, telling which one stopped.
 */
enum traceThread {
    TRACE_MAIN,     ///< Device thread, threads.c.
    TRACE_UI,       ///< UI thread.
    TRACE_RTX,      ///< rtx thread.
    TRACE_RECORDER, ///< Recorder thread, core/recorder.h.
    TRACE_AUDIO,    ///< Audio loop, core/audio_loop.h.
    TRACE_THREADS,  ///< Number of threads.
};

/**
 * Start the trace of this boot, keeping the previous ones. Called once, at
 * startup, before any trace_event().
 */
void trace_init(void);

/**
 * Add an event, printf style, cut to TRACE_TEXT_MAX - 1 characters. Safe
 * from any thread, not from an interrupt.
 *
 * @param fmt: format of the text.
 */
void trace_event(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/**
 * Record that the firmware is alive, once a second.
 *
 * @param vbat: battery voltage, mV.
 * @param heapFree: free heap, bytes.
 */
void trace_beat(const uint16_t vbat, const uint32_t heapFree);

/**
 * Mark that a thread ran, each time through its loop. A store, cheap
 * enough for the rtx thread.
 *
 * @param thread: the thread.
 */
void trace_alive(const enum traceThread thread);

/**
 * @param thread: the thread.
 * @return when it last called trace_alive() in this boot, ms; 0 if never.
 */
uint32_t trace_lastAlive(const enum traceThread thread);

/**
 * Mark the step of its loop a thread is in, so a stall says where the
 * thread stopped. A store, like trace_alive().
 *
 * @param thread: the thread.
 * @param step: a number the thread's code gives a meaning to.
 */
void trace_step(const enum traceThread thread, const uint8_t step);

/**
 * @param thread: the thread.
 * @return the step it last marked in this boot, 0 if none.
 */
uint8_t trace_lastStep(const enum traceThread thread);

/**
 * Text of the trace, one line per event, oldest first: the boot number, the
 * time since that boot and the text. Before the events, when first is 0, the
 * last heartbeat of the previous boot and of this one, and when each thread
 * last ran before this boot. Only whole lines are
 * written.
 *
 * @param buf: destination, null terminated.
 * @param len: size of buf.
 * @param first: index of the first event to write, 0 the oldest kept.
 * @param count: set to the number of events written.
 * @return the length of the text, without the null byte.
 */
size_t trace_report(char *buf, const size_t len, const size_t first,
                    size_t *count);

#ifdef __cplusplus
}
#endif

#endif // TRACE_H
