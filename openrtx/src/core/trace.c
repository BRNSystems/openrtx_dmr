/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/trace.h"
#include "hwconfig.h"
#include "interfaces/delays.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifdef CONFIG_TRACE

/*
 * Kept across a reset where the target has a .noinit section, which only
 * targets with CONFIG_CRASH_LOG do.
 */
#ifdef CONFIG_CRASH_LOG
#define TRACE_KEPT __attribute__((section(".noinit")))
#else
#define TRACE_KEPT
#endif

#define TRACE_MAGIC 0x54524345U ///< "TRCE"
#define LINE_MAX 96             ///< Bytes of a line of the report.

struct traceBeat {
    uint32_t time;     ///< ms since its boot.
    uint32_t heapFree; ///< Free heap, bytes.
    uint16_t vbat;     ///< Battery, mV.
    uint8_t boot;      ///< Boot number.
    uint8_t valid;     ///< 1 once a beat was recorded.
};

struct traceEntry {
    uint32_t time;             ///< ms since its boot.
    uint8_t boot;              ///< Boot number.
    char text[TRACE_TEXT_MAX]; ///< The event.
};

struct traceRing {
    uint32_t magic;
    uint32_t next; ///< Events written since the ring was cleared.
    uint32_t alive[TRACE_THREADS]; ///< When each thread last ran, ms.
    struct traceBeat beat;
    struct traceEntry entries[TRACE_ENTRIES];
    uint8_t boot; ///< Number of this boot, wrapping.
};

static struct traceRing ring TRACE_KEPT;
static uint8_t steps[TRACE_THREADS];
static struct traceBeat previousBeat;         ///< Last beat before this boot.
static uint32_t previousAlive[TRACE_THREADS]; ///< ring.alive before it.
static bool previousValid;                    ///< A boot came before.

static const char *const threadNames[TRACE_THREADS] = {
    [TRACE_MAIN] = "main",    [TRACE_UI] = "ui",       [TRACE_RTX] = "rtx",
    [TRACE_RECORDER] = "rec", [TRACE_AUDIO] = "audio",
};

void trace_init(void)
{
    if (ring.magic == TRACE_MAGIC) {
        previousBeat = ring.beat;
        memcpy(previousAlive, ring.alive, sizeof(previousAlive));
        previousValid = true;
        ring.boot++;
    } else {
        memset(&ring, 0, sizeof(ring));
        ring.magic = TRACE_MAGIC;
    }

    memset(&ring.beat, 0, sizeof(ring.beat));
    memset(ring.alive, 0, sizeof(ring.alive));
    memset(steps, 0, sizeof(steps));
    trace_event("boot %u", ring.boot);
}

void trace_event(const char *fmt, ...)
{
    const uint32_t index = __atomic_fetch_add(&ring.next, 1, __ATOMIC_RELAXED);
    struct traceEntry *entry = &ring.entries[index % TRACE_ENTRIES];
    va_list args;

    entry->time = (uint32_t)getTick();
    entry->boot = ring.boot;
    va_start(args, fmt);
    vsniprintf(entry->text, sizeof(entry->text), fmt, args);
    va_end(args);
}

void trace_beat(const uint16_t vbat, const uint32_t heapFree)
{
    ring.beat.time = (uint32_t)getTick();
    ring.beat.heapFree = heapFree;
    ring.beat.vbat = vbat;
    ring.beat.boot = ring.boot;
    ring.beat.valid = 1;
}

void trace_alive(const enum traceThread thread)
{
    __atomic_store_n(&ring.alive[thread], (uint32_t)getTick(),
                     __ATOMIC_RELAXED);
}

uint32_t trace_lastAlive(const enum traceThread thread)
{
    return __atomic_load_n(&ring.alive[thread], __ATOMIC_RELAXED);
}

void trace_step(const enum traceThread thread, const uint8_t step)
{
    __atomic_store_n(&steps[thread], step, __ATOMIC_RELAXED);
}

uint8_t trace_lastStep(const enum traceThread thread)
{
    return __atomic_load_n(&steps[thread], __ATOMIC_RELAXED);
}

/*
 * When each thread last ran before this boot, in s: 0 if never.
 */
static size_t printAlive(char *line)
{
    size_t n = (size_t)sniprintf(line, LINE_MAX, "threads last ran:");

    for (size_t i = 0; i < TRACE_THREADS; i++) {
        n += (size_t)sniprintf(line + n, LINE_MAX - n, " %s %lu.%01lu",
                              threadNames[i],
                              (unsigned long)(previousAlive[i] / 1000),
                              (unsigned long)((previousAlive[i] % 1000) / 100));
        if (n >= (LINE_MAX - 2))
            break;
    }

    n = (n < (LINE_MAX - 2)) ? n : (LINE_MAX - 2);
    line[n++] = '\n';
    line[n] = '\0';
    return n;
}

static size_t printBeat(char *line, const char *what,
                        const struct traceBeat *beat)
{
    if (!beat->valid)
        return (size_t)sniprintf(line, LINE_MAX, "%s: none\n", what);

    return (size_t)sniprintf(line, LINE_MAX,
                            "%s: b%u %lu.%03lu s %u mV heap %lu\n", what,
                            beat->boot, (unsigned long)(beat->time / 1000),
                            (unsigned long)(beat->time % 1000), beat->vbat,
                            (unsigned long)beat->heapFree);
}

/*
 * Append line to buf if it fits whole. n is what sniprintf() returned, more
 * than the line holds when it was cut: the length is taken from the line.
 */
static bool append(char *buf, const size_t len, size_t *used, const char *line,
                   size_t n)
{
    n = strnlen(line, n);
    if ((*used + n + 1) > len)
        return false;

    memcpy(buf + *used, line, n + 1);
    *used += n;
    return true;
}

size_t trace_report(char *buf, const size_t len, const size_t first,
                    size_t *count)
{
    char line[LINE_MAX];
    size_t used = 0;
    size_t n;

    buf[0] = '\0';
    *count = 0;
    if (first == 0) {
        n = printBeat(line, "last beat before", &previousBeat);
        if (!append(buf, len, &used, line, n))
            return used;
        n = printBeat(line, "last beat now", &ring.beat);
        if (!append(buf, len, &used, line, n))
            return used;
        if (previousValid) {
            n = printAlive(line);
            if (!append(buf, len, &used, line, n))
                return used;
        }
    }

    const uint32_t total = ring.next;
    const uint32_t kept = (total < TRACE_ENTRIES) ? total : TRACE_ENTRIES;
    const uint32_t oldest = total - kept;

    for (size_t i = first; i < kept; i++) {
        const struct traceEntry *entry =
            &ring.entries[(oldest + i) % TRACE_ENTRIES];
        char text[TRACE_TEXT_MAX];

        // An event cut by a reset may lack its null byte
        memcpy(text, entry->text, sizeof(text));
        text[sizeof(text) - 1] = '\0';
        n = (size_t)sniprintf(line, LINE_MAX, "b%u %5lu.%03lu %s\n", entry->boot,
                             (unsigned long)(entry->time / 1000),
                             (unsigned long)(entry->time % 1000), text);
        if (!append(buf, len, &used, line, n))
            break;
        (*count)++;
    }

    return used;
}

#else  // CONFIG_TRACE

void trace_init(void)
{
}

void trace_event(const char *fmt, ...)
{
    (void)fmt;
}

void trace_beat(const uint16_t vbat, const uint32_t heapFree)
{
    (void)vbat;
    (void)heapFree;
}

void trace_alive(const enum traceThread thread)
{
    (void)thread;
}

uint32_t trace_lastAlive(const enum traceThread thread)
{
    (void)thread;
    return 0;
}

void trace_step(const enum traceThread thread, const uint8_t step)
{
    (void)thread;
    (void)step;
}

uint8_t trace_lastStep(const enum traceThread thread)
{
    (void)thread;
    return 0;
}

size_t trace_report(char *buf, const size_t len, const size_t first,
                    size_t *count)
{
    (void)len;
    (void)first;
    buf[0] = '\0';
    *count = 0;
    return 0;
}

#endif // CONFIG_TRACE
