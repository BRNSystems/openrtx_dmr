/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CODEC_PIPE_H
#define CODEC_PIPE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A codec thread (core/audio_codec.h, core/dmr_codec.h) working from memory
 * to memory instead of on an audio path: it reads a frame from its user,
 * converts it and hands the result back, as fast as the user takes it. For
 * the voice recorder, which sends a WAV in a digital mode and an encoded
 * recording in FM.
 */

#define CODEC_PIPE_SAMPLES 160 ///< Samples of a frame, 20 ms at 8 kHz.
#define CODEC_PIPE_FRAME_MAX 9 ///< Bytes of the largest encoded frame.

/**
 * What a pipe converts, called on the codec thread. Encoding, the input is
 * CODEC_PIPE_SAMPLES samples and the output an encoded frame of the codec;
 * decoding, the other way round.
 */
struct codecPipe {
    /**
     * Fill in the next input frame.
     *
     * @return 0, -EAGAIN if there is none yet, -ENODATA at the end.
     */
    int (*read)(void *in);
    /**
     * Take an output frame.
     *
     * @return false if there is no room now: it is offered again.
     */
    bool (*write)(const void *out);
    bool decode; ///< Decode, else encode.
};

/**
 * Convert a frame.
 *
 * @param codec: the state of the codec.
 * @param in: input frame, may be modified.
 * @param out: output frame.
 */
typedef void (*codecPipeFn)(void *codec, void *in, void *out);

/**
 * Run a pipe until it is stopped. At the end of the input it waits for the
 * stop: the thread belongs to who started it. Without memory for its buffer
 * it returns, and the user gets no output.
 *
 * @param pipe: the pipe.
 * @param convert: converts a frame.
 * @param codec: passed to convert.
 * @param stop: set by another thread to end it.
 */
void codecPipe_run(const struct codecPipe *pipe, codecPipeFn convert,
                   void *codec, const bool *stop);

#ifdef __cplusplus
}
#endif

#endif // CODEC_PIPE_H
