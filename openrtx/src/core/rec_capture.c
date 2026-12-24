/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include "core/audio_stream.h"
#include "core/dsp.h"
#include "core/memory_profiling.h"
#include "core/rec_capture.h"
#include "core/rec_file.h"
#include "core/threads.h"
#include "core/utils.h"
#include "hwconfig.h"

// The filtering of the Codec2 encoder, core/audio_codec.c
#ifndef CONFIG_MIC_GAIN
#define CONFIG_MIC_GAIN 1
#endif
#ifndef CONFIG_MIC_OVERSAMPLE
#define CONFIG_MIC_OVERSAMPLE 1
#endif

#define CAPTURE_RATE 8000 ///< Samples per second, after decimation.
#define DMA_SAMPLES (REC_FRAME_SAMPLES * 2 * CONFIG_MIC_OVERSAMPLE)

/**
 * The capture, on the heap while it runs.
 */
struct capture {
    pthread_t thread;                 ///< The capture thread.
    recCaptureFn fn;                  ///< Frame consumer.
    stream_sample_t dma[DMA_SAMPLES]; ///< Double-buffered stream.
    uint8_t frame[REC_FRAME_MAX];     ///< Frame handed over.
    uint16_t peak;                    ///< Loudest sample of the last frame.
    pathId path;                      ///< Input path.
    uint8_t format;                   ///< REC_FORMAT_PCM or _ULAW.
    bool stop;                        ///< Stop asked.
    bool running;                     ///< Thread alive.
};

static struct capture *cap;

/*
 * Filter a block in place as the Codec2 encoder does; returns the samples
 * kept after decimation.
 */
static size_t filter(dataBlock_t *audio, struct dcBlock *dc,
                     struct decimatorState *dec)
{
    size_t out = 0;

    (void)dec;
    for (size_t i = 0; i < audio->len; i++) {
        int16_t sample = audio->data[i];
#if CONFIG_MIC_OVERSAMPLE > 1
        if (!dsp_decimator(dec, &sample, CONFIG_MIC_OVERSAMPLE))
            continue;
#endif
        sample = dsp_dcBlockFilter(dc, sample);
        audio->data[out++] = s16_mulSat(sample, CONFIG_MIC_GAIN);
    }

    return out;
}

static void handOver(const int16_t *samples, const size_t count)
{
    uint16_t peak = 0;
    size_t len = 0;

    for (size_t i = 0; i < count; i++) {
        const int16_t s = samples[i];
        const uint16_t mag = (s < 0) ? (uint16_t)(-(int32_t)s) : (uint16_t)s;
        if (mag > peak)
            peak = mag;

        if (cap->format == REC_FORMAT_ULAW) {
            cap->frame[len++] = recFile_ulawEncode(s);
        } else {
            cap->frame[len++] = (uint8_t)s;
            cap->frame[len++] = (uint8_t)((uint16_t)s >> 8);
        }
    }

    cap->peak = (peak > INT16_MAX) ? INT16_MAX : peak;
    cap->fn(cap->frame, len);
}

static void *captureThread(void *arg)
{
    struct dcBlock dc;
    struct decimatorState dec;

    (void)arg;
    memprof_registerThread("rec cap");

    const streamId id = audioStream_start(cap->path, cap->dma, DMA_SAMPLES,
                                          CAPTURE_RATE * CONFIG_MIC_OVERSAMPLE,
                                          STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (id < 0)
        goto exit;

    dsp_resetState(dc);
    dsp_resetState(dec);

    while (!cap->stop && (audioPath_getStatus(cap->path) == PATH_OPEN)) {
        dataBlock_t audio = inputStream_getData(id);
        if ((audio.data == NULL) || (audio.len == 0))
            break;

        const size_t count = filter(&audio, &dc, &dec);
        if (count == REC_FRAME_SAMPLES)
            handOver(audio.data, count);
    }

    audioStream_terminate(id);
exit:
    cap->running = false;
    return NULL;
}

int recCapture_start(const pathId path, const uint8_t format, recCaptureFn fn)
{
    pthread_attr_t attr;

    if (!recFile_isWav(format))
        return -EINVAL;
    if (cap != NULL)
        return -EBUSY;

    cap = calloc(1, sizeof(*cap));
    if (cap == NULL)
        return -ENOMEM;

    cap->fn = fn;
    cap->path = path;
    cap->format = format;
    cap->running = true;

    pthread_attr_init(&attr);
#ifdef _MIOSIX
    struct sched_param param;
    pthread_attr_setstacksize(&attr, REC_CAPTURE_THREAD_STKSIZE);
    // As the Codec2 encoder: a block late is a block lost
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&attr, &param);
#endif

    if (pthread_create(&cap->thread, &attr, captureThread, NULL) != 0) {
        free(cap);
        cap = NULL;
        return -ENOMEM;
    }

    return 0;
}

void recCapture_stop(void)
{
    if (cap == NULL)
        return;

    cap->stop = true;
    pthread_join(cap->thread, NULL);
    free(cap);
    cap = NULL;
}

bool recCapture_running(void)
{
    return (cap != NULL) && cap->running;
}

uint16_t recCapture_peak(void)
{
    return (cap != NULL) ? cap->peak : 0;
}
