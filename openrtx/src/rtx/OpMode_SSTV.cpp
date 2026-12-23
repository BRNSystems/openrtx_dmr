/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SSTV

#include "rtx/OpMode_SSTV.hpp"

#include <cstring>
#include <new>

#include "core/state.h"
#include "core/graphics.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"

static const uint32_t COLOR_BARS[] = {
    0xFFFFFFU, 0xFFFF00U, 0x00FFFFU, 0x00FF00U,
    0xFF00FFU, 0xFF0000U, 0x0000FFU, 0x000000U,
};

static uint32_t colorBarPixel(void *ctx, uint16_t x, uint16_t y)
{
    (void)ctx;
    (void)y;
    return COLOR_BARS[x];
}

// Streams the live framebuffer: what is on the LCD while each line is sent
static uint32_t screenPixel(void *ctx, uint16_t x, uint16_t y)
{
    (void)ctx;
    const color_t color = gfx_getPixel({ (int16_t)x, (int16_t)y });
    return ((uint32_t)color.r << 16) | ((uint32_t)color.g << 8) | color.b;
}

OpMode_SSTV::OpMode_SSTV()
    : txStream(-1)
    , txPath(-1)
    , flushBlocks(0U)
    , txRunning(false)
    , encoderFinished(false)
    , waitPttRelease(true)
{
}

OpMode_SSTV::~OpMode_SSTV()
{
    disable();
}

void OpMode_SSTV::enable()
{
    txRunning = false;
    encoderFinished = false;
    flushBlocks = 0U;
    waitPttRelease = !platform_getPttStatus();
}

void OpMode_SSTV::disable()
{
    stopTx();
    radio_disableRtx();
    platform_ledOff(RED);
}

bool OpMode_SSTV::startTx()
{
    bool initialized;
    if (state.sstvScreenshot)
        initialized = sstv_encoder_init(&encoder, screenPixel, nullptr,
                                        CONFIG_SCREEN_WIDTH,
                                        CONFIG_SCREEN_HEIGHT, TX_SAMPLE_RATE);
    else
        initialized = sstv_encoder_init(&encoder, colorBarPixel, nullptr,
                                        ARRAY_SIZE(COLOR_BARS), 1U,
                                        TX_SAMPLE_RATE);
    if (!initialized)
        return false;

    sampleBuffer.reset(new (std::nothrow) stream_sample_t[TX_BUFFER_SAMPLES]);
    if (!sampleBuffer)
        return false;
    memset(sampleBuffer.get(), 0, TX_BUFFER_SAMPLES * sizeof(stream_sample_t));
    txPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (txPath < 0) {
        sampleBuffer.reset();
        return false;
    }

    radio_enableTx();
    txStream = audioStream_start(txPath, sampleBuffer.get(), TX_BUFFER_SAMPLES,
                                 TX_SAMPLE_RATE,
                                 STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (txStream < 0) {
        radio_disableRtx();
        audioPath_release(txPath);
        txPath = -1;
        sampleBuffer.reset();
        return false;
    }

    txRunning = true;
    encoderFinished = false;
    flushBlocks = 0U;
    return true;
}

void OpMode_SSTV::updateTx(rtxStatus_t *const status)
{
    stream_sample_t *idleBuffer = outputStream_getIdleBuffer(txStream);
    if (idleBuffer == nullptr) {
        stopTx();
        status->opStatus = OFF;
        return;
    }

    if (encoderFinished) {
        memset(idleBuffer, 0, TX_BLOCK_SAMPLES * sizeof(stream_sample_t));
        if (!outputStream_sync(txStream, true)) {
            stopTx();
            status->opStatus = OFF;
            return;
        }
        if (++flushBlocks >= 2U) {
            stopTx();
            status->opStatus = OFF;
        }
        return;
    }

    const size_t generated = sstv_encoder_generate(&encoder, idleBuffer,
                                                   TX_BLOCK_SAMPLES);
    if (generated < TX_BLOCK_SAMPLES) {
        memset(idleBuffer + generated, 0,
               (TX_BLOCK_SAMPLES - generated) * sizeof(stream_sample_t));
        encoderFinished = true;
        flushBlocks = 0U;
    }

    if (!outputStream_sync(txStream, true)) {
        stopTx();
        status->opStatus = OFF;
    }
}

void OpMode_SSTV::stopTx()
{
    if (txStream >= 0) {
        audioStream_terminate(txStream);
        txStream = -1;
    }
    if (txPath >= 0) {
        audioPath_release(txPath);
        txPath = -1;
    }
    if (txRunning)
        radio_disableRtx();

    sampleBuffer.reset();
    txRunning = false;
}

void OpMode_SSTV::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    const bool ptt = platform_getPttStatus();
    if (!ptt)
        waitPttRelease = true;

    if (!txRunning && ptt && waitPttRelease && (status->txDisable == 0U)) {
        waitPttRelease = false;
        if (startTx())
            status->opStatus = TX;
    }

    // TX disabled during a transmission, e.g. by a menu: stop now
    if (txRunning && (status->txDisable != 0U)) {
        stopTx();
        status->opStatus = OFF;
    }

    if (txRunning) {
        platform_ledOn(RED);
        updateTx(status);
    } else {
        platform_ledOff(RED);
        sleepFor(0u, 5u);
    }
}

#endif