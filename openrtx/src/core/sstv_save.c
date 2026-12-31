/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sstv_save.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/memory_profiling.h"
#include "core/sstv_file.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include "rtx/sstv_rx.h"

/*
 * A row comes at most every 0.28 s (Robot 36): 8 rows ride out 2.2 s of a
 * stalled flash (docs/specs/sstv-save.md).
 */
#define RING_ROWS 8U
#define STACK_SIZE 3072U ///< The littlefs write path, as the USB disk thread.
#define TX_WAIT_MS 100U  ///< Poll period while the radio transmits.

/**
 * A row waiting to be written.
 */
struct ringRow {
    uint16_t pixels[SSTV_RX_WIDTH]; ///< RGB565 pixels.
    uint16_t row;                   ///< Row index.
    uint8_t picture;                ///< Picture the row belongs to.
};

/**
 * Rows waiting to be written, and one more row for the saver thread to
 * write from outside the lock. Allocated with the thread.
 */
struct ring {
    struct ringRow rows[RING_ROWS];
    struct ringRow work;
};

/**
 * What the saver thread does next.
 */
enum saverAction {
    ACTION_OPEN,
    ACTION_ROW,
    ACTION_CLOSE,
    ACTION_EXIT,
};

/**
 * The picture file the saver thread writes, saver thread only.
 */
struct saverFile {
    struct fsFile *file;               ///< Open file, NULL when none.
    const char *mode;                  ///< Mode name of the picture.
    char name[SSTV_FILE_NAME_MAX + 1]; ///< File name.
    uint16_t nextRow;                  ///< Next row of the file.
    uint16_t rows;                     ///< Rows received, not padding.
    uint16_t minRows;                  ///< Rows needed to keep the picture.
    uint8_t picture;                   ///< Picture of the file.
};

static const uint8_t keepCounts[SSTV_SAVE_KEEPS] = { 5, 10, 20, 50, 100 };

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static struct ring *ring; ///< NULL while the saver thread is not running.
static uint8_t first;     ///< Oldest row of the ring.
static uint8_t count;     ///< Rows in the ring.
static uint8_t picture;   ///< Number of the last picture started.
static uint8_t ended;     ///< Number of the last picture ended.
static uint8_t handled;   ///< Last picture the saver thread looked at.
static uint8_t saveMode;  ///< enum sstvSaveMode of the last picture.
static const char *mode;  ///< Mode name of the last picture.
static struct sstvSaveStats stats;
static char lastName[SSTV_FILE_NAME_MAX + 1]; ///< Last picture kept.
static const char *lastMode;                  ///< Its mode name.

// Counters the saver thread updates
static void countFailed(void)
{
    pthread_mutex_lock(&mutex);
    stats.failed++;
    pthread_mutex_unlock(&mutex);
}

static void countClosed(const struct saverFile *f, const bool kept)
{
    pthread_mutex_lock(&mutex);
    if (kept) {
        stats.saved++;
        memcpy(lastName, f->name, sizeof(lastName));
        lastMode = f->mode;
    } else {
        stats.discarded++;
    }
    pthread_mutex_unlock(&mutex);
}

uint16_t sstvSave_last(char *name, const char **mode)
{
    pthread_mutex_lock(&mutex);
    const uint16_t saved = stats.saved;
    memcpy(name, lastName, sizeof(lastName));
    *mode = lastMode;
    pthread_mutex_unlock(&mutex);

    return saved;
}

uint32_t sstvSave_keepCount(const uint8_t index)
{
    if (index >= ARRAY_SIZE(keepCounts))
        return keepCounts[ARRAY_SIZE(keepCounts) - 1];

    return keepCounts[index];
}

/*
 * The next thing to do, waiting for it. Called with the mutex locked.
 */
static enum saverAction nextAction(struct saverFile *f, struct ring *own)
{
    for (;;) {
        if (f->file != NULL) {
            if (count > 0) {
                const struct ringRow *entry = &own->rows[first];
                if (entry->picture != f->picture)
                    return ACTION_CLOSE;

                own->work = *entry;
                first = (first + 1) % RING_ROWS;
                count--;
                return ACTION_ROW;
            }

            if ((ended == f->picture) || (picture != f->picture))
                return ACTION_CLOSE;
        } else if (handled != picture) {
            handled = picture;
            if (saveMode == SSTV_SAVE_OFF)
                continue;

            f->picture = picture;
            f->mode = mode;
            f->minRows = (saveMode == SSTV_SAVE_FULL) ? SSTV_SAVE_FULL_ROWS :
                                                        SSTV_SAVE_MIN_ROWS;
            return ACTION_OPEN;
        } else if (count > 0) {
            // Rows of a picture that is not saved, or whose file failed
            first = (first + 1) % RING_ROWS;
            count--;
            continue;
        } else {
            return ACTION_EXIT;
        }

        pthread_cond_wait(&cond, &mutex);
    }
}

// Writes wait while the radio transmits, as the log flush does
static void waitTx(void)
{
    while (rtx_isTransmitting())
        sleepFor(0, TX_WAIT_MS);
}

static void openFile(struct saverFile *f)
{
    struct sstvFileScan scan;
    const datetime_t *time = NULL;
#ifdef CONFIG_RTC
    const datetime_t local = utcToLocalTime(state.time,
                                            state.settings.utc_timezone);
    time = &local;
#endif

    f->nextRow = 0;
    f->rows = 0;
    waitTx();
    int ret = sstvFile_scan(&scan);
    if ((ret == 0) && (scan.highest >= SSTV_FILE_NUMBER_MAX))
        ret = -ENOSPC;
    if (ret == 0) {
        sstvFile_name(f->name, scan.highest + 1, time, f->mode);
        ret = sstvFile_create(&f->file, f->name);
    }

    if (ret < 0) {
        f->file = NULL;
        countFailed();
    }
}

// Close the file of a failed picture and remove it
static void dropFile(struct saverFile *f)
{
    char path[sizeof(SSTV_FILE_DIR) + SSTV_FILE_NAME_MAX + 1];

    fs_close(f->file);
    f->file = NULL;
    snprintf(path, sizeof(path), "%s/%s", SSTV_FILE_DIR, f->name);
    fs_remove(path);
}

// Append black rows up to row, then the row (NULL: padding only)
static int writeUpTo(struct saverFile *f, const uint16_t row,
                     const uint16_t *pixels)
{
    while (f->nextRow < row) {
        waitTx();
        int ret = sstvFile_writeRow(f->file, NULL);
        if (ret < 0)
            return ret;
        f->nextRow++;
    }

    if (pixels == NULL)
        return 0;

    waitTx();
    int ret = sstvFile_writeRow(f->file, pixels);
    if (ret < 0)
        return ret;

    f->nextRow++;
    f->rows++;
    return 0;
}

static void writeRow(struct saverFile *f, const struct ringRow *entry)
{
    // A row out of order or past the picture is not written
    if ((entry->row < f->nextRow) || (entry->row >= SSTV_FILE_HEIGHT))
        return;

    if (writeUpTo(f, entry->row, entry->pixels) < 0) {
        dropFile(f);
        countFailed();
    }
}

static void closeFile(struct saverFile *f)
{
    if (writeUpTo(f, SSTV_FILE_HEIGHT, NULL) < 0) {
        dropFile(f);
        countFailed();
        return;
    }

    if (f->rows < f->minRows) {
        dropFile(f);
        countClosed(f, false);
        return;
    }

    int ret = fs_close(f->file);
    f->file = NULL;
    if (ret < 0) {
        countFailed();
        return;
    }

    countClosed(f, true);
    sstvFile_prune(sstvSave_keepCount(state.settings.sstv_keep));
}

static void *saverThread(void *arg)
{
    struct ring *own = arg;
    struct saverFile f;

    memprof_registerThread("sstv sv");
    memset(&f, 0, sizeof(f));

    for (;;) {
        pthread_mutex_lock(&mutex);
        const enum saverAction action = nextAction(&f, own);
        if (action == ACTION_EXIT)
            ring = NULL;
        pthread_mutex_unlock(&mutex);

        switch (action) {
            case ACTION_OPEN:
                openFile(&f);
                break;
            case ACTION_ROW:
                // The work row is written only by this thread
                writeRow(&f, &own->work);
                break;
            case ACTION_CLOSE:
                closeFile(&f);
                break;
            case ACTION_EXIT:
                free(own);
                memprof_finishThread();
                return NULL;
        }
    }
}

/*
 * Start the saver thread with its ring. Called with the mutex locked.
 */
static void startThread(void)
{
    pthread_attr_t attr;
    pthread_t thread;

    ring = malloc(sizeof(struct ring));
    if (ring == NULL) {
        stats.failed++;
        return;
    }

    first = 0;
    count = 0;
    handled = picture - 1;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK_SIZE);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&thread, &attr, saverThread, ring) != 0) {
        free(ring);
        ring = NULL;
        stats.failed++;
    }
    pthread_attr_destroy(&attr);
}

/*
 * Sink calls, on the SSTV decoder thread: no file system call here, its
 * mutex may be held for a flash erase.
 */
static void sinkStart(uint8_t vis, const char *name)
{
    (void)vis;

    pthread_mutex_lock(&mutex);
    picture++;
    saveMode = state.settings.sstv_save;
    mode = name;
    if ((saveMode != SSTV_SAVE_OFF) && (ring == NULL))
        startThread();
    pthread_cond_signal(&cond);
    pthread_mutex_unlock(&mutex);
}

static void sinkRow(uint16_t row, const uint16_t *pixels)
{
    pthread_mutex_lock(&mutex);
    if ((ring != NULL) && (saveMode != SSTV_SAVE_OFF)) {
        if (count < RING_ROWS) {
            struct ringRow *entry = &ring->rows[(first + count) % RING_ROWS];

            memcpy(entry->pixels, pixels, sizeof(entry->pixels));
            entry->row = row;
            entry->picture = picture;
            count++;
            pthread_cond_signal(&cond);
        } else {
            stats.droppedRows++;
        }
    }
    pthread_mutex_unlock(&mutex);
}

static void sinkEnd(void)
{
    pthread_mutex_lock(&mutex);
    ended = picture;
    pthread_cond_signal(&cond);
    pthread_mutex_unlock(&mutex);
}

static const struct sstvRx_sink_ops saverOps = {
    .start = sinkStart,
    .row = sinkRow,
    .end = sinkEnd,
};

void sstvSave_init(void)
{
    sstvRx_setSink(&saverOps);
}

bool sstvSave_busy(void)
{
    pthread_mutex_lock(&mutex);
    const bool busy = (ring != NULL);
    pthread_mutex_unlock(&mutex);

    return busy;
}

void sstvSave_getStats(struct sstvSaveStats *out)
{
    pthread_mutex_lock(&mutex);
    *out = stats;
    pthread_mutex_unlock(&mutex);
}
