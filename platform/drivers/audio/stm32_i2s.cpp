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
#include "stm32_i2s.h"
#include <miosix.h>
#include <stdlib.h>
#include <errno.h>

#define I2S_WS GPIOA, 15
#define I2S_CK GPIOC, 10
#define I2S_SD GPIOC, 12

/*
 * Time to wait for the master's word select to toggle before giving up: at
 * 8 kHz one frame is 125 us.
 */
#define WS_TIMEOUT_US 2000

using Dma1_Stream0 = DmaStream<DMA1_BASE, 0, 0, 3>; // SPI3_RX, very high prio

static StreamHandler stream = Dma1_Stream0::init(10, DataSize::_16BIT, false);
static struct streamCtx *context;
static int16_t *frames;   // Interleaved left/right samples
static size_t framesSize; // Size of frames, in samples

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

static int stm32i2s_start(const uint8_t instance, const void *config,
                          struct streamCtx *ctx)
{
    (void)instance;
    (void)config;

    if ((ctx == NULL) || (ctx->running != 0) || stream.running())
        return -EBUSY;

    // Two samples (left, right) per output sample, in main RAM for the DMA
    size_t needed = ctx->bufSize * 2;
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

    miosix::markBufferAfterDmaRead((void *)src, size * 2 * sizeof(int16_t));

    for (int i = 0; i < size; i++)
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
