/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include "core/audio_loop.h"
#include "core/trace.h"
#include "core/audio_stream.h"
#include "core/dsp.h"
#include "core/memory_profiling.h"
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

#define LOOP_RATE 8000 ///< Samples per second, after decimation.
#define OUT_RATE 48000 ///< Output samples per second.
#define OUT_STEPS (OUT_RATE / LOOP_RATE)
#define IN_SAMPLES (AUDIO_LOOP_SAMPLES * 2 * CONFIG_MIC_OVERSAMPLE)
#define OUT_SAMPLES (AUDIO_LOOP_SAMPLES * OUT_STEPS * 2)

/**
 * The loop, on the heap while it runs.
 */
struct loop {
    pthread_t thread;               ///< The loop thread.
    audioLoopTap tap;               ///< Block consumer, or NULL.
    audioLoopSource source;         ///< Block producer, without input.
    stream_sample_t in[IN_SAMPLES]; ///< Double-buffered input stream.
    stream_sample_t *out;           ///< Double-buffered output, or NULL.
    int16_t last;                   ///< Last sample written out.
    uint16_t peak;                  ///< Loudest sample of the last block.
    pathId inPath;                  ///< Input path, negative for none.
    pathId outPath;                 ///< Output path, negative for none.
    bool stop;                      ///< Stop asked.
    bool running;                   ///< Thread alive.
};

static struct loop *lp;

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

static uint16_t peakOf(const int16_t *samples, const size_t count)
{
    uint16_t peak = 0;

    for (size_t i = 0; i < count; i++) {
        const int32_t s = samples[i];
        const uint16_t mag = (uint16_t)((s < 0) ? -s : s);
        if (mag > peak)
            peak = mag;
    }

    return (peak > INT16_MAX) ? INT16_MAX : peak;
}

/*
 * A block to the output, raised from 8 to 48 kHz by straight lines between
 * the samples, so the PWM carries no images of the voice band.
 */
static void writeOut(const streamId id, const int16_t *samples,
                     const size_t count)
{
    stream_sample_t *buf = outputStream_getIdleBuffer(id);
    if (buf == NULL)
        return;

    int32_t prev = lp->last;
    for (size_t i = 0; i < count; i++) {
        const int32_t step = samples[i] - prev;
        for (int32_t k = 1; k <= OUT_STEPS; k++)
            *buf++ = (stream_sample_t)(prev + ((step * k) / OUT_STEPS));
        prev = samples[i];
    }

    lp->last = (int16_t)prev;
    outputStream_sync(id, true);
}

static bool pathsOpen(void)
{
    if ((lp->inPath >= 0) && (audioPath_getStatus(lp->inPath) != PATH_OPEN))
        return false;

    return (lp->outPath < 0) || (audioPath_getStatus(lp->outPath) == PATH_OPEN);
}

/*
 * Without input: the source's blocks out, paced by the output stream.
 */
static void runSource(const streamId outId)
{
    while (!lp->stop && pathsOpen()) {
        trace_alive(TRACE_AUDIO);
        if (!lp->source(lp->in, AUDIO_LOOP_SAMPLES))
            break;

        lp->peak = peakOf(lp->in, AUDIO_LOOP_SAMPLES);
        writeOut(outId, lp->in, AUDIO_LOOP_SAMPLES);
    }
}

static void *sourceThread(void *arg)
{
    (void)arg;
    memprof_registerThread("audio loop");

    const streamId outId = audioStream_start(lp->outPath, lp->out, OUT_SAMPLES,
                                             OUT_RATE,
                                             STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    trace_event("loop src out %d", (int)outId);
    if (outId >= 0) {
        outputStream_sync(outId, false);
        runSource(outId);
        // Let the last blocks play out
        audioStream_stop(outId);
    }

    lp->running = false;
    return NULL;
}

static void *loopThread(void *arg)
{
    struct dcBlock dc;
    struct decimatorState dec;
    streamId outId = -1;

    (void)arg;
    memprof_registerThread("audio loop");

    const streamId inId = audioStream_start(lp->inPath, lp->in, IN_SAMPLES,
                                            LOOP_RATE * CONFIG_MIC_OVERSAMPLE,
                                            STREAM_INPUT | BUF_CIRC_DOUBLE);
    trace_event("loop in p%d s%d", (int)lp->inPath, (int)inId);
    if (inId < 0)
        goto exit;

    if (lp->out != NULL) {
        outId = audioStream_start(lp->outPath, lp->out, OUT_SAMPLES, OUT_RATE,
                                  STREAM_OUTPUT | BUF_CIRC_DOUBLE);
        trace_event("loop out p%d s%d", (int)lp->outPath, (int)outId);
        if (outId < 0)
            goto stopInput;
        // Fill the idle half from the start, as the Codec2 decoder does
        outputStream_sync(outId, false);
    }

    dsp_resetState(dc);
    dsp_resetState(dec);

    while (!lp->stop && pathsOpen()) {
        trace_alive(TRACE_AUDIO);
        dataBlock_t audio = inputStream_getData(inId);
        if ((audio.data == NULL) || (audio.len == 0)) {
            trace_event("loop: no input data");
            break;
        }

        const size_t count = filter(&audio, &dc, &dec);
        if (count != AUDIO_LOOP_SAMPLES)
            continue;

        lp->peak = peakOf(audio.data, count);
        if (lp->tap != NULL)
            lp->tap(audio.data, count);
        if (outId >= 0)
            writeOut(outId, audio.data, count);
    }

    trace_event("loop end stop%u open%u", lp->stop, pathsOpen());
    if (outId >= 0)
        audioStream_terminate(outId);
stopInput:
    audioStream_terminate(inId);
exit:
    lp->running = false;
    return NULL;
}

/*
 * Allocate the loop and start its thread.
 */
static int startThread(const pathId in, const pathId out,
                       const audioLoopTap tap, const audioLoopSource source)
{
    pthread_attr_t attr;

    if (lp != NULL)
        return -EBUSY;

    lp = calloc(1, sizeof(*lp));
    if (lp == NULL)
        return -ENOMEM;

    if (out >= 0) {
        lp->out = calloc(OUT_SAMPLES, sizeof(stream_sample_t));
        if (lp->out == NULL) {
            free(lp);
            lp = NULL;
            return -ENOMEM;
        }
    }

    lp->tap = tap;
    lp->source = source;
    lp->inPath = in;
    lp->outPath = out;
    lp->running = true;

    pthread_attr_init(&attr);
#ifdef _MIOSIX
    struct sched_param param;
    pthread_attr_setstacksize(&attr, AUDIO_LOOP_THREAD_STKSIZE);
    // As the Codec2 encoder: a block late is a block lost
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&attr, &param);
#endif

    void *(*fn)(void *) = (in >= 0) ? loopThread : sourceThread;
    if (pthread_create(&lp->thread, &attr, fn, NULL) != 0) {
        free(lp->out);
        free(lp);
        lp = NULL;
        return -ENOMEM;
    }

    return 0;
}

int audioLoop_start(const pathId in, const pathId out, audioLoopTap tap)
{
    return startThread(in, out, tap, NULL);
}

int audioLoop_startSource(const pathId out, audioLoopSource source)
{
    return startThread(-1, out, NULL, source);
}

void audioLoop_stop(void)
{
    if (lp == NULL)
        return;

    lp->stop = true;
    pthread_join(lp->thread, NULL);
    free(lp->out);
    free(lp);
    lp = NULL;
}

bool audioLoop_running(void)
{
    return (lp != NULL) && lp->running;
}

uint16_t audioLoop_peak(void)
{
    return (lp != NULL) ? lp->peak : 0;
}
