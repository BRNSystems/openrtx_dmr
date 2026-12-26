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

static void handOverAdpcm(const int16_t *samples, const size_t count)
{
    captureFn((const uint8_t *)samples, count * sizeof(*samples));
}

/*
 * Each block of the loop thread, as frames of the WAV format: a block of
 * 16 kHz makes two.
 */
static void handOver(const int16_t *samples, const size_t count)
{
    uint8_t frame[REC_FRAME_MAX];

    for (size_t i = 0; (i + REC_FRAME_SAMPLES) <= count; i += REC_FRAME_SAMPLES) {
        const size_t len = recFile_packWav(captureFormat, samples + i,
                                           REC_FRAME_SAMPLES, frame);
        captureFn(frame, len);
    }
}

int recCapture_start(const pathId path, const uint8_t format,
                     const uint32_t rate, recCaptureFn fn)
{
    if (!recFile_isWav(format))
        return -EINVAL;
    if (audioLoop_busy())
        return -EBUSY;

    captureFn = fn;
    captureFormat = format;
    return audioLoop_start(AUDIO_LOOP_RECORDER, path, -1, rate,
                           (format == REC_FORMAT_ADPCM) ? handOverAdpcm :
                                                          handOver);
}

void recCapture_stop(void)
{
    audioLoop_stop(AUDIO_LOOP_RECORDER);
}

bool recCapture_running(void)
{
    return audioLoop_running(AUDIO_LOOP_RECORDER);
}

uint16_t recCapture_peak(void)
{
    return audioLoop_peak();
}
