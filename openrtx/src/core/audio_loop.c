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
#ifdef CONFIG_MIC_COMP
#include "core/mic_comp.h"
#include "core/state.h"
#endif

// The filtering of the Codec2 encoder, core/audio_codec.c
#ifndef CONFIG_MIC_GAIN
#define CONFIG_MIC_GAIN 1
#endif
#ifndef CONFIG_MIC_OVERSAMPLE
#define CONFIG_MIC_OVERSAMPLE 1
#endif


/**
 * The loop, on the heap while it runs.
 */
struct loop {
    pthread_t thread;               ///< The loop thread.
    audioLoopTap tap;               ///< Block consumer, or NULL.
    audioLoopSource source;         ///< Block producer, without input.
    stream_sample_t *out;           ///< Double-buffered output, or NULL.
    struct audioDecimator *dec;     ///< Input stream to loop rate.
    int16_t *src;                   ///< Block of the source, duplex.
    size_t block;                   ///< Samples of a block.
    size_t inSamples;               ///< Samples of both input halves.
    size_t outSamples;              ///< Samples of both output halves.
    uint32_t rate;                  ///< Loop rate, Hz.
    uint32_t inRate;                ///< Input stream rate, Hz.
    pathId inPath;                  ///< Input path, negative for none.
    pathId outPath;                 ///< Output path, negative for none.
    pathId wantOut;                 ///< Output asked for, duplex.
    int16_t last;                   ///< Last sample written out.
    uint8_t steps;                  ///< Output samples per loop sample.
    bool duplex;                    ///< The output comes and goes.
    bool received;                  ///< The input is the receiver.
#ifdef CONFIG_MIC_COMP
    bool voice;                     ///< The microphone goes on the air.
    struct micComp comp;            ///< Compressor of it.
#endif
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
static audioLoopTap listener;  ///< Second consumer of received audio.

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

/*
 * The speaker takes the rate every decoder feeds it, the transmitter the
 * rate of the PWM.
 */
static uint32_t outputHz(const pathId out)
{
    return (audioPath_getInfo(out).sink == SINK_SPK) ? AUDIO_SPK_HZ :
                                                       AUDIO_OUT_HZ;
}

/*
 * Both halves of the output stream of a rate: 20 ms each.
 */
static size_t outputSamples(const uint32_t hz)
{
    return (hz / 1000) * AUDIO_BLOCK_MS * 2;
}

/*
 * Start the output stream on lp->outPath, its buffer allocated if it is
 * not yet; blocks of blockHz samples are raised to the output rate.
 */
static streamId openOutput(const uint32_t blockHz)
{
    const uint32_t hz = outputHz(lp->outPath);
    const size_t samples = outputSamples(hz);

    // A duplex output of another rate than the last one
    if ((lp->out != NULL) && (samples != lp->outSamples)) {
        free(lp->out);
        lp->out = NULL;
    }

    lp->outSamples = samples;
    lp->steps = (uint8_t)(hz / blockHz);
    if (lp->out == NULL)
        lp->out = calloc(samples, sizeof(stream_sample_t));
    if (lp->out == NULL)
        return -1;

    const streamId id = audioStream_start(lp->outPath, lp->out, samples, hz,
                                          STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    trace_event("loop out p%d s%d", (int)lp->outPath, (int)id);
    // Fill the idle half from the start, as the Codec2 decoder does
    if (id >= 0)
        outputStream_sync(id, false);

    return id;
}

/*
 * Duplex: follow the output asked for and the state of its path, and
 * write the source's block to it. Returns the output stream, negative
 * while there is none.
 */
static streamId duplexOut(streamId id)
{
    const pathId want = __atomic_load_n(&lp->wantOut, __ATOMIC_ACQUIRE);
    const bool open = (want >= 0) && (audioPath_getStatus(want) == PATH_OPEN);

    if ((id >= 0) && (!open || (want != lp->outPath))) {
        audioStream_terminate(id);
        id = -1;
    }
    if (!open)
        return -1;

    if (id < 0) {
        lp->outPath = want;
        id = openOutput(AUDIO_RATE_HZ_8K);
        if (id < 0)
            return -1;
    }

    lp->source(lp->src, AUDIO_LOOP_SAMPLES);
    writeOut(id, lp->src, AUDIO_LOOP_SAMPLES);
    return id;
}

/*
 * The loop goes on while its paths are open; a duplex loop's output may
 * close and open again.
 */
static bool pathsOpen(void)
{
    if ((lp->inPath >= 0) && (audioPath_getStatus(lp->inPath) != PATH_OPEN))
        return false;
    if (lp->duplex)
        return true;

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

    const streamId outId = openOutput(lp->rate);
    if (outId >= 0) {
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

    if (!lp->duplex && (lp->outPath >= 0)) {
        outId = openOutput(lp->rate);
        if (outId < 0)
            goto stopInput;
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

        const audioLoopTap ear = __atomic_load_n(&listener, __ATOMIC_ACQUIRE);
        if (lp->received && (ear != NULL))
            ear(audio.data, count);

#ifdef CONFIG_MIC_COMP
        if (lp->voice)
            micComp_apply(&lp->comp, state.settings.micComp, audio.data, count);
#endif

        if (lp->duplex)
            outId = duplexOut(outId);
        else if (outId >= 0)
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
 * Stop the thread and free the loop, under lock.
 */
static void stopThread(void)
{
    lp->stop = true;
    pthread_join(lp->thread, NULL);
    release();
    held = false;
}

static bool givesWay(const enum audioLoopUser who)
{
    return (who == AUDIO_LOOP_FM_RX) || (who == AUDIO_LOOP_MIC_VOX)
        || (who == AUDIO_LOOP_FM_FILTER);
}

/*
 * Allocate the loop and start its thread.
 */
static int startThread(const pathId in, const pathId out, const uint32_t rate,
                       const audioLoopTap tap, const audioLoopSource source,
                       const bool duplex)
{
    pthread_attr_t attr;

    if (held && givesWay(user))
        stopThread();
    if (held)
        return -EBUSY;
    if (!audioRate_supported(rate))
        return -EINVAL;

    const size_t block = audioRate_block(rate);
    const uint32_t inRate = audioRate_inputHz(rate, CONFIG_MIC_OVERSAMPLE);
    // Both halves of the input stream; the source's block is one half
    size_t inSamples = (in >= 0) ? ((inRate / 1000) * AUDIO_BLOCK_MS * 2)
                                 : block;
    // The output is raised by a whole factor: never below the block rate
    const uint32_t blockHz = duplex ? AUDIO_RATE_HZ_8K : rate;
    if ((out >= 0) && ((outputHz(out) % blockHz) != 0))
        return -EINVAL;
    const size_t srcSamples = duplex ? AUDIO_LOOP_SAMPLES : 0;

    lp = calloc(1, sizeof(*lp)
                       + ((inSamples + srcSamples) * sizeof(stream_sample_t)));
    if (lp == NULL)
        return -ENOMEM;

    lp->src = duplex ? (lp->in + inSamples) : NULL;
    lp->duplex = duplex;
    lp->wantOut = -1;
    lp->block = block;
    lp->inSamples = inSamples;
    lp->rate = rate;
    lp->inRate = inRate;
    if (in >= 0) {
        lp->dec = audioDecimator_create(rate, CONFIG_MIC_OVERSAMPLE);
        if (lp->dec == NULL) {
            release();
            return -ENOMEM;
        }
    }

    if (out >= 0) {
        lp->outSamples = outputSamples(outputHz(out));
        lp->out = calloc(lp->outSamples, sizeof(stream_sample_t));
        if (lp->out == NULL) {
            release();
            return -ENOMEM;
        }
    }

    lp->tap = tap;
    lp->source = source;
    lp->inPath = in;
    lp->received = (in >= 0)
                && (audioPath_getInfo(in).source == SOURCE_RTX);
    lp->outPath = out;
#ifdef CONFIG_MIC_COMP
    lp->voice = (in >= 0) && (out >= 0)
             && (audioPath_getInfo(in).source == SOURCE_MIC)
             && (audioPath_getInfo(out).sink == SINK_RTX);
    micComp_reset(&lp->comp);
#endif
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
    const int ret = startThread(in, out, rate, tap, NULL, false);
    if (ret == 0)
        user = who;
    pthread_mutex_unlock(&lock);

    return ret;
}

int audioLoop_startSource(const enum audioLoopUser who, const pathId out,
                          const uint32_t rate, audioLoopSource source)
{
    pthread_mutex_lock(&lock);
    const int ret = startThread(-1, out, rate, NULL, source, false);
    if (ret == 0)
        user = who;
    pthread_mutex_unlock(&lock);

    return ret;
}

int audioLoop_startDuplex(const enum audioLoopUser who, const pathId in,
                          const uint32_t rate, audioLoopTap tap,
                          audioLoopSource source)
{
    pthread_mutex_lock(&lock);
    const int ret = startThread(in, -1, rate, tap, source, true);
    if (ret == 0)
        user = who;
    pthread_mutex_unlock(&lock);

    return ret;
}

void audioLoop_setOutput(const enum audioLoopUser who, const pathId out)
{
    pthread_mutex_lock(&lock);
    if (held && (user == who) && lp->duplex)
        __atomic_store_n(&lp->wantOut, out, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&lock);
}

void audioLoop_stop(const enum audioLoopUser who)
{
    pthread_mutex_lock(&lock);
    if (held && (user == who))
        stopThread();
    pthread_mutex_unlock(&lock);
}

void audioLoop_yield(void)
{
    pthread_mutex_lock(&lock);
    if (held && givesWay(user))
        stopThread();
    pthread_mutex_unlock(&lock);
}

bool audioLoop_running(const enum audioLoopUser who)
{
    return held && (user == who) && running;
}

bool audioLoop_busy(void)
{
    return held && !givesWay(user);
}

void audioLoop_setListener(audioLoopTap fn)
{
    __atomic_store_n(&listener, fn, __ATOMIC_RELEASE);
}

uint16_t audioLoop_peak(void)
{
    return running ? peak : 0;
}
