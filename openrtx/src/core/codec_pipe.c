/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/codec_pipe.h"
#include "interfaces/delays.h"
#include <errno.h>

#define WAIT_MS 5 ///< Between two tries to read or write.

void codecPipe_run(const struct codecPipe *pipe, codecPipeFn convert,
                   void *codec, const bool *stop)
{
    int16_t samples[CODEC_PIPE_SAMPLES];
    uint64_t frame[2]; // CODEC_PIPE_FRAME_MAX bytes, aligned for a codec
    void *in = pipe->decode ? (void *)frame : (void *)samples;
    void *out = pipe->decode ? (void *)samples : (void *)frame;
    bool ended = false;

    while (!*stop) {
        const int ret = ended ? -ENODATA : pipe->read(in);
        if (ret == -ENODATA)
            ended = true;
        if (ret < 0) {
            sleepFor(0u, WAIT_MS);
            continue;
        }

        convert(codec, in, out);
        while (!*stop && !pipe->write(out))
            sleepFor(0u, WAIT_MS);
    }
}
