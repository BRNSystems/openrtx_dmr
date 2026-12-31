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

#include "core/log.h"
#include "core/state.h"
#include "core/graphics.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"

#ifdef CONFIG_SSTV_RX
#include "core/memory_profiling.h"
#include "core/threads.h"
#include "rtx/sstv_rx.h"
#endif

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
    : encoder({})
    , image({ nullptr })
    , txStream(-1)
    , txPath(-1)
    , flushBlocks(0U)
    , txRunning(false)
    , encoderFinished(false)
    , waitPttRelease(true)
    , messengerTx(false)
#ifdef CONFIG_SSTV_RX
    , rxPath(-1)
    , speakerPath(-1)
    , visSeen(0U)
    , rxRunning(false)
    , rxStop(false)
    , rxEnded(false)
    , rxPicture(false)
    , rfSqlOpen(false)
#endif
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
#ifdef CONFIG_SSTV_RX
    stopRx();
#endif
    radio_disableRtx();
    rtx_ledOff(RED);
}

bool OpMode_SSTV::startTx(const bool picture)
{
#ifdef CONFIG_SSTV_RX
    stopRx();
#endif
    // The RTX thread must not take the state mutex.
    const enum sstv_mode mode = static_cast<enum sstv_mode>(
        settings_sstvTxMode(&state.settings) % SSTV_MODES);
    bool initialized;
    if (picture) {
        // Open the file and check it before the radio keys up
        const int ret = sstvImage_loadQueued(&image);
        if (ret < 0) {
            log_write(LOG_LEVEL_ERROR, "sstv", "picture not loaded: %d", ret);
            return false;
        }
        initialized = sstv_encoder_init_mode(&encoder, mode, sstvImage_pixel,
                                             &image, SSTV_IMAGE_WIDTH,
                                             SSTV_IMAGE_HEIGHT, TX_SAMPLE_RATE);
    } else if (state.sstvScreenshot)
        initialized = sstv_encoder_init_mode(&encoder, mode, screenPixel,
                                             nullptr, CONFIG_SCREEN_WIDTH,
                                             CONFIG_SCREEN_HEIGHT,
                                             TX_SAMPLE_RATE);
    else
        initialized = sstv_encoder_init_mode(&encoder, mode, colorBarPixel,
                                             nullptr, ARRAY_SIZE(COLOR_BARS),
                                             1U, TX_SAMPLE_RATE);
    if (!initialized) {
        log_write(LOG_LEVEL_ERROR, "sstv", "encoder not started");
        sstvImage_free(&image);
        return false;
    }

    sampleBuffer.reset(new (std::nothrow) stream_sample_t[TX_BUFFER_SAMPLES]);
    if (!sampleBuffer) {
        log_write(LOG_LEVEL_ERROR, "sstv", "no memory for the TX buffer");
        sstv_encoder_terminate(&encoder);
        sstvImage_free(&image);
        return false;
    }
    memset(sampleBuffer.get(), 0, TX_BUFFER_SAMPLES * sizeof(stream_sample_t));
    txPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (txPath < 0) {
        log_write(LOG_LEVEL_ERROR, "sstv", "TX audio path busy: %d", txPath);
        sampleBuffer.reset();
        sstv_encoder_terminate(&encoder);
        sstvImage_free(&image);
        return false;
    }

    radio_enableTx();
    txStream = audioStream_start(txPath, sampleBuffer.get(), TX_BUFFER_SAMPLES,
                                 TX_SAMPLE_RATE,
                                 STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (txStream < 0) {
        log_write(LOG_LEVEL_ERROR, "sstv", "TX stream not started: %d",
                  txStream);
        radio_disableRtx();
        audioPath_release(txPath);
        txPath = -1;
        sampleBuffer.reset();
        sstv_encoder_terminate(&encoder);
        sstvImage_free(&image);
        return false;
    }

    log_write(LOG_LEVEL_INFO, "sstv", "sending %s", sstv_mode_name(mode));
    txRunning = true;
    encoderFinished = false;
    flushBlocks = 0U;
    return true;
}

void OpMode_SSTV::updateTx(rtxStatus_t *const status)
{
    stream_sample_t *idleBuffer = outputStream_getIdleBuffer(txStream);
    if (idleBuffer == nullptr) {
        finishTx(status);
        status->opStatus = OFF;
        return;
    }

    if (encoderFinished) {
        memset(idleBuffer, 0, TX_BLOCK_SAMPLES * sizeof(stream_sample_t));
        if (!outputStream_sync(txStream, true)) {
            finishTx(status);
            status->opStatus = OFF;
            return;
        }
        if (++flushBlocks >= 2U) {
            finishTx(status);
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
        finishTx(status);
        status->opStatus = OFF;
    }
}

void OpMode_SSTV::finishTx(rtxStatus_t *const status)
{
    if (messengerTx) {
        status->smsTxGeneration++;
        messengerTx = false;
    }
    stopTx();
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
    sstv_encoder_terminate(&encoder);
    sstvImage_free(&image);
    txRunning = false;
}

#ifdef CONFIG_SSTV_RX
/*
 * Receive runs in its own thread, which reads the audio stream and decodes
 * it: the rtx thread only starts and stops it (docs/specs/sstv-rx.md).
 */
bool OpMode_SSTV::startRx()
{
    if (rxRunning)
        return true;

    rxPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    if (rxPath < 0)
        return false;

    discriminator.reset(new (std::nothrow) SSTV::Discriminator());
    decoder.reset(new (std::nothrow) SSTV::Decoder(
        SSTV_RX_WIDTH, SSTV_RX_HEIGHT, storeRow, nullptr));
    rxBuffer.reset(new (std::nothrow) stream_sample_t[2U * RX_BLOCK_SAMPLES]);
    if (!discriminator || !decoder || !rxBuffer || (sstvRx_open() < 0)) {
        releaseRx();
        return false;
    }

    memset(rxBuffer.get(), 0, 2U * RX_BLOCK_SAMPLES * sizeof(stream_sample_t));
    visSeen = 0U;
    rxPicture = false;
    rxStop.store(false);
    rxEnded.store(false);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, RX_STACK_SIZE);
#ifdef _MIOSIX
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&attr, &param);
#endif
    const int createResult = pthread_create(&rxThread, &attr, rxThreadFunc,
                                            this);
    pthread_attr_destroy(&attr);
    if (createResult != 0) {
        releaseRx();
        return false;
    }

    rxRunning = true;
    return true;
}

void OpMode_SSTV::stopRx()
{
    if (!rxRunning)
        return;

    rxStop.store(true);
    pthread_join(rxThread, nullptr);
    rxRunning = false;
    updateSpeaker(false);
    rfSqlOpen = false;
    releaseRx();
}

/*
 * Squelch for the speaker only: the decoder gets the audio whatever it says.
 * The same rule as OpMode_FM: the squelch level with its hysteresis, or
 * the tone squelch when an RX tone is set.
 */
bool OpMode_SSTV::squelchOpen(const rtxStatus_t *const status)
{
    rfSqlOpen = rtx_squelchUpdate(status, rfSqlOpen);

    if (status->rxToneEn != 0)
        return radio_checkRxDigitalSquelch();

    return rfSqlOpen;
}

/*
 * The received audio on the speaker while receive runs, when the setting asks
 * for it and the squelch is open.
 */
void OpMode_SSTV::updateSpeaker(const bool open)
{
    const bool wanted = rxRunning && open && state.settings.sstv_rx_speaker;

    if (wanted && (speakerPath < 0))
        speakerPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);

    if (!wanted && (speakerPath >= 0)) {
        audioPath_release(speakerPath);
        speakerPath = -1;
    }
}

void OpMode_SSTV::releaseRx()
{
    sstvRx_close();
    audioPath_release(rxPath);
    rxPath = -1;
    rxBuffer.reset();
    decoder.reset();
    discriminator.reset();
}

void *OpMode_SSTV::rxThreadFunc(void *arg)
{
    memprof_registerThread("sstv rx");
    static_cast<OpMode_SSTV *>(arg)->receive();
    memprof_finishThread();
    return nullptr;
}

void OpMode_SSTV::receive()
{
    const streamId stream = audioStream_start(rxPath, rxBuffer.get(),
                                              2U * RX_BLOCK_SAMPLES,
                                              SSTV::Discriminator::INPUT_RATE,
                                              STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (stream < 0) {
        rxEnded.store(true);
        return;
    }

    while (!rxStop.load()) {
        if (audioPath_getStatus(rxPath) != PATH_OPEN)
            break;

        const dataBlock_t block = inputStream_getData(stream);
        if ((block.data == nullptr) || (block.len == 0U))
            break;

        for (size_t i = 0; i < block.len; i++) {
            int16_t frequency;
            if (discriminator->sample(block.data[i], frequency))
                decode(frequency);
        }
    }

    sstvRx_end();
    audioStream_terminate(stream);
    rxEnded.store(true);
}

void OpMode_SSTV::decode(const int16_t frequency)
{
    decoder->sample(frequency);
    if (decoder->visCount() != visSeen)
        reportHeader();

    // Complete or signal lost
    if (rxPicture && (decoder->mode() == nullptr)) {
        rxPicture = false;
        sstvRx_end();
    }
}

// Called before the first row of a new picture can be queued
void OpMode_SSTV::reportHeader()
{
    if (rxPicture)
        sstvRx_end();

    rxPicture = decoder->mode() != nullptr;
    visSeen = decoder->visCount();
    const SSTV::Mode *mode = decoder->mode();
    sstvRx_header(decoder->lastVis(), (mode != nullptr) ? mode->name : nullptr);
}

void OpMode_SSTV::storeRow(void *ctx, uint16_t row, const uint8_t *rgb,
                           size_t width)
{
    (void)ctx;
    sstvRx_pushRow(row, rgb, width);
}
#endif

void OpMode_SSTV::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    const bool sendRequested = status->smsTxRequest == SMS_TX_REQUEST_SSTV;
    if (sendRequested)
        status->smsTxRequest = SMS_TX_REQUEST_NONE;

    const bool ptt = platform_getPttStatus();
    if (!ptt)
        waitPttRelease = true;

    const bool blocked = sendRequested ? rtx_ownTxDisabled(status, false) :
                                         rtx_txDisabled(status);
    if (!txRunning && (sendRequested || (ptt && waitPttRelease)) && !blocked) {
        if (!sendRequested)
            waitPttRelease = false;
        if (startTx(sendRequested)) {
            messengerTx = sendRequested;
            status->opStatus = TX;
        } else if (sendRequested) {
            status->smsTxGeneration++;
        }
    } else if (sendRequested) {
        log_write(LOG_LEVEL_WARN, "sstv", "picture not sent: %s",
                  txRunning ? "a picture is on the air" : "TX disabled");
        if (!txRunning)
            status->smsTxGeneration++;
    }

    // TX disabled during a transmission, e.g. by a menu: stop now
    if (txRunning
        && (messengerTx ? rtx_ownTxDisabled(status, false) :
                          rtx_txDisabled(status))) {
        finishTx(status);
        status->opStatus = OFF;
    }

    if (txRunning) {
        rtx_ledOn(RED);
        updateTx(status);
    } else {
        rtx_ledOff(RED);
#ifdef CONFIG_SSTV_RX
        // A thread that ended by itself (path lost) is restarted
        if (rxEnded.load())
            stopRx();
        if (status->opStatus == RX)
            startRx();
        updateSpeaker(squelchOpen(status));
#endif
        sleepFor(0u, 5u);
    }
}

#endif