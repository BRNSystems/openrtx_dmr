/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef REC_QUEUE_H
#define REC_QUEUE_H

#include "core/rec_file.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Queue of the voice recorder, between the threads that produce frames and
 * the recorder thread that writes them, docs/specs/voice-recorder.md. A byte
 * ring of records: a start record for each new file, then frame records.
 * It decides where files end, so both sides agree. No locking: the caller
 * serialises the calls.
 */

#define REC_START_BYTES 24     ///< Bytes of a start record in the ring.
#define REC_FRAME_HEAD_BYTES 3 ///< Kind and length (2) before a frame.

/**
 * The call a frame belongs to. Frames of another call start a new file.
 */
struct recCall {
    uint32_t srcId;                   ///< DMR source ID, 0 otherwise.
    uint32_t dstId;                   ///< DMR destination ID, 0 otherwise.
    char callsign[REC_CALLSIGN_SIZE]; ///< M17, YSF source, NUL padded.
    uint8_t mode;                     ///< enum opmode, 0 for a memo.
    uint8_t flags;                    ///< enum recFlag.
    uint8_t format;                   ///< enum recFormat.
    uint16_t rate;                    ///< Sample rate, 0 for 8000.
};

/**
 * Kinds of record.
 */
enum recRecordKind {
    REC_RECORD_START = 1, ///< A new file: the call.
    REC_RECORD_FRAME = 2, ///< A frame of the file.
    REC_RECORD_ADPCM = 3, ///< An ADPCM block with its valid sample count.
};

/**
 * A record taken out of the queue.
 */
struct recRecord {
    struct recCall call;          ///< The call, of a start record.
    uint8_t frame[REC_FRAME_MAX]; ///< The frame, of a frame record.
    uint16_t len;                 ///< Bytes of the frame.
    uint8_t samples;              ///< Valid samples in an ADPCM block.
    uint8_t kind;                 ///< enum recRecordKind.
};

/**
 * Queue state.
 */
struct recQueue {
    uint8_t *buf;           ///< The ring.
    size_t size;            ///< Bytes of the ring.
    size_t head;            ///< Where the next byte goes.
    size_t count;           ///< Bytes in the ring, ending at head.
    long long lastPush;     ///< Time of the last frame queued, ms.
    uint32_t dropped;       ///< Frames dropped, the queue full.
    struct recCall current; ///< Call of the file in progress.
    bool open;              ///< A file is in progress.
};

/**
 * Start with an empty queue, no file in progress.
 *
 * @param q: the queue.
 * @param buf: the ring.
 * @param size: bytes of the ring.
 */
void recQueue_init(struct recQueue *q, uint8_t *buf, const size_t size);

/**
 * Queue a frame. A frame with no file in progress, after the hang time
 * since the last one, or of another call starts a new file: its start
 * record goes in with it, or neither does.
 *
 * @param q: the queue.
 * @param call: the call of the frame; its format gives the frame size.
 * @param frame: the frame.
 * @param now: the time, ms.
 * @param hangMs: longest gap within a file; 0 for a manual recording, which
 * neither ends on a gap nor splits on another call (only on another format).
 * @return 0, -ENOSPC if the queue is full (the frame dropped and counted), or
 * -EINVAL for an unknown format.
 */
int recQueue_frame(struct recQueue *q, const struct recCall *call,
                   const uint8_t *frame, const long long now,
                   const uint32_t hangMs);

/**
 * Queue an ADPCM block. A partial block ends the current WAV file, since
 * the WAV fact count can trim padding only at the end of the data.
 *
 * @param q: the queue.
 * @param call: the call owning the block.
 * @param frame: the complete, padded ADPCM block.
 * @param samples: valid samples in the block, from 1 to 161.
 * @param now: the time, ms.
 * @param hangMs: longest gap within a file.
 * @return 0, -EINVAL or -ENOSPC.
 */
int recQueue_adpcm(struct recQueue *q, const struct recCall *call,
                   const uint8_t *frame, const uint8_t samples,
                   const long long now, const uint32_t hangMs);

/**
 * End the file in progress once the hang time has passed without a frame.
 *
 * @param q: the queue.
 * @param now: the time, ms.
 * @param hangMs: the hang time; 0 never ends a file.
 * @return true if the file in progress ended now.
 */
bool recQueue_expire(struct recQueue *q, const long long now,
                     const uint32_t hangMs);

/**
 * End the file in progress: the next frame starts a new one.
 *
 * @param q: the queue.
 */
void recQueue_end(struct recQueue *q);

/**
 * Take the oldest record.
 *
 * @param q: the queue.
 * @param rec: the record.
 * @return true if a record was taken, false if the queue is empty.
 */
bool recQueue_pop(struct recQueue *q, struct recRecord *rec);

/**
 * Compare two calls.
 *
 * @return true if frames of both go in the same file.
 */
bool recQueue_sameCall(const struct recCall *a, const struct recCall *b);

#ifdef __cplusplus
}
#endif

#endif // REC_QUEUE_H
