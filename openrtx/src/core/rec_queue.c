/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/rec_queue.h"
#include "core/ima_adpcm.h"
#include <errno.h>
#include <string.h>

void recQueue_init(struct recQueue *q, uint8_t *buf, const size_t size)
{
    memset(q, 0, sizeof(*q));
    q->buf = buf;
    q->size = size;
}

static void put(struct recQueue *q, const void *data, const size_t len)
{
    const uint8_t *src = data;
    size_t first = q->size - q->head;
    if (first > len)
        first = len;

    memcpy(q->buf + q->head, src, first);
    memcpy(q->buf, src + first, len - first);
    q->head = (q->head + len) % q->size;
    q->count += len;
}

static void get(struct recQueue *q, void *data, const size_t len)
{
    uint8_t *dst = data;
    const size_t tail = (q->head + q->size - q->count) % q->size;
    size_t first = q->size - tail;
    if (first > len)
        first = len;

    memcpy(dst, q->buf + tail, first);
    memcpy(dst + first, q->buf, len - first);
    q->count -= len;
}

static void putU32(struct recQueue *q, const uint32_t v)
{
    const uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16),
                           (uint8_t)(v >> 24) };
    put(q, b, sizeof(b));
}

static uint32_t getU32(struct recQueue *q)
{
    uint8_t b[4];
    get(q, b, sizeof(b));

    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16)
         | ((uint32_t)b[3] << 24);
}

static void putStart(struct recQueue *q, const struct recCall *call)
{
    const uint8_t kind = REC_RECORD_START;
    const uint8_t tail[5] = { call->mode, call->flags, call->format,
                              (uint8_t)call->rate,
                              (uint8_t)(call->rate >> 8) };

    put(q, &kind, 1);
    putU32(q, call->srcId);
    putU32(q, call->dstId);
    put(q, call->callsign, REC_CALLSIGN_SIZE);
    put(q, tail, sizeof(tail));
}

static void getStart(struct recQueue *q, struct recCall *call)
{
    uint8_t tail[5];

    call->srcId = getU32(q);
    call->dstId = getU32(q);
    get(q, call->callsign, REC_CALLSIGN_SIZE);
    get(q, tail, sizeof(tail));
    call->mode = tail[0];
    call->flags = tail[1];
    call->format = tail[2];
    call->rate = (uint16_t)(tail[3] | (tail[4] << 8));
}

bool recQueue_sameCall(const struct recCall *a, const struct recCall *b)
{
    return (a->srcId == b->srcId) && (a->dstId == b->dstId)
        && (a->mode == b->mode) && (a->flags == b->flags)
        && (a->format == b->format) && (a->rate == b->rate)
        && (memcmp(a->callsign, b->callsign, REC_CALLSIGN_SIZE) == 0);
}

static bool needsStart(const struct recQueue *q, const struct recCall *call,
                       const long long now, const uint32_t hangMs)
{
    if (q->open == false)
        return true;

    if ((call->format != q->current.format) || (call->rate != q->current.rate))
        return true;

    // A manual recording carries every call of its mode in one file
    if (hangMs == 0)
        return false;

    if ((now - q->lastPush) > (long long)hangMs)
        return true;

    return recQueue_sameCall(call, &q->current) == false;
}

static int queueFrame(struct recQueue *q, const struct recCall *call,
                      const uint8_t *frame, const uint8_t samples,
                      const long long now, const uint32_t hangMs)
{
    const size_t len = recFile_frameSize(call->format);
    if (len == 0)
        return -EINVAL;

    const bool start = needsStart(q, call, now, hangMs);
    const size_t need = len + REC_FRAME_HEAD_BYTES + (samples != 0)
                      + (start ? REC_START_BYTES : 0);

    if ((q->size - q->count) < need) {
        q->dropped++;
        return -ENOSPC;
    }

    if (start) {
        putStart(q, call);
        q->current = *call;
        q->open = true;
    }

    const uint8_t head[REC_FRAME_HEAD_BYTES] = {
        samples ? REC_RECORD_ADPCM : REC_RECORD_FRAME,
        (uint8_t)len, (uint8_t)(len >> 8),
    };
    put(q, head, sizeof(head));
    if (samples != 0)
        put(q, &samples, 1);
    put(q, frame, len);
    q->lastPush = now;
    if ((samples != 0) && (samples < IMA_ADPCM_BLOCK_SAMPLES))
        q->open = false;

    return 0;
}

int recQueue_frame(struct recQueue *q, const struct recCall *call,
                   const uint8_t *frame, const long long now,
                   const uint32_t hangMs)
{
    const uint8_t samples = (call->format == REC_FORMAT_ADPCM) ?
                                IMA_ADPCM_BLOCK_SAMPLES :
                                0;
    return queueFrame(q, call, frame, samples, now, hangMs);
}

int recQueue_adpcm(struct recQueue *q, const struct recCall *call,
                   const uint8_t *frame, const uint8_t samples,
                   const long long now, const uint32_t hangMs)
{
    if ((call->format != REC_FORMAT_ADPCM) || (samples == 0)
        || (samples > IMA_ADPCM_BLOCK_SAMPLES))
        return -EINVAL;
    return queueFrame(q, call, frame, samples, now, hangMs);
}

bool recQueue_expire(struct recQueue *q, const long long now,
                     const uint32_t hangMs)
{
    if ((q->open == false) || (hangMs == 0))
        return false;

    if ((now - q->lastPush) <= (long long)hangMs)
        return false;

    q->open = false;
    return true;
}

void recQueue_end(struct recQueue *q)
{
    q->open = false;
}

bool recQueue_pop(struct recQueue *q, struct recRecord *rec)
{
    if (q->count == 0)
        return false;

    get(q, &rec->kind, 1);
    if (rec->kind == REC_RECORD_START) {
        getStart(q, &rec->call);
        rec->len = 0;
    } else {
        uint8_t len[2];
        get(q, len, sizeof(len));
        rec->len = (uint16_t)(len[0] | (len[1] << 8));
        rec->samples = 0;
        if (rec->kind == REC_RECORD_ADPCM)
            get(q, &rec->samples, 1);
        get(q, rec->frame, rec->len);
    }

    return true;
}
