/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include "core/audio_loop.h"
#include "core/audio_rate.h"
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

/// Output samples of both halves: 20 ms at 48 kHz, whatever the loop rate.
#define OUT_SAMPLES ((AUDIO_OUT_HZ / 1000) * AUDIO_BLOCK_MS * 2)

/**
 * The loop, on the heap while it runs.
 */
struct loop {
    pthread_t thread;               ///< The loop thread.
    audioLoopTap tap;               ///< Block consumer, or NULL.
    audioLoopSource source;         ///< Block producer, without input.
    stream_sample_t *out;           ///< Double-buffered output, or NULL.
    struct audioDecimator *dec;     ///< Input stream to loop rate.
    size_t block;                   ///< Samples of a block.
    size_t inSamples;               ///< Samples of both input halves.
    uint32_t rate;                  ///< Loop rate, Hz.
    uint32_t inRate;                ///< Input stream rate, Hz.
    pathId inPath;                  ///< Input path, negative for none.
    pathId outPath;                 ///< Output path, negative for none.
    int16_t last;                   ///< Last sample written out.
    uint8_t steps;                  ///< Output samples per loop sample.
    bool stop;                      ///< Stop asked.
    stream_sample_t in[];           ///< Double-buffered input stream.
};

/*
 * lp, user and held change under lock, in start and stop, which several
 * threads call. The loop thread does not take it, so a stop may wait for
 * the thread while holding it. running and peak are read without it.
 */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct loop *lp;
static enum audioLoopUser user; ///< Holder of lp, when held.
static bool held;               ///< lp is allocated.
static bool running;           ///< The loop thread is alive.
static uint16_t peak;          ///< Loudest sample of the last block.

/*
 * Filter a block in place as the Codec2 encoder does; returns the samples
 * kept after decimation.
 */
static size_t filter(dataBlock_t *audio, struct dcBlock *dc)
{
    size_t out = 0;

    for (size_t i = 0; i < audio->len; i++) {
        int16_t sample = audio->data[i];
        if (!audioDecimator_step(lp->dec, &sample))
            continue;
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
 * A block to the output, raised to 48 kHz by straight lines between the
 * samples, so the PWM carries no images of the voice band.
 */
static void writeOut(const streamId id, const int16_t *samples,
                     const size_t count)
{
    stream_sample_t *buf = outputStream_getIdleBuffer(id);
    if (buf == NULL)
        return;

    lp->last = audioRate_interpolate(lp->last, samples, count, lp->steps, buf);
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
        if (!lp->source(lp->in, lp->block))
            break;

        peak = peakOf(lp->in, lp->block);
        writeOut(outId, lp->in, lp->block);
    }
}

static void *sourceThread(void *arg)
{
    (void)arg;
    memprof_registerThread("audio loop");

    const streamId outId = audioStream_start(lp->outPath, lp->out, OUT_SAMPLES,
                                             AUDIO_OUT_HZ,
                                             STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    trace_event("loop src out %d", (int)outId);
    if (outId >= 0) {
        outputStream_sync(outId, false);
        runSource(outId);
        // Let the last blocks play out
        audioStream_stop(outId);
    }

    running = false;
    memprof_finishThread();
    return NULL;
}

static void *loopThread(void *arg)
{
    struct dcBlock dc;
    streamId outId = -1;

    (void)arg;
    memprof_registerThread("audio loop");

    const streamId inId = audioStream_start(lp->inPath, lp->in, lp->inSamples,
                                            lp->inRate,
                                            STREAM_INPUT | BUF_CIRC_DOUBLE);
    trace_event("loop in p%d s%d", (int)lp->inPath, (int)inId);
    if (inId < 0)
        goto exit;

    if (lp->out != NULL) {
        outId = audioStream_start(lp->outPath, lp->out, OUT_SAMPLES, AUDIO_OUT_HZ,
                                  STREAM_OUTPUT | BUF_CIRC_DOUBLE);
        trace_event("loop out p%d s%d", (int)lp->outPath, (int)outId);
        if (outId < 0)
            goto stopInput;
        // Fill the idle half from the start, as the Codec2 decoder does
        outputStream_sync(outId, false);
    }

    dsp_resetState(dc);

    while (!lp->stop && pathsOpen()) {
        trace_alive(TRACE_AUDIO);
        dataBlock_t audio = inputStream_getData(inId);
        if ((audio.data == NULL) || (audio.len == 0)) {
            trace_event("loop: no input data");
            break;
        }

        const size_t count = filter(&audio, &dc);
        if (count != lp->block)
            continue;

        peak = peakOf(audio.data, count);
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
    running = false;
    memprof_finishThread();
    return NULL;
}

/*
 * Free the loop: its buffers and the decimator.
 */
static void release(void)
{
    audioDecimator_destroy(lp->dec);
    free(lp->out);
    free(lp);
    lp = NULL;
}

/*
 * Allocate the loop and start its thread.
 */
static int startThread(const pathId in, const pathId out, const uint32_t rate,
                       const audioLoopTap tap, const audioLoopSource source)
{
    pthread_attr_t attr;

    if (held)
        return -EBUSY;
    if (!audioRate_supported(rate))
        return -EINVAL;

    const size_t block = audioRate_block(rate);
    const uint32_t inRate = audioRate_inputHz(rate, CONFIG_MIC_OVERSAMPLE);
    // Both halves of the input stream; the source's block is one half
    size_t inSamples = (in >= 0) ? ((inRate / 1000) * AUDIO_BLOCK_MS * 2)
                                 : block;

    lp = calloc(1, sizeof(*lp) + (inSamples * sizeof(stream_sample_t)));
    if (lp == NULL)
        return -ENOMEM;

    lp->block = block;
    lp->inSamples = inSamples;
    lp->rate = rate;
    lp->inRate = inRate;
    lp->steps = (uint8_t)(AUDIO_OUT_HZ / rate);
    if (in >= 0) {
        lp->dec = audioDecimator_create(rate, CONFIG_MIC_OVERSAMPLE);
        if (lp->dec == NULL) {
            release();
            return -ENOMEM;
        }
    }

    if (out >= 0) {
        lp->out = calloc(OUT_SAMPLES, sizeof(stream_sample_t));
        if (lp->out == NULL) {
            release();
            return -ENOMEM;
        }
    }

    lp->tap = tap;
    lp->source = source;
    lp->inPath = in;
    lp->outPath = out;
    peak = 0;
    running = true;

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
        running = false;
        release();
        return -ENOMEM;
    }

    held = true;
    return 0;
}

int audioLoop_start(const enum audioLoopUser who, const pathId in,
                    const pathId out, const uint32_t rate, audioLoopTap tap)
{
    pthread_mutex_lock(&lock);
    const int ret = startThread(in, out, rate, tap, NULL);
    if (ret == 0)
        user = who;
    pthread_mutex_unlock(&lock);

    return ret;
}

int audioLoop_startSource(const enum audioLoopUser who, const pathId out,
                          const uint32_t rate, audioLoopSource source)
{
    pthread_mutex_lock(&lock);
    const int ret = startThread(-1, out, rate, NULL, source);
    if (ret == 0)
        user = who;
    pthread_mutex_unlock(&lock);

    return ret;
}

void audioLoop_stop(const enum audioLoopUser who)
{
    pthread_mutex_lock(&lock);
    if (held && (user == who)) {
        lp->stop = true;
        pthread_join(lp->thread, NULL);
        release();
        held = false;
    }
    pthread_mutex_unlock(&lock);
}

bool audioLoop_running(const enum audioLoopUser who)
{
    return held && (user == who) && running;
}

bool audioLoop_busy(void)
{
    return held;
}

uint16_t audioLoop_peak(void)
{
    return running ? peak : 0;
}
