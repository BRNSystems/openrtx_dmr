/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/audio/C6000_fmrx.h"
#include "drivers/audio/C6000_halves.hpp"
#include "drivers/audio/stm32_adc.h"
#include "drivers/audio/stm32_i2s.h"
#include "interfaces/delays.h"
#include "peripherals/gpio.h"
#include "hwconfig.h"
#include <pthread.h>
#include <errno.h>

/// Sample rate of the FM copy (RF 10.6), Hz.
static constexpr uint32_t FM_COPY_RATE = 8000;
/// Buffer sizes are a multiple of this: each chip half fits a stream half.
static constexpr size_t BLOCK_SAMPLES = 2 * HR_C6000::FM_COPY_HALF_SAMPLES;

/*
 * Driver of the streams at other rates: the I2S RX tap where the radio has
 * it, as an unmodified radio gets no RF audio on the ADC, else the ADC.
 */
#ifdef CONFIG_RX_TAP_I2S
static const struct audioDriver *const otherRates = &stm32_i2s_audio_driver;
#else
static const struct audioDriver *const otherRates = &stm32_adc_audio_driver;
#endif

static C6000Halves halves;
static struct streamCtx *fmCtx;  ///< Stream fed by the FM copy, if any.
static struct streamCtx *stream; ///< Stream of the running session.
static size_t writePos;          ///< Next sample to write.
static bool active;              ///< Session running, task serving it.
static bool stopReq;             ///< Stop at the next sync point.
static bool syncPoint;
static bool linearComplete;      ///< A complete linear buffer is ready.
static uint32_t halvesRead;      ///< Chip halves copied.
static uint32_t restarts;        ///< Restarts after a stall.
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wakeup = PTHREAD_COND_INITIALIZER;

/*
 * Last sample of a chip half, big endian.
 */
static uint16_t lastSample(const uint8_t half)
{
    uint8_t data[2];
    size_t index = ((half + 1) * HR_C6000::FM_COPY_HALF_SAMPLES) - 1;

    C6000.readFmCopy(index, data, 1);
    return (data[0] << 8) | data[1];
}

static void resetHalves()
{
    halves.reset(getTick(), lastSample(0), lastSample(1));
}

/*
 * End the session and wake the consumer. Called with the mutex held.
 */
static void endSession()
{
    C6000.stopFmCopy();
    active = false;
    stream->running = 0;
    syncPoint = true;
    pthread_cond_signal(&wakeup);
}

/*
 * Copy one chip half into the stream, swapped to the MCU byte order, and
 * wake the consumer at the middle and at the end of the buffer. Called
 * with the mutex held.
 */
static void copyHalf(const uint8_t half)
{
    stream_sample_t *dst = &stream->buffer[writePos];
    size_t mid = stream->bufSize / 2;
    size_t prev = writePos;

    C6000.readFmCopy(half * HR_C6000::FM_COPY_HALF_SAMPLES,
                     reinterpret_cast<uint8_t *>(dst),
                     HR_C6000::FM_COPY_HALF_SAMPLES);

    for (size_t i = 0; i < HR_C6000::FM_COPY_HALF_SAMPLES; i++)
        dst[i] = __builtin_bswap16(dst[i]);

    writePos += HR_C6000::FM_COPY_HALF_SAMPLES;
    halvesRead++;

    bool isSyncPoint = (stream->bufMode == BUF_CIRC_DOUBLE) && (prev < mid)
                    && (writePos >= mid);
    if (writePos >= stream->bufSize) {
        writePos = 0;
        isSyncPoint = true;

        if (stream->bufMode == BUF_LINEAR) {
            linearComplete = true;
            stopReq = true;
        }
    }

    if (isSyncPoint == false)
        return;

    syncPoint = true;
    pthread_cond_signal(&wakeup);

    if (stopReq)
        endSession();
}

/*
 * No event for the stall time, by default 200 ms: restart the copy (RF
 * 10.6).
 */
static void restart()
{
    restarts++;
    C6000.stopFmCopy();
    C6000.startFmCopy();
    resetHalves();
}

void C6000fmrx_setTimeout(const uint32_t ms)
{
    pthread_mutex_lock(&mutex);
    halves.setStallTime(ms);
    pthread_mutex_unlock(&mutex);
}

void C6000fmrx_task()
{
    if (active == false)
        return;

    pthread_mutex_lock(&mutex);

    // The terminate may have come while waiting for the mutex
    if (active == false) {
        pthread_mutex_unlock(&mutex);
        return;
    }

    uint32_t now = getTick();

    // The line stays low while any flag of 0x82 is set
    if (gpio_readPin(DMR_SYS_INT) != 0) {
        if (halves.stalled(now))
            restart();

        pthread_mutex_unlock(&mutex);
        return;
    }

    uint8_t flags = C6000.sysInterrupts();
    if ((flags & HR_C6000_REG82_FM_COPY) != 0) {
        uint8_t half = halves.update(now, lastSample(0), lastSample(1));
        copyHalf(half);
    }

    // Other flags have no reader in this session: clear them too
    C6000.clearSysInterrupts(flags);
    if (active && halves.stalled(now))
        restart();
    pthread_mutex_unlock(&mutex);
}

void C6000fmrx_stats(struct chipModemStats *stats)
{
    pthread_mutex_lock(&mutex);
    stats->rxBlocks = halvesRead;
    stats->rxRestarts = restarts;
    stats->rxActive = active ? 1 : 0;
    pthread_mutex_unlock(&mutex);
}

static int fmrx_start(struct streamCtx *ctx)
{
    if ((ctx->running != 0) || active)
        return -EBUSY;

    if ((ctx->bufSize == 0) || ((ctx->bufSize % BLOCK_SAMPLES) != 0))
        return -EINVAL;

    // The DMR driver owns the chip's interrupts while it runs
    if ((EXTI->IMR & EXTI_IMR_MR1) != 0)
        return -EBUSY;

    C6000.startFmCopy();
    gpio_setMode(DMR_SYS_INT, INPUT);

    pthread_mutex_lock(&mutex);
    stream = ctx;
    writePos = 0;
    stopReq = false;
    syncPoint = false;
    linearComplete = false;
    resetHalves();
    ctx->running = 1;
    active = true;
    pthread_mutex_unlock(&mutex);

    return 0;
}

static int fmrx_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    size_t half = ctx->bufSize / 2;

    if (ctx->bufMode != BUF_CIRC_DOUBLE) {
        *buf = ctx->buffer;
        return ctx->bufSize;
    }

    // While the first half is written, the second holds the last samples
    *buf = (writePos < half) ? (ctx->buffer + half) : ctx->buffer;
    return half;
}

static int fmrx_sync(struct streamCtx *ctx, uint8_t dirty)
{
    (void)dirty;

    pthread_mutex_lock(&mutex);

    if (linearComplete) {
        linearComplete = false;
        pthread_mutex_unlock(&mutex);
        return 0;
    }

    if (ctx->running == 0) {
        pthread_mutex_unlock(&mutex);
        return -1;
    }

    // Overrun: a sync point passed before the consumer came back
    if (syncPoint) {
        syncPoint = false;
        pthread_mutex_unlock(&mutex);
        return -1;
    }

    while (syncPoint == false)
        pthread_cond_wait(&wakeup, &mutex);

    syncPoint = false;
    bool complete = linearComplete;
    linearComplete = false;
    bool running = (ctx->running != 0);
    pthread_mutex_unlock(&mutex);

    // Woken by the end of the session
    if ((running == false) && (complete == false))
        return -1;

    return 0;
}

static void fmrx_stop(struct streamCtx *ctx)
{
    (void)ctx;

    pthread_mutex_lock(&mutex);
    stopReq = true;
    syncPoint = false;
    pthread_mutex_unlock(&mutex);
}

static void fmrx_terminate(struct streamCtx *ctx)
{
    pthread_mutex_lock(&mutex);
    if (active && (ctx == stream))
        endSession();
    pthread_mutex_unlock(&mutex);
}

static int router_start(const uint8_t instance, const void *config,
                        struct streamCtx *ctx)
{
    if (ctx->sampleRate != FM_COPY_RATE) {
        // A stream slot once used for the FM copy, now reused for another rate
        if (ctx == fmCtx)
            fmCtx = NULL;

        return otherRates->start(instance, config, ctx);
    }

    int ret = fmrx_start(ctx);
    if (ret == 0)
        fmCtx = ctx;

    return ret;
}

static int router_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    if (ctx != fmCtx)
        return otherRates->data(ctx, buf);

    return fmrx_data(ctx, buf);
}

static int router_sync(struct streamCtx *ctx, uint8_t dirty)
{
    if (ctx != fmCtx)
        return otherRates->sync(ctx, dirty);

    return fmrx_sync(ctx, dirty);
}

static void router_stop(struct streamCtx *ctx)
{
    if (ctx != fmCtx) {
        otherRates->stop(ctx);
        return;
    }

    fmrx_stop(ctx);
}

static void router_terminate(struct streamCtx *ctx)
{
    if (ctx != fmCtx) {
        otherRates->terminate(ctx);
        return;
    }

    fmrx_terminate(ctx);
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
const struct audioDriver C6000_fmrx_audio_driver = {
    .start = router_start,
    .data = router_data,
    .sync = router_sync,
    .stop = router_stop,
    .terminate = router_terminate,
};
#pragma GCC diagnostic pop
