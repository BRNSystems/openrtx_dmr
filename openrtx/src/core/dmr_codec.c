/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/audio_stream.h"
#include "core/memory_profiling.h"
#include "core/dmr_codec.h"
#include "core/rx_filter.h"
#include "core/trace.h"
#include "core/hostlink.h"
#include "core/threads.h"
#include "core/dsp.h"
#include "core/utils.h"
#include "core/state.h"
#include "core/voice_level.h"
#include "interfaces/delays.h"
#include "hwconfig.h"
#ifdef CONFIG_MIC_COMP
#include "core/mic_comp.h"
#endif
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifdef ENABLE_STDIO
#include <stdio.h>
#endif

#define QUEUE_FRAMES 24
#define PREBUFFER_FRAMES 6  // Two 3-frame DMR bursts, before playing
#define DRAIN_TIMEOUT_MS 80 // No new frame for this long: play what is left
#define DMA_BUF_SAMPLES (VOCODER_FRAME_SAMPLES * 2) // Double-buffered DMA

#if VOCODER_FRAME_SAMPLES != HOSTLINK_AUDIO_SAMPLES
#error The host link audio frames must be vocoder frames
#endif

#ifndef CONFIG_MIC_GAIN
#define CONFIG_MIC_GAIN 1
#endif

#ifndef CONFIG_MIC_OVERSAMPLE
#define CONFIG_MIC_OVERSAMPLE 1
#endif

static const struct vocoder_ops *vocoder;
static pathId audioPath;
static bool running;
static bool started; // Thread created and not yet joined
static bool reqStop;
static const struct codecPipe *codecPipe; // Pipe running, or NULL
static pthread_t codecThread;
static pthread_mutex_t queueMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t controlMutex = PTHREAD_MUTEX_INITIALIZER;

static uint8_t queue[QUEUE_FRAMES][DMR_VOICE_FRAME_BYTES];
static size_t readPos;
static size_t writePos;
static size_t numFrames;
static long long lastPush; // Time of the last queued frame

/*
 * Playback counters, debug builds only: printed when a decode session ends.
 */
#ifdef ENABLE_STDIO
struct decodeStats {
    uint32_t decoded;   ///< Frames decoded and played.
    uint32_t underruns; ///< Playing, then the queue ran dry.
    uint32_t dropped;   ///< Oldest frames dropped, queue full.
    uint32_t lateSync;  ///< DAC syncs that missed the sync point.
    long long startMs;  ///< Decode session start.
    long long firstMs;  ///< First frame played, -1 if none.
};

static struct decodeStats decStats;
#define DEC_STAT_INC(field) (decStats.field++)
#else
#define DEC_STAT_INC(field) \
    do {                    \
    } while (0)
#endif

static void queuePush(const uint8_t *frame)
{
    pthread_mutex_lock(&queueMutex);

    // Queue full: drop the oldest frame
    if (numFrames >= QUEUE_FRAMES) {
        readPos = (readPos + 1) % QUEUE_FRAMES;
        numFrames -= 1;
        DEC_STAT_INC(dropped);
    }

    memcpy(queue[writePos], frame, DMR_VOICE_FRAME_BYTES);
    writePos = (writePos + 1) % QUEUE_FRAMES;
    numFrames += 1;
    lastPush = getTick();

    pthread_mutex_unlock(&queueMutex);
}

static bool queuePop(uint8_t *frame)
{
    bool ret = false;

    pthread_mutex_lock(&queueMutex);

    if (numFrames > 0) {
        memcpy(frame, queue[readPos], DMR_VOICE_FRAME_BYTES);
        readPos = (readPos + 1) % QUEUE_FRAMES;
        numFrames -= 1;
        ret = true;
    }

    pthread_mutex_unlock(&queueMutex);
    return ret;
}

static void *encodeFunc(void *arg)
{
    memprof_registerThread("ambe enc");
    (void)arg;
    struct dcBlock dcBlock;
    struct decimatorState decimator;
    uint8_t frame[DMR_VOICE_FRAME_BYTES];
    streamId iStream;

    /*
     * Fresh vocoder state for each call and each transmission, as OpenGD77.
     * Here, not in startThread(): creating a Codec2 state takes kilobytes of
     * stack, far more than the rtx thread has.
     */
    vocoder->reset();
    uint32_t frames = 0;
    uint32_t busy = 0;

    stream_sample_t *adcBuf = malloc(DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE
                                     * sizeof(stream_sample_t));
    if (adcBuf == NULL)
        goto exit;

    iStream = audioStream_start(audioPath, adcBuf,
                                DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE,
                                8000 * CONFIG_MIC_OVERSAMPLE,
                                STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (iStream < 0)
        goto exit;

    dsp_resetState(dcBlock);
    dsp_resetState(decimator);
#ifdef CONFIG_MIC_COMP
    struct micComp comp;
    micComp_reset(&comp);
#endif

    while (reqStop == false) {
        if (audioPath_getStatus(audioPath) != PATH_OPEN)
            break;

        dataBlock_t audio = inputStream_getData(iStream);
        if ((audio.data == NULL) || (audio.len == 0))
            break;

        // Same conditioning as the Codec2 encoder: decimate, remove DC, gain
        size_t outIdx = 0;
        for (size_t i = 0; i < audio.len; i++) {
            int16_t sample = audio.data[i];

#if CONFIG_MIC_OVERSAMPLE > 1
            if (!dsp_decimator(&decimator, &sample, CONFIG_MIC_OVERSAMPLE))
                continue;
#endif

            sample = dsp_dcBlockFilter(&dcBlock, sample);
            audio.data[outIdx++] = s16_mulSat(sample, CONFIG_MIC_GAIN);
        }

#ifdef CONFIG_MIC_COMP
        micComp_apply(&comp, state.settings.micComp, audio.data, outIdx);
#endif

        // The PC holds the PTT: its audio, or silence, not the microphone
        if (hostlink_ptt() && (hostlink_takeAudio(audio.data) == false))
            memset(audio.data, 0x00, VOCODER_FRAME_SAMPLES * sizeof(int16_t));

        const long long start = getTick();
        vocoder->encode(audio.data, frame);
        busy += getTick() - start;
        frames++;
        queuePush(frame);
    }

    // Of 20 ms a frame; with what took the CPU meanwhile
    trace_event("dmr enc %lu f %lu ms", (unsigned long)frames,
                (unsigned long)busy);
    audioStream_terminate(iStream);

exit:
    free(adcBuf);
    running = false;
    memprof_finishThread();
    return NULL;
}

static void *decodeFunc(void *arg)
{
    memprof_registerThread("ambe dec");
    (void)arg;
    int16_t audioBuf[DMA_BUF_SAMPLES];
    uint8_t frame[DMR_VOICE_FRAME_BYTES];
    streamId oStream;

    vocoder->reset(); // On this thread, as in encodeFunc()

    memset(audioBuf, 0x00, sizeof(audioBuf));
    oStream = audioStream_start(audioPath, audioBuf, DMA_BUF_SAMPLES, 8000,
                                STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (oStream < 0) {
        running = false;
        memprof_finishThread();
        return NULL;
    }

    struct voiceLevel level;
    voiceLevel_reset(&level);
    struct rxFilter *filter = rxFilter_create(audioPath, false);
    outputStream_sync(oStream, false);

    /*
     * Frames arrive in bursts of three every 60 ms: play only with a few
     * frames queued, and go back to buffering when the queue runs dry, rather
     * than playing a hole every time a burst is a little late.
     */
    bool playing = false;

#ifdef ENABLE_STDIO
    memset(&decStats, 0x00, sizeof(decStats));
    decStats.startMs = getTick();
    decStats.firstMs = -1;
#endif

    while (reqStop == false) {
        if (audioPath_getStatus(audioPath) != PATH_OPEN)
            break;

        stream_sample_t *buf = outputStream_getIdleBuffer(oStream);
        if (buf == NULL)
            break;

        // Also play the tail of a call, which may not fill the buffer
        bool tail = (numFrames > 0)
                 && ((getTick() - lastPush) > DRAIN_TIMEOUT_MS);
        if ((playing == false) && ((numFrames >= PREBUFFER_FRAMES) || tail))
            playing = true;

        if (playing && queuePop(frame)) {
            vocoder->decode(frame, buf);
            hostlink_audioRx(buf);
            voiceLevel_apply(&level, state.settings.dmrVoiceLevel, buf,
                             VOCODER_FRAME_SAMPLES);
            rxFilter_process(filter, buf, VOCODER_FRAME_SAMPLES);
            DEC_STAT_INC(decoded);
#ifdef ENABLE_STDIO
            if (decStats.firstMs < 0)
                decStats.firstMs = getTick();
#endif
        } else {
            if (playing)
                DEC_STAT_INC(underruns);
            playing = false;
            memset(buf, 0x00, VOCODER_FRAME_SAMPLES * sizeof(stream_sample_t));
        }

        if (outputStream_sync(oStream, true) == false)
            DEC_STAT_INC(lateSync);
    }

    audioStream_stop(oStream);
    rxFilter_destroy(filter);

#ifdef ENABLE_STDIO
    long long firstAfter = (decStats.firstMs < 0)
                               ? -1
                               : (decStats.firstMs - decStats.startMs);
    printf("dmr dec: %lu frames, first after %lld ms | underruns %lu "
           "dropped %lu late sync %lu\r\n",
           decStats.decoded, firstAfter, decStats.underruns,
           decStats.dropped, decStats.lateSync);
#endif

    running = false;
    memprof_finishThread();
    return NULL;
}

static void convertFrame(void *codec, void *in, void *out)
{
    const struct vocoder_ops *ops = codec;

    if (codecPipe->decode)
        ops->decode(in, out);
    else
        ops->encode(in, out);
}

static void *pipeFunc(void *arg)
{
    (void)arg;
    memprof_registerThread("ambe pipe");

    vocoder->reset(); // On this thread, as in encodeFunc()
    codecPipe_run(codecPipe, convertFrame, (void *)vocoder, &reqStop);

    memprof_finishThread();
    return NULL;
}

/*
 * With controlMutex held: only one thread may join the codec's.
 */
static void stopLocked(void)
{
    if (started == false)
        return;

    reqStop = true;
    pthread_join(codecThread, NULL);
    started = false;
    running = false;
    codecPipe = NULL;
}

/*
 * With controlMutex held.
 */
static int createThread(void *(*func)(void *))
{
    pthread_attr_t attr;
    struct sched_param param;

    readPos = 0;
    writePos = 0;
    numFrames = 0;
    reqStop = false;
    running = true;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, (vocoder->stackSize != 0) ?
                                         vocoder->stackSize :
                                         CODEC2_THREAD_STKSIZE);
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&attr, &param);

    if (pthread_create(&codecThread, &attr, func, NULL) != 0) {
        running = false;
        return -ENOMEM;
    }

    started = true;
    return 0;
}

static int startThread(const pathId path, void *(*func)(void *))
{
    if (audioPath_getStatus(path) != PATH_OPEN)
        return -EINVAL;

    pthread_mutex_lock(&controlMutex);
    stopLocked();
    audioPath = path;
    const int ret = createThread(func);
    pthread_mutex_unlock(&controlMutex);

    return ret;
}

int dmrCodec_init(const struct vocoder_ops *ops)
{
    int ret = ops->init();
    vocoder = (ret == 0) ? ops : NULL;

    return ret;
}

void dmrCodec_terminate(void)
{
    // Also called after a failed init
    if (vocoder == NULL)
        return;

    dmrCodec_stop();
    vocoder->terminate();
    vocoder = NULL;
}

int dmrCodec_startEncode(const pathId path)
{
    return startThread(path, encodeFunc);
}

int dmrCodec_startDecode(const pathId path)
{
    return startThread(path, decodeFunc);
}

int dmrCodec_startPipe(const struct codecPipe *pipe)
{
    if (vocoder == NULL)
        return -EPERM;

    pthread_mutex_lock(&controlMutex);
    stopLocked();
    codecPipe = pipe;
    const int ret = createThread(pipeFunc);
    if (ret < 0)
        codecPipe = NULL;
    pthread_mutex_unlock(&controlMutex);

    return ret;
}

void dmrCodec_stopPipe(void)
{
    pthread_mutex_lock(&controlMutex);
    if (codecPipe != NULL)
        stopLocked();
    pthread_mutex_unlock(&controlMutex);
}

void dmrCodec_stop(void)
{
    pthread_mutex_lock(&controlMutex);
    stopLocked();
    pthread_mutex_unlock(&controlMutex);
}

bool dmrCodec_running(void)
{
    return running;
}

size_t dmrCodec_queued(void)
{
    return numFrames;
}

int dmrCodec_popFrame(uint8_t *frame)
{
    if (running == false)
        return -EPERM;

    return queuePop(frame) ? 0 : -EAGAIN;
}

int dmrCodec_pushFrame(const uint8_t *frame)
{
    if (running == false)
        return -EPERM;

    queuePush(frame);
    return 0;
}
