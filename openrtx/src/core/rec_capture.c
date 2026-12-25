/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdlib.h>
#include "core/audio_loop.h"
#include "core/ima_adpcm.h"
#include "core/rec_capture.h"
#include "core/rec_file.h"

static recCaptureFn captureFn;
static struct imaAdpcm *adpcm;
static uint8_t captureFormat;

/*
 * ADPCM blocks hold 161 samples: each block of the loop completes at most
 * one, sometimes none.
 */
static void handOverAdpcm(const int16_t *samples, const size_t count)
{
    size_t done = 0;

    while (done < count) {
        done += imaAdpcm_encode(adpcm, samples + done, count - done);
        if (imaAdpcm_blockEnd(adpcm))
            captureFn(adpcm->block, IMA_ADPCM_BLOCK_BYTES);
    }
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
    if (audioLoop_running())
        return -EBUSY;

    // A capture whose path closed stopped without recCapture_stop()
    free(adpcm);
    adpcm = NULL;
    if (format == REC_FORMAT_ADPCM) {
        adpcm = malloc(sizeof(*adpcm));
        if (adpcm == NULL)
            return -ENOMEM;
        imaAdpcm_encodeReset(adpcm);
    }

    captureFn = fn;
    captureFormat = format;
    const int ret = audioLoop_start(path, -1, rate,
                                    (adpcm != NULL) ? handOverAdpcm : handOver);
    if (ret < 0) {
        free(adpcm);
        adpcm = NULL;
    }
    return ret;
}

void recCapture_stop(void)
{
    audioLoop_stop();
    free(adpcm);
    adpcm = NULL;
}

bool recCapture_running(void)
{
    return audioLoop_running();
}

uint16_t recCapture_peak(void)
{
    return audioLoop_peak();
}
