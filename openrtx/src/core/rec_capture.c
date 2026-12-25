/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include "core/audio_loop.h"
#include "core/rec_capture.h"
#include "core/rec_file.h"

static recCaptureFn captureFn;
static uint8_t captureFormat;

/*
 * Each block of the loop thread, as a frame of the WAV format.
 */
static void handOver(const int16_t *samples, const size_t count)
{
    uint8_t frame[REC_FRAME_MAX];

    const size_t len = recFile_packWav(captureFormat, samples, count, frame);
    captureFn(frame, len);
}

int recCapture_start(const pathId path, const uint8_t format, recCaptureFn fn)
{
    if (!recFile_isWav(format))
        return -EINVAL;
    if (audioLoop_running())
        return -EBUSY;

    captureFn = fn;
    captureFormat = format;
    return audioLoop_start(path, -1, handOver);
}

void recCapture_stop(void)
{
    audioLoop_stop();
}

bool recCapture_running(void)
{
    return audioLoop_running();
}

uint16_t recCapture_peak(void)
{
    return audioLoop_peak();
}
