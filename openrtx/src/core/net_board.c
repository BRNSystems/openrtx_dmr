/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_board.h"
#include "core/fs.h"
#include "core/net_bucket.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define FORMER_NOTES 32 ///< Of a file of the time when it held fewer.

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct netNote *waiting; ///< Not written yet, NULL for none.
static uint8_t waitingCount;
static uint32_t waitingSince;   ///< When the first of them came.
static struct netBucket owner;
static struct netBucket guests;

static int seekNote(struct fsFile *file, const uint32_t slot)
{
    return fs_seek(file, slot * sizeof(struct netNote));
}

/*
 * Number of the newest note of the file.
 */
static uint32_t newestStored(void)
{
    struct fsFile *file;
    uint32_t newest = 0;

    if (fs_open(&file, NET_BOARD_FILE, FS_O_READ) < 0)
        return 0;

    for (size_t i = 0; i < NET_BOARD_NOTES; i++) {
        uint32_t found;
        if ((seekNote(file, i) < 0)
            || (fs_read(file, &found, sizeof(found)) != sizeof(found)))
            break;
        if (found > newest)
            newest = found;
    }
    fs_close(file);

    return newest;
}

static uint32_t newestOfAll(void)
{
    return (waitingCount > 0) ? waiting[waitingCount - 1].number :
                                newestStored();
}

/*
 * A note at the place its number has in a file of a size.
 */
static int readStored(struct fsFile *file, const uint32_t number,
                      const uint32_t notes, struct netNote *note)
{
    int ret = seekNote(file, number % notes);
    if (ret == 0)
        ret = fs_read(file, note, sizeof(*note));
    if (ret < 0)
        return ret;

    return ((ret == sizeof(*note)) && (note->number == number)) ? 0 : -ENOENT;
}

static int writeNotes(const struct netNote *notes, const size_t count)
{
    struct fsFile *file;

    fs_mkdir(NET_BOARD_DIR);
    int ret = fs_open(&file, NET_BOARD_FILE,
                      FS_O_READ | FS_O_WRITE | FS_O_CREATE);
    if (ret < 0)
        return ret;

    for (size_t i = 0; (i < count) && (ret >= 0); i++) {
        ret = seekNote(file, notes[i].number % NET_BOARD_NOTES);
        if (ret == 0)
            ret = fs_write(file, &notes[i], sizeof(notes[i]));
    }
    const int closed = fs_close(file);

    return (ret < 0) ? ret : closed;
}

/*
 * Under the mutex.
 */
static int flush(void)
{
    if (waitingCount == 0)
        return 0;

    const int ret = writeNotes(waiting, waitingCount);
    if (ret < 0)
        return ret;

    waitingCount = 0;
    free(waiting);
    waiting = NULL;
    return 0;
}

int netBoard_flush(void)
{
    pthread_mutex_lock(&mutex);
    const int ret = flush();
    pthread_mutex_unlock(&mutex);

    return ret;
}

void netBoard_run(const uint32_t now)
{
    if ((waitingCount == 0) || ((now - waitingSince) < NET_BOARD_WAIT_MS)
        || rtx_isTransmitting())
        return;

    // If it fails, again after the same time
    waitingSince = now;
    netBoard_flush();
}

uint32_t netBoard_newest(void)
{
    pthread_mutex_lock(&mutex);
    const uint32_t newest = newestOfAll();
    pthread_mutex_unlock(&mutex);

    return newest;
}

/*
 * The note among those that wait, or NULL.
 */
static struct netNote *findWaiting(const uint32_t number)
{
    for (size_t i = 0; i < waitingCount; i++) {
        if (waiting[i].number == number)
            return &waiting[i];
    }

    return NULL;
}

int netBoard_read(const uint32_t number, struct netNote *note)
{
    struct fsFile *file;

    pthread_mutex_lock(&mutex);
    const struct netNote *found = findWaiting(number);
    if (found != NULL)
        *note = *found;
    pthread_mutex_unlock(&mutex);
    if (found != NULL)
        return 0;

    if (number == 0)
        return -ENOENT;
    int ret = fs_open(&file, NET_BOARD_FILE, FS_O_READ);
    if (ret < 0)
        return ret;
    ret = readStored(file, number, NET_BOARD_NOTES, note);
    if (ret == -ENOENT)
        ret = readStored(file, number, FORMER_NOTES, note);
    fs_close(file);

    note->name[NET_BOARD_NAME_SIZE - 1] = '\0';
    note->text[NET_BOARD_TEXT_SIZE - 1] = '\0';
    return ret;
}

/*
 * Under the mutex: put a note to those that wait. When they are all there
 * they are written.
 */
static int enqueue(struct netNote *note, const uint32_t now)
{
    if (waitingCount == NET_BOARD_WAITING) {
        // Writing them failed
        const int ret = flush();
        if (ret < 0)
            return ret;
    }

    note->number = newestOfAll() + 1;
    if (waiting == NULL) {
        waiting = (struct netNote *)malloc(NET_BOARD_WAITING * sizeof(*note));
        waitingSince = now;
    }
    if (waiting == NULL)
        return writeNotes(note, 1);

    waiting[waitingCount++] = *note;
    return (waitingCount == NET_BOARD_WAITING) ? flush() : 0;
}

int netBoard_add(struct netNote *note, const uint32_t now)
{
    const bool isOwner = (note->flags & NET_NOTE_OWNER) != 0;

    if (note->text[0] == '\0')
        return -EINVAL;
    if (fs_isMounted() == false)
        return -ENODEV;
    if ((waitingCount >= (NET_BOARD_WAITING - 1)) && rtx_isTransmitting())
        return -EBUSY;
    if (netBucket_take(isOwner ? &owner : &guests, NET_BOARD_AT_ONCE,
                       isOwner ? NET_BOARD_OWNER_MS : NET_BOARD_GUEST_MS, now)
        == false)
        return -EAGAIN;

    note->reserved = 0;
    pthread_mutex_lock(&mutex);
    const int ret = enqueue(note, now);
    pthread_mutex_unlock(&mutex);

    return ret;
}

int netBoard_delete(const uint32_t number)
{
    struct netNote note;
    int ret = 0;

    if (rtx_isTransmitting())
        return -EBUSY;

    pthread_mutex_lock(&mutex);
    struct netNote *found = findWaiting(number);
    if (found != NULL)
        found->text[0] = '\0';
    pthread_mutex_unlock(&mutex);
    if (found != NULL)
        return 0;

    ret = netBoard_read(number, &note);
    if (ret < 0)
        return ret;

    // It keeps its number, or the newest one would be given again
    memset(note.name, 0x00, sizeof(note.name));
    memset(note.text, 0x00, sizeof(note.text));
    pthread_mutex_lock(&mutex);
    ret = writeNotes(&note, 1);
    pthread_mutex_unlock(&mutex);

    return ret;
}
