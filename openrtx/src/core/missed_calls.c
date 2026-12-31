/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/missed_calls.h"
#include "core/fs.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MS_PER_UNIT 100 ///< Of a duration.
#define UNITS_PER_SECOND 10U
#define LOG_DIR "/log"

bool missedCalls_isToUs(const struct eventRecord *rec,
                        const struct missedOwner *owner)
{
    char to[MISSED_FROM_SIZE] = "";

    if ((rec->kind != EVENT_RX) || (rec->src[0] == '\0'))
        return false;

    memcpy(to, rec->dst, EVENTLOG_PARTY_LEN);
    if ((rec->mode == OPMODE_DMR) || (rec->mode == OPMODE_DMR2))
        return ((rec->info & EVENTLOG_INFO_PRIVATE) != 0) && (owner->dmrId != 0)
            && (strtoul(to, NULL, 10) == owner->dmrId);
    if (rec->mode == OPMODE_M17)
        return (owner->callsign[0] != '\0')
            && (strcasecmp(to, owner->callsign) == 0);

    return false;
}

static bool sameCaller(const struct missedCall *a, const struct missedCall *b)
{
    return (a->mode == b->mode) && (strcmp(a->from, b->from) == 0);
}

static void sentOver(struct missedTracker *tracker,
                     const struct eventRecord *rec, const long long now)
{
    // Shorter ones are sent by the radio itself: acknowledgements, answers
    if (rec->duration < MISSED_ANSWER_MIN)
        return;

    tracker->sent = now;
    tracker->sentMode = rec->mode;
    if (tracker->pending && (tracker->call.mode == rec->mode))
        tracker->pending = false;
}

bool missedCalls_over(struct missedTracker *tracker,
                      const struct eventRecord *rec,
                      const struct missedOwner *owner, const long long now,
                      const uint32_t time, const char *recording,
                      struct missedCall *missed)
{
    struct missedCall *call = &tracker->call;
    struct missedCall heard = { 0 };
    bool other = false;

    if (rec->kind == EVENT_TX) {
        sentOver(tracker, rec, now);
        return false;
    }

    if (!missedCalls_isToUs(rec, owner))
        return false;

    const long long start = now - ((long long)rec->duration * MS_PER_UNIT);
    if ((tracker->sentMode == rec->mode)
        && ((start - tracker->sent) < MISSED_ANSWER_MS))
        return false;

    memcpy(heard.from, rec->src, EVENTLOG_PARTY_LEN);
    heard.mode = rec->mode;
    heard.duration = rec->duration;
    heard.overs = 1;
    heard.time = (time == 0) ? 0 : (time - (rec->duration / UNITS_PER_SECOND));
    snprintf(heard.recording, sizeof(heard.recording), "%s", recording);

    if (tracker->pending && sameCaller(call, &heard)) {
        if (call->overs < UINT8_MAX)
            call->overs++;
        // The longest over is the one worth hearing
        if (heard.duration > call->duration) {
            call->duration = heard.duration;
            memcpy(call->recording, heard.recording, sizeof(call->recording));
        }
    } else {
        other = tracker->pending;
        if (other)
            *missed = *call;
        *call = heard;
        tracker->pending = true;
    }

    tracker->heard = now;
    return other;
}

bool missedCalls_due(struct missedTracker *tracker, const long long now,
                     struct missedCall *missed)
{
    if (!tracker->pending || ((now - tracker->heard) < MISSED_ANSWER_MS))
        return false;

    *missed = tracker->call;
    tracker->pending = false;
    return true;
}

int missedCalls_load(struct missedList *list)
{
    struct fsFile *file;

    memset(list, 0, sizeof(*list));
    int ret = fs_open(&file, MISSED_PATH, FS_O_READ);
    if (ret == -ENOENT)
        return 0;
    if (ret < 0)
        return ret;

    ret = fs_read(file, list->call, sizeof(list->call));
    fs_close(file);
    if (ret < 0)
        return ret;

    list->count = (size_t)ret / sizeof(list->call[0]);
    for (size_t i = 0; i < list->count; i++) {
        list->call[i].from[MISSED_FROM_SIZE - 1U] = '\0';
        list->call[i].recording[REC_NAME_SIZE - 1] = '\0';
    }
    return 0;
}

int missedCalls_save(const struct missedList *list)
{
    const size_t size = list->count * sizeof(list->call[0]);
    struct fsFile *file;

    int ret = fs_mkdir(LOG_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    ret = fs_open(&file, MISSED_PATH, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret < 0)
        return ret;

    ret = fs_write(file, list->call, size);
    const int closed = fs_close(file);
    return (ret < 0) ? ret : closed;
}

/*
 * True if a file is the recording of a call to this radio.
 */
static bool isRecorded(const char *name)
{
    char path[REC_PATH_SIZE];
    uint8_t start[REC_HEADER_SIZE];
    struct recHeader header;
    struct fsFile *file;

    if (name[0] == '\0')
        return false;

    snprintf(path, sizeof(path), REC_DIR "/%s", name);
    if (fs_open(&file, path, FS_O_READ) < 0)
        return false;

    const int ret = fs_read(file, start, sizeof(start));
    fs_close(file);
    return (ret > 0) && (recFile_parseHeader(start, (size_t)ret, &header) == 0)
        && ((header.flags & REC_FLAG_OWN) != 0);
}

int missedCalls_add(const struct missedCall *call)
{
    struct missedList *list = malloc(sizeof(*list));

    if (list == NULL)
        return -ENOMEM;

    int ret = missedCalls_load(list);
    if (ret == 0) {
        if (list->count < MISSED_MAX)
            list->count++;
        memmove(&list->call[1], &list->call[0],
                (list->count - 1U) * sizeof(list->call[0]));
        list->call[0] = *call;
        if (!isRecorded(call->recording))
            list->call[0].recording[0] = '\0';
        ret = missedCalls_save(list);
    }
    if (ret == 0)
        ret = (int)missedCalls_unseen(list);

    free(list);
    return ret;
}

size_t missedCalls_unseen(const struct missedList *list)
{
    size_t count = 0;

    for (size_t i = 0; i < list->count; i++) {
        if (list->call[i].seen == 0)
            count++;
    }

    return count;
}
