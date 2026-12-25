/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/OpMode_RTTY.hpp"

#include <cstring>

#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "protocols/data/rtty_sms.h"

OpMode_RTTY::OpMode_RTTY()
    : txStream(-1)
    , txPath(-1)
    , flushBlocks(0U)
    , txRunning(false)
    , messengerTx(false)
    , encoderFinished(false)
    , waitPttRelease(true)
#ifdef CONFIG_DATA_RX
    , rxStream(-1)
    , rxPath(-1)
#endif
{
}

OpMode_RTTY::~OpMode_RTTY()
{
    disable();
}

void OpMode_RTTY::enable()
{
    txRunning = false;
    messengerTx = false;
    encoderFinished = false;
    flushBlocks = 0U;
    waitPttRelease = !platform_getPttStatus();
#ifdef CONFIG_DATA_RX
    rxStream = -1;
    rxPath = -1;
#endif
}

void OpMode_RTTY::disable()
{
    stopTx();
#ifdef CONFIG_DATA_RX
    stopRx();
#endif
    radio_disableRtx();
    platform_ledOff(RED);
}

bool OpMode_RTTY::startTx(rtxStatus_t *const status, const bool messenger)
{
#ifdef CONFIG_DATA_RX
    stopRx();
#endif

    // The RTTY mode's own message, or the messenger's, always as an SMS
    const char *text = state.settings.rtty_text;
    size_t textLength = strnlen(text, sizeof(state.settings.rtty_text));
    uint32_t destination = state.settings.rtty_sms_destination;
    const bool sms = messenger || state.settings.rtty_sms_enabled;
#ifdef CONFIG_RTTY
    if (messenger) {
        text = state.messengerText;
        textLength = strnlen(text, sizeof(state.messengerText));
        destination = state.messengerDestination;
    }
#endif

    if (sms) {
        struct rtty_sms_packet packet = {};
        if ((textLength == 0U) || (textLength > RTTY_SMS_TEXT_MAX))
            return false;
        packet.source = state.settings.rtty_sms_source;
        packet.destination = destination;
        packet.sequence = state.settings.rtty_sms_sequence;
        packet.text_length = (uint8_t)textLength;
        memcpy(packet.text, text, textLength);
        packet.text[textLength] = '\0';
        if (!rtty_sms_encode(&packet, smsFrame, sizeof(smsFrame)))
            return false;
        text = smsFrame;
        textLength = RTTY_SMS_FRAME_SIZE;
    }

    if ((textLength == 0U) || (textLength >= sizeof(state.settings.rtty_text))
        || !rtty_encoder_init(&encoder, text, textLength, 48000U, 45450U, 2125U,
                              2295U, 12000U))
        return false;

    sampleBuffer = std::make_unique<stream_sample_t[]>(TX_BUFFER_SAMPLES);
    memset(sampleBuffer.get(), 0, TX_BUFFER_SAMPLES * sizeof(stream_sample_t));

    txPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (txPath < 0)
        return false;

    radio_enableTx();
    txStream = audioStream_start(txPath, sampleBuffer.get(), TX_BUFFER_SAMPLES,
                                 48000U, STREAM_OUTPUT | BUF_CIRC_DOUBLE);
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
#ifdef CONFIG_RTTY
    // The UI advances the sequence number when it sees this
    if (sms)
        status->rttySmsSent++;
#else
    (void)status;
#endif
    return true;
}

void OpMode_RTTY::updateTx(rtxStatus_t *const status)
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

        flushBlocks++;
        if (flushBlocks >= 2U) {
            finishTx(status);
            status->opStatus = OFF;
        }
        return;
    }

    const size_t generated = rtty_generate_samples(&encoder, idleBuffer,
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

void OpMode_RTTY::finishTx(rtxStatus_t *const status)
{
    if (messengerTx) {
        status->smsTxGeneration++;
        messengerTx = false;
    }
    stopTx();
}

void OpMode_RTTY::stopTx()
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
    messengerTx = false;
}

#ifdef CONFIG_DATA_RX
bool OpMode_RTTY::startRx()
{
    if (rxStream >= 0)
        return true;

    constexpr size_t RX_BLOCK_SAMPLES = 480U;
    rxPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    if (rxPath < 0)
        return false;

    rxBuffer = std::make_unique<stream_sample_t[]>(2U * RX_BLOCK_SAMPLES);
    memset(rxBuffer.get(), 0, 2U * RX_BLOCK_SAMPLES * sizeof(stream_sample_t));
    if (!rtty_decoder_init(&decoder, 24000U, 45450U, 2125U, 2295U)) {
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

void OpMode_RTTY::updateRx(rtxStatus_t *const status)
{
    if ((rxStream < 0) && !startRx())
        return;

    const dataBlock_t block = inputStream_getData(rxStream);
    if ((block.data == nullptr) || (block.len == 0U))
        return;

    char text[8];
    const size_t count = rtty_decode_samples(&decoder, block.data, block.len,
                                             text, sizeof(text));
    size_t length = 0U;
    while ((length < sizeof(status->rttyRxText))
           && (status->rttyRxText[length] != '\0'))
        length++;

    for (size_t i = 0;
         (i < count) && (length + 1U < sizeof(status->rttyRxText)); i++) {
        if ((text[i] != '\r') && (text[i] != '\n'))
            status->rttyRxText[length++] = text[i];
    }
    status->rttyRxText[length] = '\0';

    if (state.settings.rtty_sms_enabled && (length >= RTTY_SMS_FRAME_SIZE)) {
        for (size_t offset = 0U; offset + RTTY_SMS_FRAME_SIZE <= length;
             offset++) {
            struct rtty_sms_packet packet;
            if ((status->rttyRxText[offset] != 'S')
                || !rtty_sms_decode(status->rttyRxText + offset,
                                    RTTY_SMS_FRAME_SIZE, &packet))
                continue;

            if ((packet.destination == state.settings.rtty_sms_source)
                || (packet.destination == RTTY_SMS_BROADCAST)) {
                memcpy(status->rttyRxText, packet.text,
                       packet.text_length + 1U);
                status->smsRxSource = packet.source;
                status->smsRxDestination = packet.destination;
                status->smsRxTransport = SMS_TRANSPORT_RTTY;
                status->smsRxSourceCall[0] = '\0';
                status->smsRxDestinationCall[0] = '\0';
                memcpy(status->smsRxText, packet.text, packet.text_length + 1U);
                status->smsRxGeneration++;
                return;
            }
        }

        if (length >= sizeof(status->rttyRxText) - 1U) {
            memmove(status->rttyRxText, status->rttyRxText + 1U, length - 1U);
            status->rttyRxText[--length] = '\0';
        }
    }
}

void OpMode_RTTY::stopRx()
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

void OpMode_RTTY::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;

    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
#ifdef CONFIG_RTTY
        status->rttyRxText[0] = '\0';
#endif
    }

    const bool sendRequested = status->smsTxRequest == SMS_TX_REQUEST_RTTY;
    if (sendRequested)
        status->smsTxRequest = SMS_TX_REQUEST_NONE;

    const bool ptt = platform_getPttStatus();
    if (!ptt)
        waitPttRelease = true;

    if (!txRunning && (sendRequested || (ptt && waitPttRelease))
        && (rtx_txDisabled(status) == false)) {
        if (!sendRequested)
            waitPttRelease = false;
        if (startTx(status, sendRequested)) {
            messengerTx = sendRequested;
            status->opStatus = TX;
        } else if (sendRequested) {
            status->smsTxGeneration++;
        }
    } else if (!txRunning && sendRequested && rtx_txDisabled(status)) {
        status->smsTxGeneration++;
    }

    // TX disabled during a transmission, e.g. by a menu: stop now
    if (txRunning && rtx_txDisabled(status)) {
        finishTx(status);
        status->opStatus = OFF;
    }

    if (txRunning) {
        platform_ledOn(RED);
        updateTx(status);
    } else {
        platform_ledOff(RED);
#ifdef CONFIG_DATA_RX
        if (status->opStatus == RX)
            updateRx(status);
#endif
        sleepFor(0u, 5u);
    }
}