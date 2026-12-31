/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/audio_stream.h"
#include "core/memory_profiling.h"
#include "core/audio_codec.h"
#include "core/codec2_state.h"
#include "core/rx_filter.h"
#ifdef CONFIG_HOSTLINK
#include "core/hostlink.h"
#endif
#include "core/trace.h"
#include "interfaces/delays.h"
#include <pthread.h>
#include "core/threads.h"
// codec2 system library has a weird include prefix
#if defined(PLATFORM_LINUX)
#include <codec2/codec2.h>
#else
#include "codec2.h"
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "core/dsp.h"
#include "core/utils.h"
#include "hwconfig.h"
#ifdef CONFIG_MIC_COMP
#include "core/mic_comp.h"
#include "core/state.h"
#endif

#define BUF_SIZE 4
#define CODEC2_FRAME_SAMPLES 160 /* Samples per codec2 3200-mode frame */
#define DMA_BUF_SAMPLES (CODEC2_FRAME_SAMPLES * 2) /* Double-buffered DMA */

#ifndef CONFIG_MIC_GAIN
#define CONFIG_MIC_GAIN 1
#endif

/*
 * A wait for input above this is traced: a frame is 20 ms of audio, so the
 * input stream stalled.
 */
#define INPUT_GAP_TRACE_MS 100

#ifndef CONFIG_MIC_OVERSAMPLE
#define CONFIG_MIC_OVERSAMPLE 1
#endif

static pathId audioPath;
static codecFrameTap encodeTap; ///< Frames of the encoder, else queued.
static const struct codecPipe *codecPipe; ///< Pipe running, or NULL.

static uint8_t initCnt = 0;
static bool running;

static bool reqStop;
static pthread_t codecThread;
static pthread_attr_t codecAttr;
static pthread_mutex_t data_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t init_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wakeup_cond = PTHREAD_COND_INITIALIZER;

static uint8_t readPos;
static uint8_t writePos;
static uint8_t numElements;
static uint64_t dataBuffer[BUF_SIZE];

static void *encodeFunc(void *arg);
static void *decodeFunc(void *arg);
static void *pipeFunc(void *arg);
static bool createThread(void *(*func)(void *));
static bool startThread(const pathId path, void *(*func)(void *),
                        codecFrameTap tap);
static void stopThread();

void codec_init()
{
    pthread_mutex_lock(&init_mutex);
    initCnt += 1;
    pthread_mutex_unlock(&init_mutex);

    if (initCnt > 0)
        return;

    running = false;
    readPos = 0;
    writePos = 0;
    numElements = 0;
}

void codec_terminate()
{
    pthread_mutex_lock(&init_mutex);
    initCnt -= 1;
    if ((initCnt == 0) && running)
        stopThread();
    pthread_mutex_unlock(&init_mutex);
}

bool codec_startEncode(const pathId path)
{
    return startThread(path, encodeFunc, NULL);
}

bool codec_startEncodeTap(const pathId path, codecFrameTap tap)
{
    return startThread(path, encodeFunc, tap);
}

bool codec_startDecode(const pathId path)
{
    return startThread(path, decodeFunc, NULL);
}

bool codec_startPipe(const struct codecPipe *pipe)
{
    pthread_mutex_lock(&init_mutex);
    if (running)
        stopThread();

    running = true;
    codecPipe = pipe;
    audioPath = -1;
    pthread_mutex_unlock(&init_mutex);

    if (createThread(pipeFunc))
        return true;

    codecPipe = NULL;
    return false;
}

void codec_stopPipe()
{
    pthread_mutex_lock(&init_mutex);
    if (codecPipe != NULL)
        stopThread();
    pthread_mutex_unlock(&init_mutex);
}

void codec_stop(const pathId path)
{
    // Not twice from two threads: it joins the codec's
    pthread_mutex_lock(&init_mutex);
    if (running && (codecPipe == NULL) && (audioPath == path))
        stopThread();
    pthread_mutex_unlock(&init_mutex);
}

bool codec_running()
{
    return running;
}

bool codec_queueEmpty(const pathId path)
{
    if ((running == false) || (audioPath != path))
        return true;

    return numElements == 0;
}

int codec_popFrame(uint8_t *frame, const bool blocking)
{
    // A pipe queues nothing: a blocking call would never return
    if ((running == false) || (codecPipe != NULL))
        return -EPERM;

    uint64_t element;

    // No data available and non-blocking call: just return false.
    if ((numElements == 0) && (blocking == false))
        return -EAGAIN;

    // Blocking call: wait until some data is pushed
    pthread_mutex_lock(&data_mutex);
    while (numElements == 0) {
        pthread_cond_wait(&wakeup_cond, &data_mutex);
    }

    element = dataBuffer[readPos];
    readPos = (readPos + 1) % BUF_SIZE;
    numElements -= 1;
    pthread_mutex_unlock(&data_mutex);

    // Do memcpy after mutex unlock to reduce execution time spent inside the
    // critical section
    memcpy(frame, &element, 8);

    return 0;
}

int codec_pushFrame(const uint8_t *frame, const bool blocking)
{
    if ((running == false) || (codecPipe != NULL))
        return -EPERM;

    // Copy data to a temporary variable before mutex lock to reduce execution
    // time spent inside the critical section
    uint64_t element;
    memcpy(&element, frame, 8);

    // No space available and non-blocking call: return
    if ((numElements >= BUF_SIZE) && (blocking == false))
        return -EAGAIN;

    // Blocking call: wait until there is some free space
    pthread_mutex_lock(&data_mutex);
    while (numElements >= BUF_SIZE) {
        pthread_cond_wait(&wakeup_cond, &data_mutex);
    }

    // There is free space, push data into the queue
    dataBuffer[writePos] = element;
    writePos = (writePos + 1) % BUF_SIZE;
    numElements += 1;

    pthread_mutex_unlock(&data_mutex);
    return 0;
}

static void *encodeFunc(void *arg)
{
    memprof_registerThread("c2 enc");
    streamId iStream;
    pathId iPath = *((pathId *)arg);
    struct CODEC2 *codec2;
    struct dcBlock dcBlock;
    struct decimatorState decimator;

    // Allocate on the heap, as the stack isn't big enough for oversampling
    // above 2 or so.
    stream_sample_t *adcBuf = malloc(DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE
                                     * sizeof(stream_sample_t));
    if (adcBuf == NULL)
        goto exit;

    iStream = audioStream_start(iPath, adcBuf,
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
    codec2 = codec2State_create();
    if (codec2 == NULL) {
        trace_event("c2 enc: no memory");
        audioStream_terminate(iStream);
        goto exit;
    }

    trace_event("c2 enc in path %d stream %d", (int)iPath, (int)iStream);
    uint32_t frames = 0;

    while (reqStop == false) {
        // Invalid audio path, quit
        if (audioPath_getStatus(iPath) != PATH_OPEN) {
            trace_event("c2 enc: path %d closed", (int)iPath);
            break;
        }

        const long long waitFrom = getTick();
        dataBlock_t audio = inputStream_getData(iStream);
        if (audio.data == NULL || audio.len == 0) {
            trace_event("c2 enc: no input");
            break;
        }

        const long long waited = getTick() - waitFrom;
        if (waited > INPUT_GAP_TRACE_MS)
            trace_event("c2 enc: waited %lu ms f%lu", (unsigned long)waited,
                        (unsigned long)frames);
        frames++;

        // Each inputStream_getData call returns exactly
        // CODEC2_FRAME_SAMPLES * CONFIG_MIC_OVERSAMPLE raw samples
        // (one half of the double-buffered DMA transfer).  Decimate
        // by averaging each group of CONFIG_MIC_OVERSAMPLE samples.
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
        // Not of a memo, which goes to a tap
        if (encodeTap == NULL)
            micComp_apply(&comp, state.settings.micComp, audio.data, outIdx);
#endif

#ifdef CONFIG_HOSTLINK
        // The PC holds the PTT: its audio, or silence, not the microphone.
        // A tap is the recorder's, which wants the microphone
        if ((encodeTap == NULL) && hostlink_ptt()
            && (hostlink_takeAudio(audio.data) == false))
            memset(audio.data, 0x00, CODEC2_FRAME_SAMPLES * sizeof(int16_t));
#endif

        // CODEC2 encodes 160 speech samples (20 ms), into 8 bytes: here we
        // write the new encoded data into a buffer of 16 bytes, writing the
        // first half and then the second one, sequentially.
        // Data ready flag is rised once all the 16 bytes contain new data.
        uint64_t frame = 0;
        codec2_encode(codec2, ((uint8_t *)&frame), audio.data);

        if (encodeTap != NULL) {
            encodeTap((const uint8_t *)&frame);
            continue;
        }

        pthread_mutex_lock(&data_mutex);

        // If buffer is full erase the oldest frame
        if (numElements >= BUF_SIZE) {
            readPos = (readPos + 1) % BUF_SIZE;
        }

        dataBuffer[writePos] = frame;
        writePos = (writePos + 1) % BUF_SIZE;

        if (numElements == 0)
            pthread_cond_signal(&wakeup_cond);

        if (numElements < BUF_SIZE)
            numElements += 1;

        pthread_mutex_unlock(&data_mutex);
    }

    trace_event("c2 enc out, %lu frames", (unsigned long)frames);
    audioStream_terminate(iStream);
    codec2_destroy(codec2);

exit:
    free(adcBuf);

    // In case thread terminates due to invalid path or stream error, detach it
    // to ensure that its memory gets freed by the OS.
    if (reqStop == false)
        pthread_detach(pthread_self());

    running = false;
    memprof_finishThread();
    return NULL;
}

static void *decodeFunc(void *arg)
{
    memprof_registerThread("c2 dec");
    streamId oStream;
    pathId oPath = *((pathId *)arg);
    int16_t audioBuf[DMA_BUF_SAMPLES];
    struct CODEC2 *codec2;

    // Open output stream
    memset(audioBuf, 0x00, DMA_BUF_SAMPLES * sizeof(stream_sample_t));
    oStream = audioStream_start(oPath, audioBuf, DMA_BUF_SAMPLES, 8000,
                                STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (oStream < 0) {
        pthread_detach(pthread_self());
        running = false;
        memprof_finishThread();
        return NULL;
    }

    codec2 = codec2State_create();
    if (codec2 == NULL) {
        trace_event("c2 dec: no memory");
        audioStream_terminate(oStream);
        pthread_detach(pthread_self());
        running = false;
        memprof_finishThread();
        return NULL;
    }

    struct rxFilter *filter = rxFilter_create(oPath, false);

    // Ensure that thread start is correctly synchronized with the output
    // stream to avoid having the decode function writing in a memory area
    // being read at the same time by the output stream system causing cracking
    // noises at speaker output. Behaviour observed on both Module17 and MD-UV380
    outputStream_sync(oStream, false);

    while (reqStop == false) {
        // Invalid path, quit
        if (audioPath_getStatus(oPath) != PATH_OPEN)
            break;

        // Try popping data from the queue
        uint64_t frame = 0;
        bool newData = false;

        pthread_mutex_lock(&data_mutex);

        if (numElements != 0) {
            frame = dataBuffer[readPos];
            readPos = (readPos + 1) % BUF_SIZE;
            if (numElements >= BUF_SIZE)
                pthread_cond_signal(&wakeup_cond);

            numElements -= 1;
            newData = true;
        }

        pthread_mutex_unlock(&data_mutex);

        stream_sample_t *audioBuf = outputStream_getIdleBuffer(oStream);
        if (audioBuf == NULL)
            break;

        if (newData) {
            codec2_decode(codec2, audioBuf, ((uint8_t *)&frame));

#ifdef PLATFORM_MD3x0
            // Bump up volume a little bit, as on MD3x0 is quite low
            for (size_t i = 0; i < CODEC2_FRAME_SAMPLES; i++)
                audioBuf[i] *= 2;
#endif
            rxFilter_process(filter, audioBuf, CODEC2_FRAME_SAMPLES);
        } else {
            memset(audioBuf, 0x00, CODEC2_FRAME_SAMPLES * sizeof(int16_t));
        }

        outputStream_sync(oStream, true);
    }

    audioStream_terminate(oStream);
    rxFilter_destroy(filter);
    codec2_destroy(codec2);

    // In case thread terminates due to invalid path or stream error, detach it
    // to ensure that its memory gets freed by the OS.
    if (reqStop == false)
        pthread_detach(pthread_self());

    running = false;
    memprof_finishThread();
    return NULL;
}

static void convertFrame(void *codec, void *in, void *out)
{
    if (codecPipe->decode)
        codec2_decode(codec, out, in);
    else
        codec2_encode(codec, out, in);
}

static void *pipeFunc(void *arg)
{
    (void)arg;
    memprof_registerThread("c2 pipe");

    // Without memory for it the user gets no frame, and gives up in time
    struct CODEC2 *codec2 = codec2State_create();
    if (codec2 != NULL) {
        codecPipe_run(codecPipe, convertFrame, codec2, &reqStop);
        codec2_destroy(codec2);
    } else {
        trace_event("c2 pipe: no memory");
    }

    memprof_finishThread();
    return NULL;
}

static bool startThread(const pathId path, void *(*func)(void *),
                        codecFrameTap tap)
{
    // Bad incoming path
    if (audioPath_getStatus(path) != PATH_OPEN)
        return false;

    // Handle access contention when starting the codec thread to ensure that
    // only one call at a time can effectively start the thread.
    pthread_mutex_lock(&init_mutex);
    if (codecPipe != NULL) {
        pthread_mutex_unlock(&init_mutex);
        return false;
    }
    if (running) {
        // Same path as before, path open, codec already running: all good.
        if (path == audioPath) {
            pthread_mutex_unlock(&init_mutex);
            return true;
        }

        // New path takes over the current one only if it has an higher priority
        // or the current one is closed/suspended.
        pathInfo_t newPath = audioPath_getInfo(path);
        pathInfo_t curPath = audioPath_getInfo(audioPath);
        if ((curPath.status == PATH_OPEN) && (curPath.prio >= newPath.prio)) {
            pthread_mutex_unlock(&init_mutex);
            return false;
        } else {
            stopThread();
        }
    }

    running = true;
    audioPath = path;
    encodeTap = tap;
    pthread_mutex_unlock(&init_mutex);

    return createThread(func);
}

static bool createThread(void *(*func)(void *))
{
    readPos = 0;
    writePos = 0;
    numElements = 0;
    reqStop = false;

    pthread_attr_init(&codecAttr);

#if defined(_MIOSIX)
    // Set stack size of CODEC2 thread to 16kB.
    pthread_attr_setstacksize(&codecAttr, CODEC2_THREAD_STKSIZE);

    // Set priority of CODEC2 thread to the maximum one, the same of RTX thread.
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&codecAttr, &param);
#elif defined(__ZEPHYR__)
    // Allocate and set the stack for CODEC2 thread
    void *codec_thread_stack = malloc(CODEC2_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&codecAttr, codec_thread_stack,
                          CODEC2_THREAD_STKSIZE);
#endif

    // Start thread
    // pthread_create() returns an errno value, ENOMEM without a stack
    int ret = pthread_create(&codecThread, &codecAttr, func, &audioPath);
    if (ret != 0)
        running = false;

    return running;
}

static void stopThread()
{
    reqStop = true;
    pthread_join(codecThread, NULL);
    running = false;
    codecPipe = NULL;

#ifdef __ZEPHYR__
    void *addr;
    size_t size;

    pthread_attr_getstack(&codecAttr, &addr, &size);
    free(addr);
#endif
}
