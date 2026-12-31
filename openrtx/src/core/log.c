/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/log.h"
#include "core/fs.h"
#include "interfaces/delays.h"
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CONFIG_LOG_FILE_MAX
#define CONFIG_LOG_FILE_MAX 32768
#endif

#define FLUSH_CHUNK 128 ///< Bytes copied out of the ring at a time.

static const char levelLetter[] = { 'E', 'W', 'I', 'D' };

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t flushMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t linesCond = PTHREAD_COND_INITIALIZER;
static char *ring;      ///< ringSize bytes, NULL before init.
static size_t ringSize; ///< Bytes of the ring.
static uint8_t maxLevel = LOG_LEVEL_DEBUG; ///< Lines above it are dropped.
static size_t head;                        ///< Where the next line goes.
static size_t count;     ///< Bytes in the ring, ending at head.
static uint32_t dropped; ///< Lines dropped since the last flush.
static uint32_t written; ///< Lines written or dropped, wrapping.
static uint32_t seen;    ///< written at the last log_waitLines().
static bool stopped;     ///< Set by log_stop().

int log_init(const size_t size)
{
    ring = malloc(size);
    if (ring == NULL)
        return -ENOMEM;

    ringSize = size;
    head = 0;
    count = 0;
    dropped = 0;
    written = 0;
    seen = 0;
    stopped = false;

    return 0;
}

void log_terminate(void)
{
    free(ring);
    ring = NULL;
}

/*
 * Write the time, level and module at the start of line[LOG_LINE_MAX].
 */
static size_t prefix(char *line, const enum logLevel level, const char *module)
{
    long long now = getTick();
    int n = sniprintf(line, LOG_LINE_MAX, "%6lld.%03lld %c %s: ", now / 1000,
                      now % 1000, levelLetter[level], module);

    return (n < 0) ? 0 : (size_t)n;
}

/*
 * Cut the line to LOG_LINE_MAX bytes and end it with a newline.
 */
static size_t endLine(char *line, size_t len)
{
    if (len > (LOG_LINE_MAX - 1))
        len = LOG_LINE_MAX - 1;

    line[len] = '\n';
    return len + 1;
}

static void push(const char *line, const size_t len)
{
    pthread_mutex_lock(&mutex);

    if ((ringSize - count) < len) {
        dropped++;
    } else {
        size_t first = ringSize - head;
        if (first > len)
            first = len;

        memcpy(ring + head, line, first);
        memcpy(ring, line + first, len - first);
        head = (head + len) % ringSize;
        count += len;
    }

    written++;
    pthread_cond_signal(&linesCond);
    pthread_mutex_unlock(&mutex);
}

void log_write(const enum logLevel level, const char *module, const char *fmt,
               ...)
{
    char line[LOG_LINE_MAX];
    va_list ap;

    if ((ring == NULL) || (level > maxLevel))
        return;

    size_t len = prefix(line, level, module);
    if (len < (LOG_LINE_MAX - 1)) {
        va_start(ap, fmt);
        int n = vsniprintf(line + len, LOG_LINE_MAX - len, fmt, ap);
        va_end(ap);
        if (n > 0)
            len += (size_t)n;
    }

    push(line, endLine(line, len));
}

/*
 * Copy len bytes, skip bytes after the oldest end of the ring, without
 * releasing them. Only the flush releases bytes, so they stay in place.
 */
static void peek(char *buf, const size_t skip, const size_t len)
{
    pthread_mutex_lock(&mutex);

    size_t tail = (head + ringSize - count + skip) % ringSize;
    size_t first = ringSize - tail;
    if (first > len)
        first = len;

    memcpy(buf, ring + tail, first);
    memcpy(buf + first, ring, len - first);

    pthread_mutex_unlock(&mutex);
}

static int writeDropLine(struct fsFile *file, const uint32_t drops)
{
    char line[LOG_LINE_MAX];

    size_t len = prefix(line, LOG_LEVEL_WARN, "log");
    int n = sniprintf(line + len, LOG_LINE_MAX - len, "%lu lines dropped",
                      (unsigned long)drops);
    if (n > 0)
        len += (size_t)n;

    len = endLine(line, len);
    int ret = fs_write(file, line, len);
    return (ret < 0) ? ret : 0;
}

/*
 * Start a new file when this flush would take the current one to the size
 * limit. Failures leave the current file in place, to be appended to.
 */
static void rotate(const size_t pending)
{
    struct fsInfo info;

    if (fs_stat(LOG_PATH_CURRENT, &info) < 0)
        return;

    if ((info.size == 0) || ((info.size + pending) < CONFIG_LOG_FILE_MAX))
        return;

    // Replaces the previous one in one step
    fs_rename(LOG_PATH_CURRENT, LOG_PATH_PREVIOUS);
}

static int openLog(struct fsFile **file)
{
    const uint8_t flags = FS_O_WRITE | FS_O_CREATE | FS_O_APPEND;

    int ret = fs_open(file, LOG_PATH_CURRENT, flags);
    if (ret == -ENOENT) {
        ret = fs_mkdir(LOG_PATH_DIR);
        if ((ret == 0) || (ret == -EEXIST))
            ret = fs_open(file, LOG_PATH_CURRENT, flags);
    }

    return ret;
}

static int flush(void)
{
    struct fsFile *file;
    char chunk[FLUSH_CHUNK];

    if (!fs_isMounted())
        return -ENODEV;

    // Lines added during the flush wait for the next one
    pthread_mutex_lock(&mutex);
    size_t pending = count;
    uint32_t drops = dropped;
    pthread_mutex_unlock(&mutex);

    if ((pending == 0) && (drops == 0))
        return 0;

    rotate(pending + ((drops > 0) ? LOG_LINE_MAX : 0));

    int ret = openLog(&file);
    if (ret < 0)
        return ret;

    if (drops > 0)
        ret = writeDropLine(file, drops);

    for (size_t done = 0; (ret == 0) && (done < pending);) {
        size_t len = pending - done;
        if (len > FLUSH_CHUNK)
            len = FLUSH_CHUNK;

        peek(chunk, done, len);
        int written = fs_write(file, chunk, len);
        if (written < 0)
            ret = written;
        else
            done += len;
    }

    // The file holds the lines once closed: only then leave the ring
    int closed = fs_close(file);
    if (ret == 0)
        ret = closed;

    if (ret == 0) {
        pthread_mutex_lock(&mutex);
        count -= pending;
        dropped -= drops;
        pthread_mutex_unlock(&mutex);
    }

    return ret;
}

int log_flush(void)
{
    pthread_mutex_lock(&flushMutex);
    int ret = stopped ? -ECANCELED : flush();
    pthread_mutex_unlock(&flushMutex);

    return ret;
}

bool log_waitLines(void)
{
    pthread_mutex_lock(&mutex);

    while ((written == seen) && (!stopped))
        pthread_cond_wait(&linesCond, &mutex);

    seen = written;
    bool running = !stopped;

    pthread_mutex_unlock(&mutex);
    return running;
}

void log_wake(void)
{
    pthread_mutex_lock(&mutex);
    written++;
    pthread_cond_signal(&linesCond);
    pthread_mutex_unlock(&mutex);
}

int log_stop(void)
{
    pthread_mutex_lock(&flushMutex);
    int ret = flush();

    pthread_mutex_lock(&mutex);
    stopped = true;
    pthread_cond_signal(&linesCond);
    pthread_mutex_unlock(&mutex);

    pthread_mutex_unlock(&flushMutex);
    return ret;
}

void log_setLevel(const enum logLevel level)
{
    maxLevel = level;
}

uint8_t log_fill(void)
{
    pthread_mutex_lock(&mutex);
    uint8_t percent = (ring == NULL) ? 0 : (uint8_t)((count * 100) / ringSize);
    pthread_mutex_unlock(&mutex);

    return percent;
}

uint8_t log_rxFlushFill(const uint8_t mode)
{
    static const uint8_t fill[LOG_FLUSH_RX_COUNT] = {
        [LOG_FLUSH_RX_NEVER] = 101,  [LOG_FLUSH_RX_ALWAYS] = 0,
        [LOG_FLUSH_RX_FILL_50] = 50, [LOG_FLUSH_RX_FILL_75] = 75,
        [LOG_FLUSH_RX_FILL_90] = 90,
    };

    return (mode < LOG_FLUSH_RX_COUNT) ? fill[mode] : 101;
}

uint32_t log_periodMs(const uint8_t index)
{
    static const uint16_t periodS[LOG_PERIOD_COUNT] = { 1, 5, 15, 60 };

    return periodS[index % LOG_PERIOD_COUNT] * 1000U;
}

size_t log_ringSize(const uint8_t index)
{
    return (size_t)1024 << (index % LOG_RING_COUNT);
}
