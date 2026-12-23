/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <kernel/scheduler/scheduler.h>
#include "core/cache_cortexMx.h"
#include "interfaces/delays.h"
#include "peripherals/gpio.h"
#include "DmaStream.hpp"
#include "hwconfig.h"
#include "stm32_i2s.h"
#include <miosix.h>
#include <stdint.h>
#include <stdlib.h>
#include <errno.h>

#ifdef CONFIG_RX_TAP_I2S
#include "core/interpolator.hpp"
#endif

#define I2S_WS GPIOA, 15
#define I2S_CK GPIOC, 10
#define I2S_SD GPIOC, 12

/*
 * Time to wait for the master's word select to toggle before giving up: at
 * 8 kHz one frame is 125 us.
 */
#define WS_TIMEOUT_US 2000

/*
 * Sample rate set by the HR_C6000, and the upsampling factor of the RX tap
 * (docs/specs/stock-rx-tap.md, docs/hardware-facts.md section 3).
 */
#define I2S_RATE_HZ 8000U
#define TAP_FACTOR 3U

/*
 * After a tap start found no clock, refuse tap starts for this long: the
 * caller retries every few milliseconds, each try waits up to 3 ms.
 */
#define TAP_RETRY_MS 1000

using Dma1_Stream0 = DmaStream<DMA1_BASE, 0, 0, 3>; // SPI3_RX, very high prio

static StreamHandler stream = Dma1_Stream0::init(10, DataSize::_16BIT, false);
static struct streamCtx *context;
static int16_t *frames;   // Interleaved left/right samples
static size_t framesSize; // Size of frames, in samples
static size_t factor = 1; // Output samples per input sample

#ifdef CONFIG_RX_TAP_I2S
static Interpolator<TAP_FACTOR, INTERP_8K_24K_TAPS.size()>
    upsample(INTERP_8K_24K_TAPS);
static long long tapTimeoutTick; // When the last tap start timed out
static bool tapTimedOut;
#endif

void __attribute__((used)) I2S_DMA_Handler()
{
    Dma1_Stream0::IRQhandleInterrupt(&stream);
}

void __attribute__((naked)) DMA1_Stream0_IRQHandler()
{
    saveContext();
    asm volatile("bl _Z15I2S_DMA_Handlerv");
    restoreContext();
}

static void stopTransfer()
{
    SPI3->I2SCFGR &= ~SPI_I2SCFGR_I2SE;
    SPI3->CR2 &= ~SPI_CR2_RXDMAEN;
    context->running = 0;
}

/*
 * Wait for a rising edge of word select, so that the DMA starts on the left
 * channel. Same as OpenGD77 I2SStartDMA(), with a timeout.
 */
static bool waitFrameStart()
{
    long long start = getTick();
    bool seenLow = false;

    while ((getTick() - start) < ((WS_TIMEOUT_US / 1000) + 1)) {
        bool ws = gpio_readPin(I2S_WS) != 0;
        if (ws == false)
            seenLow = true;
        else if (seenLow)
            return true;
    }

    return false;
}

#ifdef CONFIG_RX_TAP_I2S
/*
 * Check a tap start: the retry delay after a timeout, then the rate and the
 * buffer size. Sets the upsampling factor.
 */
static int checkTap(const struct streamCtx *ctx)
{
    if (tapTimedOut && ((getTick() - tapTimeoutTick) < TAP_RETRY_MS))
        return -ETIMEDOUT;

    if (ctx->sampleRate == I2S_RATE_HZ * TAP_FACTOR)
        factor = TAP_FACTOR;
    else if (ctx->sampleRate == I2S_RATE_HZ)
        factor = 1;
    else
        return -EINVAL;

    size_t align = factor;
    if (ctx->bufMode == BUF_CIRC_DOUBLE)
        align *= 2;
    if ((ctx->bufSize % align) != 0)
        return -EINVAL;

    upsample.reset();
    return 0;
}
#endif

static int stm32i2s_start(const uint8_t instance, const void *config,
                          struct streamCtx *ctx)
{
    (void)instance;

    if ((ctx == NULL) || (ctx->running != 0) || stream.running())
        return -EBUSY;

    factor = 1;
#ifdef CONFIG_RX_TAP_I2S
    const enum stm32I2sMode mode = (enum stm32I2sMode)(uintptr_t)config;
    if (mode == STM32_I2S_RX_TAP) {
        int ret = checkTap(ctx);
        if (ret < 0)
            return ret;
    }
#else
    (void)config;
#endif

    // Two samples (left, right) per input sample, in main RAM for the DMA
    size_t needed = (ctx->bufSize / factor) * 2;
    if (needed != framesSize) {
        free(frames);
        frames = (int16_t *)malloc(needed * sizeof(int16_t));
        framesSize = (frames != NULL) ? needed : 0;
    }

    if (frames == NULL)
        return -ENOMEM;

    gpio_setMode(I2S_WS, ALTERNATE | ALTERNATE_FUNC(6));
    gpio_setMode(I2S_CK, ALTERNATE | ALTERNATE_FUNC(6));
    gpio_setMode(I2S_SD, ALTERNATE | ALTERNATE_FUNC(6));

    RCC->APB1ENR |= RCC_APB1ENR_SPI3EN;
    __DSB();

    // Slave receive, Philips, clock idle high, 16 bit data in 32 bit frames
    SPI3->I2SCFGR = SPI_I2SCFGR_I2SMOD | SPI_I2SCFGR_I2SCFG_0
                  | SPI_I2SCFGR_CKPOL | SPI_I2SCFGR_CHLEN;
    SPI3->CR2 = SPI_CR2_RXDMAEN;

    __disable_irq();
    ctx->running = 1;
    __enable_irq();

    context = ctx;
    stream.setEndTransferCallback(stopTransfer);

    bool circ = (ctx->bufMode == BUF_CIRC_DOUBLE);
    stream.start(&(SPI3->DR), frames, framesSize, circ);

    gpio_setMode(I2S_WS, INPUT);
    bool synced = waitFrameStart();
    gpio_setMode(I2S_WS, ALTERNATE | ALTERNATE_FUNC(6));

#ifdef CONFIG_RX_TAP_I2S
    if (mode == STM32_I2S_RX_TAP) {
        tapTimedOut = (synced == false);
        tapTimeoutTick = getTick();
    }
#endif

    if (synced == false) {
        stream.halt();
        return -ETIMEDOUT;
    }

    SPI3->I2SCFGR |= SPI_I2SCFGR_I2SE;
    return 0;
}

static int stm32i2s_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    size_t half = ctx->bufSize / 2;
    const int16_t *src = frames;
    stream_sample_t *dst = ctx->buffer;
    int size = ctx->bufSize;

    if (ctx->bufMode == BUF_CIRC_DOUBLE) {
        src = (const int16_t *)stream.idleBuf();
        if (src != frames)
            dst += half;
        size = half;
    }

    size_t inputs = size / factor;
    miosix::markBufferAfterDmaRead((void *)src, inputs * 2 * sizeof(int16_t));

#ifdef CONFIG_RX_TAP_I2S
    if (factor != 1) {
        for (size_t i = 0; i < inputs; i++)
            upsample(src[i * 2], &dst[i * factor]);

        *buf = dst;
        return size;
    }
#endif

    for (size_t i = 0; i < inputs; i++)
        dst[i] = src[i * 2];

    *buf = dst;
    return size;
}

static int stm32i2s_sync(struct streamCtx *ctx, uint8_t dirty)
{
    (void)ctx;
    (void)dirty;

    return stream.sync() ? 0 : -1;
}

static void stm32i2s_stop(struct streamCtx *ctx)
{
    if (ctx->running != 0)
        stream.stop();
}

static void stm32i2s_halt(struct streamCtx *ctx)
{
    if (ctx->running != 0)
        stream.halt();
}

#pragma GCC diagnostic ignored "-Wpedantic"
const struct audioDriver stm32_i2s_audio_driver = { .start = stm32i2s_start,
                                                    .data = stm32i2s_data,
                                                    .sync = stm32i2s_sync,
                                                    .stop = stm32i2s_stop,
                                                    .terminate =
                                                        stm32i2s_halt };
#pragma GCC diagnostic pop
