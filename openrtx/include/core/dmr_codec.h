/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_CODEC_H
#define DMR_CODEC_H

#include "core/audio_path.h"
#include "core/codec_pipe.h"
#include "core/vocoder.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DMR voice codec thread, the DMR counterpart of audio_codec.h: encodes audio
 * from an input path into DMR voice frames, or decodes DMR voice frames to an
 * output path, with the vocoder given to dmrCodec_init(). Frames are exchanged
 * through a queue of DMR_VOICE_FRAME_BYTES elements, buffered for the three
 * frame bursts of the DMR air interface.
 */

/**
 * Select the vocoder and allocate its state.
 *
 * @param ops: vocoder to use until dmrCodec_terminate().
 * @return 0 on success, a negative errno value otherwise.
 */
int dmrCodec_init(const struct vocoder_ops *ops);

/**
 * Stop the codec thread, if running, and release the vocoder state.
 */
void dmrCodec_terminate(void);

/**
 * Start encoding audio from the given path.
 *
 * @param path: audio path to read from, must be open.
 * @return 0 on success, a negative errno value otherwise.
 */
int dmrCodec_startEncode(const pathId path);

/**
 * Start decoding audio to the given path.
 *
 * @param path: audio path to write to, must be open.
 * @return 0 on success, a negative errno value otherwise.
 */
int dmrCodec_startDecode(const pathId path);

/**
 * Convert frames from memory to memory, core/codec_pipe.h, in place of what
 * the thread did.
 *
 * @param pipe: the pipe, which must stay valid until it is stopped.
 * @return 0 on success, -EPERM without a vocoder, -ENOMEM.
 */
int dmrCodec_startPipe(const struct codecPipe *pipe);

/**
 * Stop the pipe and wait for its thread; nothing if another operation runs.
 */
void dmrCodec_stopPipe(void);

/**
 * Stop the codec thread, if running, and wait for it to terminate.
 */
void dmrCodec_stop(void);

/**
 * @return true if the codec thread is running.
 */
bool dmrCodec_running(void);

/**
 * @return the number of frames waiting in the queue.
 */
size_t dmrCodec_queued(void);

/**
 * Pop an encoded frame.
 *
 * @param frame: destination, DMR_VOICE_FRAME_BYTES long.
 * @return 0 on success, -EAGAIN if the queue is empty, -EPERM if the codec
 * is not running.
 */
int dmrCodec_popFrame(uint8_t *frame);

/**
 * Push a frame to be decoded. When the queue is full the oldest frame is
 * dropped.
 *
 * @param frame: source, DMR_VOICE_FRAME_BYTES long.
 * @return 0 on success, -EPERM if the codec is not running.
 */
int dmrCodec_pushFrame(const uint8_t *frame);

#ifdef __cplusplus
}
#endif

#endif // DMR_CODEC_H
