/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SSTV

#include "rtx/OpMode_SSTV.hpp"

#include <cstring>

#include "core/state.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"

OpMode_SSTV::OpMode_SSTV() : txStream(-1), txPath(-1), flushBlocks(0U),
                             txRunning(false), encoderFinished(false),
                             waitPttRelease(true)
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
    static const uint8_t colorBars[8][SSTV_RGB_CHANNELS] = {
        {255U, 255U, 255U}, {255U, 255U, 0U}, {0U, 255U, 255U},
        {0U, 255U, 0U},     {255U, 0U, 255U}, {255U, 0U, 0U},
        {0U, 0U, 255U},     {0U, 0U, 0U},
    };

    constexpr size_t imageBytes = SOURCE_WIDTH * SOURCE_HEIGHT *
                                  SSTV_RGB_CHANNELS;
    image = std::make_unique<uint8_t[]>(imageBytes);
    for (uint16_t y = 0U; y < SOURCE_HEIGHT; y++) {
        for (uint16_t x = 0U; x < SOURCE_WIDTH; x++) {
            const uint8_t *color = colorBars[x * 8U / SOURCE_WIDTH];
            const size_t offset =
                ((size_t)y * SOURCE_WIDTH + x) * SSTV_RGB_CHANNELS;
            memcpy(image.get() + offset, color, SSTV_RGB_CHANNELS);
        }
    }

    if (!sstv_encoder_init(&encoder, image.get(), SOURCE_WIDTH, SOURCE_HEIGHT,
                           TX_SAMPLE_RATE)) {
        image.reset();
        return false;
    }

    sampleBuffer = std::make_unique<stream_sample_t[]>(TX_BUFFER_SAMPLES);
    memset(sampleBuffer.get(), 0, TX_BUFFER_SAMPLES * sizeof(stream_sample_t));
    txPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (txPath < 0) {
        sampleBuffer.reset();
        image.reset();
        return false;
    }

    radio_enableTx();
    txStream = audioStream_start(txPath, sampleBuffer.get(), TX_BUFFER_SAMPLES,
                                 TX_SAMPLE_RATE, STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (txStream < 0) {
        radio_disableRtx();
        audioPath_release(txPath);
        txPath = -1;
        sampleBuffer.reset();
        image.reset();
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

    const size_t generated = sstv_encoder_generate(
        &encoder, idleBuffer, TX_BLOCK_SAMPLES);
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
        audioStream_stop(txStream);
        txStream = -1;
    }
    if (txPath >= 0) {
        audioPath_release(txPath);
        txPath = -1;
    }
    if (txRunning)
        radio_disableRtx();

    sampleBuffer.reset();
    image.reset();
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

    if (txRunning) {
        platform_ledOn(RED);
        updateTx(status);
    } else {
        platform_ledOff(RED);
    }
}

#endif