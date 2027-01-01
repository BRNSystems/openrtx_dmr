/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/eventlog.h"
#include "core/fs.h"
#include "core/log.h"
#include "core/utils.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#ifndef CONFIG_EVENT_LOG_FILE_MAX
#define CONFIG_EVENT_LOG_FILE_MAX 16384
#endif

#define RECORD_SIZE sizeof(struct eventRecord)
#define READ_BATCH 4 ///< Records eventlog_lastHeard() reads at a time.

BUILD_ASSERT(sizeof(struct eventRecord) == 32, eventRecordIs32Bytes);

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t flushMutex = PTHREAD_MUTEX_INITIALIZER;
static struct eventRecord *queue; ///< EVENTLOG_QUEUE records, NULL before init.
static struct eventRecord last;   ///< The record appended last.
static uint32_t appended;         ///< Records appended since boot.
static uint32_t dropped;          ///< Records dropped since boot.
static uint8_t head;              ///< Where the next record goes.
static uint8_t count;             ///< Records queued, ending at head.
static bool enabled = true;

int eventlog_init(void)
{
    queue = malloc(EVENTLOG_QUEUE * RECORD_SIZE);
    if (queue == NULL)
        return -ENOMEM;

    head = 0;
    count = 0;
    appended = 0;
    dropped = 0;

    return 0;
}

void eventlog_terminate(void)
{
    free(queue);
    queue = NULL;
}

void eventlog_setEnabled(const bool enable)
{
    enabled = enable;
}

void eventlog_append(const struct eventRecord *rec)
{
    if ((queue == NULL) || (!enabled))
        return;

    pthread_mutex_lock(&mutex);

    if (count < EVENTLOG_QUEUE) {
        queue[head] = *rec;
        head = (head + 1) % EVENTLOG_QUEUE;
        count++;
    } else {
        dropped++;
    }

    last = *rec;
    appended++;

    pthread_mutex_unlock(&mutex);
    log_wake();
}

/*
 * The i-th queued record, oldest first, copied under the mutex.
 */
static void peekOldest(struct eventRecord *rec, const size_t i)
{
    pthread_mutex_lock(&mutex);
    *rec = queue[(head + EVENTLOG_QUEUE - count + i) % EVENTLOG_QUEUE];
    pthread_mutex_unlock(&mutex);
}

/*
 * Start a new file when this flush would take the current one to the size
 * limit. Failures leave the current file in place, to be appended to.
 */
static void rotate(const size_t pending)
{
    struct fsInfo info;

    if (fs_stat(EVENTLOG_PATH, &info) < 0)
        return;

    if ((info.size == 0) || ((info.size + pending) < CONFIG_EVENT_LOG_FILE_MAX))
        return;

    // Replaces the old one in one step
    fs_rename(EVENTLOG_PATH, EVENTLOG_PATH_OLD);
}

static int openFile(struct fsFile **file)
{
    const uint8_t flags = FS_O_WRITE | FS_O_CREATE | FS_O_APPEND;

    int ret = fs_open(file, EVENTLOG_PATH, flags);
    if (ret == -ENOENT) {
        ret = fs_mkdir(LOG_PATH_DIR);
        if ((ret == 0) || (ret == -EEXIST))
            ret = fs_open(file, EVENTLOG_PATH, flags);
    }

    return ret;
}

static int flush(void)
{
    struct fsFile *file;
    struct eventRecord rec;

    if (!fs_isMounted())
        return -ENODEV;

    // Records added during the flush wait for the next one
    pthread_mutex_lock(&mutex);
    size_t pending = count;
    pthread_mutex_unlock(&mutex);

    if (pending == 0)
        return 0;

    rotate(pending * RECORD_SIZE);

    int ret = openFile(&file);
    if (ret < 0)
        return ret;

    for (size_t i = 0; (ret == 0) && (i < pending); i++) {
        peekOldest(&rec, i);
        int written = fs_write(file, &rec, RECORD_SIZE);
        if (written < 0)
            ret = written;
    }

    // The file holds the records once closed: only then leave the queue
    int closed = fs_close(file);
    if (ret == 0)
        ret = closed;

    if (ret == 0) {
        pthread_mutex_lock(&mutex);
        count -= pending;
        pthread_mutex_unlock(&mutex);
    }

    return ret;
}

int eventlog_flush(void)
{
    if (queue == NULL)
        return 0;

    pthread_mutex_lock(&flushMutex);
    int ret = flush();
    pthread_mutex_unlock(&flushMutex);

    return ret;
}

/*
 * Read up to n records of a file, newest first, after skipping *skip of
 * them; *skip drops by the records the file holds, down to 0. A last
 * record cut short is not counted.
 */
static size_t readFile(const char *path, size_t *skip, struct eventRecord *recs,
                       const size_t n)
{
    struct fsFile *file;
    size_t got = 0;

    if (fs_open(&file, path, FS_O_READ) < 0)
        return 0;

    int size = fs_size(file);
    size_t total = (size > 0) ? ((size_t)size / RECORD_SIZE) : 0;

    if (*skip >= total) {
        *skip -= total;
    } else {
        size_t pos = total - *skip;
        *skip = 0;

        while ((got < n) && (pos > 0)) {
            pos--;
            if (fs_seek(file, pos * RECORD_SIZE) < 0)
                break;
            if (fs_read(file, &recs[got], RECORD_SIZE) != (int)RECORD_SIZE)
                break;
            got++;
        }
    }

    fs_close(file);
    return got;
}

size_t eventlog_read(const size_t index, struct eventRecord *recs,
                     const size_t n)
{
    size_t got = 0;
    size_t skip = index;

    if (queue == NULL)
        return 0;

    pthread_mutex_lock(&flushMutex);

    pthread_mutex_lock(&mutex);
    for (; (skip < count) && (got < n); skip++) {
        size_t i = (head + EVENTLOG_QUEUE - 1 - skip) % EVENTLOG_QUEUE;
        recs[got++] = queue[i];
    }
    skip = (skip > count) ? (skip - count) : 0;
    pthread_mutex_unlock(&mutex);

    if (got < n)
        got += readFile(EVENTLOG_PATH, &skip, recs + got, n - got);
    if (got < n)
        got += readFile(EVENTLOG_PATH_OLD, &skip, recs + got, n - got);

    pthread_mutex_unlock(&flushMutex);
    return got;
}

static size_t fileRecords(const char *path)
{
    struct fsInfo info;

    if (fs_stat(path, &info) < 0)
        return 0;

    return info.size / RECORD_SIZE;
}

size_t eventlog_count(void)
{
    if (queue == NULL)
        return 0;

    pthread_mutex_lock(&flushMutex);
    size_t total = count + fileRecords(EVENTLOG_PATH)
                 + fileRecords(EVENTLOG_PATH_OLD);
    pthread_mutex_unlock(&flushMutex);

    return total;
}

uint32_t eventlog_appended(void)
{
    return appended;
}

bool eventlog_latest(struct eventRecord *rec)
{
    pthread_mutex_lock(&mutex);
    *rec = last;
    bool any = appended > 0;
    pthread_mutex_unlock(&mutex);

    return any;
}

uint32_t eventlog_dropped(void)
{
    return dropped;
}

int eventlog_clear(void)
{
    int ret = 0;

    pthread_mutex_lock(&flushMutex);

    pthread_mutex_lock(&mutex);
    count = 0;
    pthread_mutex_unlock(&mutex);

    if (fs_isMounted()) {
        static const char *const paths[] = { EVENTLOG_PATH, EVENTLOG_PATH_OLD };

        for (size_t i = 0; i < ARRAY_SIZE(paths); i++) {
            int r = fs_remove(paths[i]);
            if ((r < 0) && (r != -ENOENT))
                ret = r;
        }
    }

    pthread_mutex_unlock(&flushMutex);
    return ret;
}

static bool heardAlready(const struct eventRecord *list, const size_t n,
                         const struct eventRecord *rec)
{
    for (size_t i = 0; i < n; i++) {
        if ((list[i].mode == rec->mode)
            && (memcmp(list[i].src, rec->src, EVENTLOG_PARTY_LEN) == 0))
            return true;
    }

    return false;
}

size_t eventlog_lastHeard(struct eventRecord *out, const size_t max)
{
    struct eventRecord batch[READ_BATCH];
    size_t found = 0;

    for (size_t index = 0; index < EVENTLOG_HEARD_DEPTH; index += READ_BATCH) {
        size_t got = eventlog_read(index, batch, READ_BATCH);

        for (size_t i = 0; (i < got) && (found < max); i++) {
            const struct eventRecord *rec = &batch[i];

            if ((rec->kind != EVENT_RX) || (rec->src[0] == '\0'))
                continue;
            if (!heardAlready(out, found, rec))
                out[found++] = *rec;
        }

        if ((got < READ_BATCH) || (found >= max))
            break;
    }

    return found;
}

uint32_t eventlog_seconds(const uint32_t packed)
{
    const datetime_t t = {
        .year = (int8_t)(packed >> 26),
        .month = (int8_t)((packed >> 22) & 0x0FU),
        .date = (int8_t)((packed >> 17) & 0x1FU),
        .hour = (int8_t)((packed >> 12) & 0x1FU),
        .minute = (int8_t)((packed >> 6) & 0x3FU),
        .second = (int8_t)(packed & 0x3FU),
    };

    return (packed == 0) ? 0 : datetime_toSeconds(&t);
}

uint32_t eventlog_packTime(const datetime_t *t)
{
    return (((uint32_t)t->year & 0x3FU) << 26)
         | (((uint32_t)t->month & 0x0FU) << 22)
         | (((uint32_t)t->date & 0x1FU) << 17)
         | (((uint32_t)t->hour & 0x1FU) << 12)
         | (((uint32_t)t->minute & 0x3FU) << 6) | ((uint32_t)t->second & 0x3FU);
}
