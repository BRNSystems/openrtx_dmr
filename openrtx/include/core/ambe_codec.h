/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AMBE_CODEC_H
#define AMBE_CODEC_H

#include "core/audio_path.h"
#include "core/ambe.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * AMBE+2 codec thread, the DMR counterpart of audio_codec.h: encodes audio
 * from an input path into AMBE frames, or decodes AMBE frames to an output
 * path. Frames are exchanged through a queue of AMBE_FRAME_BYTES elements.
 */

/**
 * Start encoding audio from the given path.
 *
 * @param path: audio path to read from, must be open.
 * @return 0 on success, a negative errno value otherwise.
 */
int ambeCodec_startEncode(const pathId path);

/**
 * Start decoding audio to the given path.
 *
 * @param path: audio path to write to, must be open.
 * @return 0 on success, a negative errno value otherwise.
 */
int ambeCodec_startDecode(const pathId path);

/**
 * Stop the codec thread, if running, and wait for it to terminate.
 */
void ambeCodec_stop(void);

/**
 * @return true if the codec thread is running.
 */
bool ambeCodec_running(void);

/**
 * @return the number of frames waiting in the queue.
 */
size_t ambeCodec_queued(void);

/**
 * Pop an encoded frame.
 *
 * @param frame: destination, AMBE_FRAME_BYTES long.
 * @return 0 on success, -EAGAIN if the queue is empty, -EPERM if the codec
 * is not running.
 */
int ambeCodec_popFrame(uint8_t *frame);

/**
 * Push a frame to be decoded. When the queue is full the oldest frame is
 * dropped.
 *
 * @param frame: source, AMBE_FRAME_BYTES long.
 * @return 0 on success, -EPERM if the codec is not running.
 */
int ambeCodec_pushFrame(const uint8_t *frame);

#ifdef __cplusplus
}
#endif

#endif // AMBE_CODEC_H
