/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/OpMode_POCSAG.hpp"

#include <cstring>
#include <new>

#include "core/pocsag_rx.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"

#ifndef CONFIG_POCSAG_TX_AMPLITUDE
#define CONFIG_POCSAG_TX_AMPLITUDE 12000
#endif

#ifndef CONFIG_POCSAG_TX_INVERTED
#define CONFIG_POCSAG_TX_INVERTED 0
#endif

// Transmitter pre-compensation, see pocsag_modulator_set_compensation()
#ifndef CONFIG_POCSAG_TX_COMP_GAIN
#define CONFIG_POCSAG_TX_COMP_GAIN 0
#endif

#ifndef CONFIG_POCSAG_TX_COMP_TAU_US
#define CONFIG_POCSAG_TX_COMP_TAU_US 0
#endif

// The stock voice band audio has no level of 0 Hz, which FLEX needs
#ifdef CONFIG_RX_TAP_I2S
static constexpr bool FLEX_POSSIBLE = false;
#else
static constexpr bool FLEX_POSSIBLE = true;
#endif

OpMode_POCSAG::OpMode_POCSAG()
    : txStream(-1)
    , txPath(-1)
    , flushBlocks(0U)
    , txRunning(false)
    , messengerTx(false)
    , encoderFinished(false)
#ifdef CONFIG_DATA_RX
    , pageWait(0U)
    , rxStream(-1)
    , rxPath(-1)
#endif
{
}

OpMode_POCSAG::~OpMode_POCSAG()
{
    disable();
}

void OpMode_POCSAG::enable()
{
    txRunning = false;
    messengerTx = false;
    encoderFinished = false;
    flushBlocks = 0U;
#ifdef CONFIG_DATA_RX
    rxStream = -1;
    rxPath = -1;
#endif
}

void OpMode_POCSAG::disable()
{
    stopTx();
#ifdef CONFIG_DATA_RX
    stopRx();
#endif
    radio_disableRtx();
    rtx_ledOff(RED);
}

bool OpMode_POCSAG::startTx()
{
#ifdef CONFIG_DATA_RX
    stopRx();
#endif
    size_t frameSize = 0U;
    // An unknown rate is sent at 1200 baud, the setting left as it is
    uint16_t baud = state.settings.pocsag_baud;
    if ((baud != 512U) && (baud != 1200U) && (baud != 2400U))
        baud = 1200U;

    // The messenger's page
#ifdef CONFIG_POCSAG
    const uint32_t ric = state.messengerDestination;
    const char *text = state.messengerText;
#else
    const uint32_t ric = 0U;
    const char *text = "";
#endif
    if (text[0] == '\0')
        return false;

    frame = std::make_unique<uint8_t[]>(POCSAG_MAX_FRAME_SIZE);
    if (!pocsag_encode(ric, text, frame.get(), POCSAG_MAX_FRAME_SIZE,
                       &frameSize)) {
        frame.reset();
        return false;
    }

    const uint32_t sampleRate = TX_SAMPLE_RATE;
    const int16_t amplitude = CONFIG_POCSAG_TX_AMPLITUDE;
    if (!pocsag_modulator_init(&modulator, frame.get(), frameSize, sampleRate,
                               baud, amplitude, CONFIG_POCSAG_TX_INVERTED)) {
        frame.reset();
        return false;
    }

    pocsag_modulator_set_compensation(&modulator, CONFIG_POCSAG_TX_COMP_GAIN,
                                      CONFIG_POCSAG_TX_COMP_TAU_US);

    sampleBuffer = std::make_unique<stream_sample_t[]>(TX_BUFFER_SAMPLES);
    memset(sampleBuffer.get(), 0, TX_BUFFER_SAMPLES * sizeof(stream_sample_t));

    txPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (txPath < 0) {
        sampleBuffer.reset();
        frame.reset();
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
        frame.reset();
        return false;
    }

    txRunning = true;
    encoderFinished = false;
    flushBlocks = 0U;
    return true;
}

void OpMode_POCSAG::updateTx(rtxStatus_t *const status)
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

    const size_t generated = pocsag_modulator_generate(&modulator, idleBuffer,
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

void OpMode_POCSAG::finishTx(rtxStatus_t *const status)
{
    if (messengerTx) {
        status->smsTxGeneration++;
        messengerTx = false;
    }
    stopTx();
}

void OpMode_POCSAG::stopTx()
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
    frame.reset();
    txRunning = false;
    messengerTx = false;
}

#ifdef CONFIG_DATA_RX
bool OpMode_POCSAG::startRx()
{
    if (rxStream >= 0)
        return true;

#ifdef CONFIG_RX_TAP_I2S
    // The stock voice band audio does not carry 2400 baud (0 means 1200)
    if (state.settings.pocsag_baud > 1200U)
        return false;
#endif

    constexpr size_t RX_BLOCK_SAMPLES = 480U;
    rxPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    if (rxPath < 0)
        return false;

    rxBuffer = std::make_unique<stream_sample_t[]>(2U * RX_BLOCK_SAMPLES);
    memset(rxBuffer.get(), 0, 2U * RX_BLOCK_SAMPLES * sizeof(stream_sample_t));

    const uint16_t baud = state.settings.pocsag_baud == 0U ?
                              1200U :
                              state.settings.pocsag_baud;
    if (!pocsag_demodulator_init(&demodulator, 24000U, baud)) {
        audioPath_release(rxPath);
        rxPath = -1;
        rxBuffer.reset();
        return false;
    }

    rxStream = audioStream_start(rxPath, rxBuffer.get(), 2U * RX_BLOCK_SAMPLES,
                                 24000U, STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (rxStream < 0) {
        audioPath_release(rxPath);
        rxPath = -1;
        rxBuffer.reset();
        return false;
    }

    return true;
}

void OpMode_POCSAG::selectPagers()
{
    if (!FLEX_POSSIBLE || (state.settings.pagerRx == PAGER_RX_POCSAG))
        flex.reset();
    else if (flex == nullptr)
        flex.reset(new (std::nothrow) FlexReceiver());
}

bool OpMode_POCSAG::takePage(rtxStatus_t *const status,
                             const struct pocsag_address &address,
                             const bool isFlex, const char *text)
{
    const uint32_t ric = address.ric;
    if (!pocsagRx_filter(state.settings.pocsagRicFilter,
                         state.settings.pocsag_own_ric, ric))
        return false;

    struct pocsagPage page;
    memset(&page, 0, sizeof(page));
    page.ric = ric;
    page.function = address.function;
    page.wrong = address.wrong;
    page.cut = address.cut;
    page.heardAt = (uint32_t)getTick();
    page.flex = isFlex;
    page.time = state.time;
    strncpy(page.text, text, sizeof(page.text) - 1U);
    // A copy is not shown again, unless it brings a better text
    if (pocsagRx_logPage(&page, state.settings.pocsagCopies)
        == POCSAG_COPY_AGAIN)
        return false;

    strncpy(status->pocsagRxText, text, sizeof(status->pocsagRxText) - 1U);
    status->pocsagRxText[sizeof(status->pocsagRxText) - 1U] = '\0';
    status->smsRxSource = 0U;
    status->smsRxDestination = ric;
    status->smsRxTransport = isFlex ? SMS_TRANSPORT_FLEX :
                                      SMS_TRANSPORT_POCSAG;
    status->smsRxSourceCall[0] = '\0';
    status->smsRxDestinationCall[0] = '\0';
    strncpy(status->smsRxText, text, sizeof(status->smsRxText) - 1U);
    status->smsRxText[sizeof(status->smsRxText) - 1U] = '\0';
    status->smsRxGeneration++;
    return true;
}

void OpMode_POCSAG::updateRx(rtxStatus_t *const status)
{
    if ((rxStream < 0) && !startRx())
        return;

    const dataBlock_t block = inputStream_getData(rxStream);
    if ((block.data == nullptr) || (block.len == 0U))
        return;

    selectPagers();
    if (!FLEX_POSSIBLE || (state.settings.pagerRx != PAGER_RX_FLEX)) {
        struct pocsag_address address = {};
        char message[POCSAG_MAX_MESSAGE_LENGTH + 1U];
        if (pocsag_demodulator_process(&demodulator, block.data, block.len,
                                       &address, message, sizeof(message)))
            takePage(status, address, false, message);
    }

    if (flex == nullptr)
        return;

    flex->update(block.data, block.len);
    if (pageWait > 0U) {
        pageWait--;
        return;
    }

    // One at a time: the UI takes only the last one
    struct flexPage page;
    while (flex->nextPage(&page)) {
        const struct pocsag_address address = { page.capcode, page.type, 0,
                                                false };
        if (takePage(status, address, true, page.text)) {
            pageWait = PAGE_BLOCKS;
            break;
        }
    }
}

void OpMode_POCSAG::stopRx()
{
    if (rxStream >= 0) {
        audioStream_terminate(rxStream);
        rxStream = -1;
    }
    if (rxPath >= 0) {
        audioPath_release(rxPath);
        rxPath = -1;
    }
    rxBuffer.reset();
    flex.reset();
}
#endif

void OpMode_POCSAG::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
#ifdef CONFIG_POCSAG
        status->pocsagRxText[0] = '\0';
#endif
    }

    const bool sendRequested = status->smsTxRequest == SMS_TX_REQUEST_POCSAG;
    if (sendRequested)
        status->smsTxRequest = SMS_TX_REQUEST_NONE;

    // Only the messenger's pages are sent: PTT is the UI's, which opens
    // the compose screen or sends the last page again
    if (!txRunning && sendRequested && !rtx_ownTxDisabled(status, false)) {
        if (startTx()) {
            messengerTx = true;
            status->opStatus = TX;
        } else {
            status->smsTxGeneration++;
        }
    } else if (!txRunning && sendRequested
               && rtx_ownTxDisabled(status, false)) {
        status->smsTxGeneration++;
    }

    // TX disabled during a transmission, e.g. by a menu: stop now
    if (txRunning && rtx_ownTxDisabled(status, false)) {
        finishTx(status);
        status->opStatus = OFF;
    }

    if (txRunning) {
        rtx_ledOn(RED);
        updateTx(status);
    } else {
        rtx_ledOff(RED);
#ifdef CONFIG_DATA_RX
        if (status->opStatus == RX)
            updateRx(status);
#endif
        sleepFor(0u, 5u);
    }
}