/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_CW

#include "rtx/OpMode_CW.hpp"

#include <cmath>
#include <cstring>

#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "protocols/data/cw.h"

OpMode_CW::OpMode_CW() : pulseCount(0U), transmitting(false), carrierTx(true)
{
    txStream = -1;
    txPath = -1;
    pulseIndex = 0U;
    pulseSamplesRemaining = 0U;
    tonePhase = 0U;
    tonePhaseStep =
        (uint32_t)(4294967296.0 * CW_DEFAULT_TONE_HZ / TX_SAMPLE_RATE);
    carrierReadyAt = 0;
    carrierPending = false;
    messengerTx = false;
    flushBlocks = 0U;
    job = TxJob::CW;
    encoderFinished = false;
#ifdef CONFIG_DATA_RX
    rxStream = -1;
    rxPath = -1;
#endif
}

OpMode_CW::~OpMode_CW()
{
    disable();
}

void OpMode_CW::enable()
{
    transmitting = false;
    encoderFinished = false;
    flushBlocks = 0U;
}

void OpMode_CW::disable()
{
    stopTx();
#ifdef CONFIG_DATA_RX
    stopRx();
#endif
    radio_disableRtx();
    rtx_ledOff(RED);
}

bool OpMode_CW::startTx(const TxJob txJob, const char *text)
{
#ifdef CONFIG_DATA_RX
    stopRx();
#endif
    const size_t textLength = strnlen(text, CW_MAX_TEXT_LENGTH + 1U);

    // Hellschreiber and DTMF: audio only, generated as it goes
    job = txJob;
    if (job == TxJob::HELL) {
        hell_init(&hell, text, textLength, TX_SAMPLE_RATE);
        carrierTx = false;
        return startAudioTx();
    }
    if (job == TxJob::DTMF) {
        if (!dtmf_init(&dtmf, text, textLength, TX_SAMPLE_RATE))
            return false;
        carrierTx = false;
        return startAudioTx();
    }

    if (job == TxJob::SELCALL) {
        if (!selcall_valid(text, textLength)
            || !selcall_startCall(&selcall, state.settings.selcallStd, text,
                                  TX_SAMPLE_RATE))
            return false;
        carrierTx = false;
        return startAudioTx();
    }

    const size_t capacity = CW_MAX_TEXT_LENGTH * 13U;
    pulses = std::make_unique<struct ook_pulse[]>(capacity);
    if (!cw_encode(text, textLength, state.settings.cw_wpm, pulses.get(),
                   capacity, &pulseCount)) {
        pulses.reset();
        pulseCount = 0U;
        return false;
    }

    carrierTx = state.settings.cw_keying != CW_KEYING_AUDIO;
    if (carrierTx) {
        radio_enableTx();
        carrierReadyAt = getTick() + state.settings.pulse_pa_lead_ms;
        carrierPending = true;
        transmitting = true;
        return true;
    }

    return startAudioTx();
}

bool OpMode_CW::startAudioTx()
{
    sampleBuffer = std::make_unique<stream_sample_t[]>(TX_BUFFER_SAMPLES);
    memset(sampleBuffer.get(), 0, TX_BUFFER_SAMPLES * sizeof(stream_sample_t));
    txPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (txPath < 0) {
        sampleBuffer.reset();
        pulses.reset();
        pulseCount = 0U;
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
        pulses.reset();
        pulseCount = 0U;
        return false;
    }

    pulseIndex = 0U;
    pulseSamplesRemaining = 0U;
    tonePhase = 0U;
    encoderFinished = false;
    flushBlocks = 0U;
    transmitting = true;
    return true;
}

void OpMode_CW::updateTx(rtxStatus_t *const status)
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

    size_t generated;
    if (job == TxJob::HELL)
        generated = hell_render(&hell, idleBuffer, TX_BLOCK_SAMPLES);
    else if (job == TxJob::DTMF)
        generated = dtmf_render(&dtmf, idleBuffer, TX_BLOCK_SAMPLES);
    else if (job == TxJob::SELCALL)
        generated = selcall_render(&selcall, idleBuffer, TX_BLOCK_SAMPLES);
    else
        generated = renderCw(idleBuffer);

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

/*
 * The next block of the Morse message: the tone keyed by the pulses.
 */
size_t OpMode_CW::renderCw(stream_sample_t *idleBuffer)
{
    size_t generated = 0U;
    while ((generated < TX_BLOCK_SAMPLES) && (pulseIndex < pulseCount)) {
        if (pulseSamplesRemaining == 0U) {
            pulseSamplesRemaining =
                (uint32_t)(((uint64_t)pulses[pulseIndex].duration_us
                                * TX_SAMPLE_RATE
                            + 500000U)
                           / 1000000U);
            if (pulseSamplesRemaining == 0U)
                pulseSamplesRemaining = 1U;
        }

        if (pulses[pulseIndex].carrier_on) {
            const float phase =
                (float)((double)tonePhase
                        * (2.0 * 3.14159265358979323846 / 4294967296.0));
            idleBuffer[generated] = (stream_sample_t)(10000.0f * sinf(phase));
            tonePhase += tonePhaseStep;
        } else {
            idleBuffer[generated] = 0;
        }

        generated++;
        if (--pulseSamplesRemaining == 0U)
            pulseIndex++;
    }

    return generated;
}

void OpMode_CW::stopTx()
{
    if (txStream >= 0) {
        audioStream_terminate(txStream);
        txStream = -1;
    }
    if (txPath >= 0) {
        audioPath_release(txPath);
        txPath = -1;
    }
    if (transmitting)
        radio_disableRtx();
    sampleBuffer.reset();
    pulses.reset();
    pulseCount = 0U;
    carrierPending = false;
    transmitting = false;
}

#ifdef CONFIG_DATA_RX
bool OpMode_CW::startRx()
{
    if (rxStream >= 0)
        return true;

    constexpr size_t RX_BLOCK_SAMPLES = 480U;
    rxPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    if (rxPath < 0)
        return false;

    rxBuffer = std::make_unique<stream_sample_t[]>(2U * RX_BLOCK_SAMPLES);
    memset(rxBuffer.get(), 0, 2U * RX_BLOCK_SAMPLES * sizeof(stream_sample_t));
    const uint8_t wordsPerMinute = (state.settings.cw_wpm >= 5U)
                                        && (state.settings.cw_wpm <= 60U) ?
                                       state.settings.cw_wpm :
                                       20U;
    if (!cw_decoder_init(&decoder, 24000U, wordsPerMinute,
                         CW_DEFAULT_TONE_HZ)) {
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

void OpMode_CW::updateRx(rtxStatus_t *const status)
{
    if ((rxStream < 0) && !startRx())
        return;

    const dataBlock_t block = inputStream_getData(rxStream);
    if ((block.data == nullptr) || (block.len == 0U))
        return;

    char text[16];
    const size_t count = cw_decoder_process(&decoder, block.data, block.len,
                                            text, sizeof(text));
    static constexpr size_t MAX = sizeof(status->cwRxText) - 1U;
    size_t length = strnlen(status->cwRxText, MAX);
    // When it is full the oldest characters go
    if ((length + count) > MAX) {
        const size_t drop = length + count - MAX;
        memmove(status->cwRxText, status->cwRxText + drop, length - drop);
        length -= drop;
    }
    memcpy(status->cwRxText + length, text, count);
    status->cwRxText[length + count] = '\0';
}

void OpMode_CW::stopRx()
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
}
#endif

void OpMode_CW::setCarrierKeying(rtxStatus_t *const status, const bool carrier)
{
    if (status->cwCarrierKeying == carrier)
        return;

    // The radio sets its modulation from this flag
    status->cwCarrierKeying = carrier;
    radio_updateConfiguration();
}

void OpMode_CW::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    // The messenger sends the message as CW, Hellschreiber, DTMF or 5-tone
    TxJob requestedJob = TxJob::CW;
    if (status->smsTxRequest == SMS_TX_REQUEST_HELL)
        requestedJob = TxJob::HELL;
    else if (status->smsTxRequest == SMS_TX_REQUEST_DTMF)
        requestedJob = TxJob::DTMF;
    else if (status->smsTxRequest == SMS_TX_REQUEST_SELCALL)
        requestedJob = TxJob::SELCALL;

    const bool sendRequested = (status->smsTxRequest == SMS_TX_REQUEST_CW)
                            || (status->smsTxRequest == SMS_TX_REQUEST_HELL)
                            || (status->smsTxRequest == SMS_TX_REQUEST_DTMF)
                            || (status->smsTxRequest == SMS_TX_REQUEST_SELCALL);
    if (sendRequested)
        status->smsTxRequest = SMS_TX_REQUEST_NONE;

    // Only the messenger's messages are sent: PTT is the UI's, which opens
    // the compose screen or sends the last message again
    if (!transmitting && sendRequested && !rtx_ownTxDisabled(status, false)) {
        // Hellschreiber and DTMF are audio, whatever the CW keying setting
        const bool keyed = state.settings.cw_keying != CW_KEYING_AUDIO;
        setCarrierKeying(status, (requestedJob == TxJob::CW) && keyed);
#ifdef CONFIG_CW
        const char *text = state.messengerText;
#else
        const char *text = "";
#endif
        if (startTx(requestedJob, text)) {
            messengerTx = true;
            status->opStatus = TX;
        } else {
            status->smsTxGeneration++;
        }
    } else if (!transmitting && sendRequested) {
        status->smsTxGeneration++;
    }

    // TX disabled during a transmission, e.g. by a menu: stop now
    if (transmitting && rtx_ownTxDisabled(status, false)) {
        stopTx();
        status->opStatus = OFF;
    }

    if (transmitting && carrierTx) {
        if (carrierPending && (getTick() >= carrierReadyAt)) {
            carrierPending = false;
            if (radio_ookTransmit(pulses.get(), pulseCount) < 0) {
                stopTx();
                status->opStatus = OFF;
            }
        } else if (!carrierPending && !radio_ookActive()) {
            stopTx();
            status->opStatus = OFF;
        }
    } else if (transmitting) {
        updateTx(status);
    } else if (state.settings.cw_keying == CW_KEYING_AUDIO) {
#ifdef CONFIG_DATA_RX
        updateRx(status);
#endif
    }

    if (!transmitting)
        setCarrierKeying(status, state.settings.cw_keying != CW_KEYING_AUDIO);

    if (messengerTx && !transmitting) {
        messengerTx = false;
        status->smsTxGeneration++;
    }

    if (transmitting)
        rtx_ledOn(RED);
    else
        rtx_ledOff(RED);

    if (!transmitting || carrierTx)
        sleepFor(0u, 5u);
}

#endif
