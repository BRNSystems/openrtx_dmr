/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/dmr_codec.h"
#include "core/ambe.h"
#include "core/codec2_dmr.h"
#include "rtx/OpMode_DMR.hpp"
#include <string.h>
#include <errno.h>

/*
 * Frames moved per update, between the codec and the link layer: more than
 * the 3 frames of one 60 ms burst, so the queues never fall behind.
 */
static constexpr int FRAMES_PER_UPDATE = 6;

OpMode_DMR::OpMode_DMR() : OpMode_DMR(&ambe_ops, DMR_FID_ETSI)
{
}

OpMode_DMR::OpMode_DMR(const struct vocoder_ops *vocoder, const uint8_t fid)
    : vocoder(vocoder)
    , fid(fid)
    , callSeq(0)
    , rxAudioPath(-1)
    , txAudioPath(-1)
    , radioState(DMR_RADIO_RX)
    , linkOk(false)
    , codecOk(false)
    , transmitting(false)
    , callActive(false)
    , rxSynced(false)
    , encoderStarts(0)
{
}

OpMode_DMR::~OpMode_DMR()
{
    disable();
}

void OpMode_DMR::enable()
{
    /*
     * No printf here or anywhere else in this OpMode, even in debug builds:
     * it runs on the rtx thread, whose 512 byte stack printf overflows. The
     * link layer's debug thread reports instead.
     */
    codecOk = (dmrCodec_init(vocoder) == 0);
    linkOk = (dmr_enable() == 0);
    callSeq = 0; // dmr_enable() clears the call info
    radioState = DMR_RADIO_RX;
    transmitting = false;
    callActive = false;
    rxSynced = false;
}

void OpMode_DMR::disable()
{
    stopTxAudio();
    stopRxAudio();

    if (linkOk)
        dmr_disable();

    radio_disableRtx();
    dmrCodec_terminate();

    linkOk = false;
    codecOk = false;
    transmitting = false;
    callActive = false;
    platform_ledOff(GREEN);
    platform_ledOff(RED);
}

void OpMode_DMR::update(rtxStatus_t *const status, const bool newCfg)
{
    if (linkOk == false) {
        sleepFor(0, 30);
        return;
    }

    if (newCfg || (status->opStatus == OFF))
        configure(status);

    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    followRadioState(status);
    txState(status);
    rxState(status);

    if (radioState == DMR_RADIO_TX)
        platform_ledOn(RED);
    else
        platform_ledOff(RED);

    // Green as in OpenGD77: on while locked on a DMR signal, off in TX
    bool receiving = (radioState != DMR_RADIO_TX) && (callActive || rxSynced);
    if (receiving)
        platform_ledOn(GREEN);
    else
        platform_ledOff(GREEN);

    sleepFor(0, 5);
}

bool OpMode_DMR::isOwnVoice(const uint8_t rxFid) const
{
    return rxFid != CODEC2_DMR_FID;
}

bool OpMode_DMR::rxSquelchOpen()
{
    return callActive;
}

void OpMode_DMR::configure(const rtxStatus_t *const status)
{
    struct dmrConfig cfg;

    cfg.ownId = status->dmrOwnId;
    cfg.dstId = status->dmrDstId;
    cfg.colorCode = status->dmrColorCode;
    cfg.timeslot = (status->dmrTimeslot == 2) ? 2 : 1;
    cfg.privateCall = status->dmrPrivate;
    cfg.repeater = (status->rxFrequency != status->txFrequency);
    cfg.tgFilter = status->dmrTgFilter;
    cfg.ccAny = status->dmrCcAny;
    cfg.rxGroupSize = 0;
    cfg.fid = fid;

    if (status->dmrRxGroup != NULL) {
        size_t size = status->dmrRxGroupSize;
        if (size > DMR_RX_GROUP_SIZE)
            size = DMR_RX_GROUP_SIZE;

        memcpy(cfg.rxGroup, status->dmrRxGroup, size * sizeof(uint32_t));
        cfg.rxGroupSize = size;
    }

    dmr_configure(&cfg);
}

void OpMode_DMR::followRadioState(rtxStatus_t *const status)
{
    enum dmrRadioState wanted = dmr_radioState();
    if (wanted == radioState)
        return;

    if ((wanted == DMR_RADIO_TX) && (status->txDisable == 0)) {
        radio_enableTx();
        dmr_armPa(true);
        status->opStatus = TX;
    } else {
        dmr_armPa(false);
        radio_enableRx();
        status->opStatus = RX;
    }

    radioState = wanted;
}

void OpMode_DMR::rxState(rtxStatus_t *const status)
{
    struct dmrCallInfo info;
    uint8_t frame[DMR_VOICE_FRAME_BYTES];

    dmr_getCallInfo(&info);
    status->dmrRxSrc = info.srcId;
    status->dmrRxDst = info.dstId;
    status->dmrRxActive = info.active;
    status->dmrRxCc = info.colorCode;
    status->dmrRxPrivate = info.privateCall;
    callActive = info.active;
    rxSynced = info.synced;

    /*
     * A new call: restart the decoder, which resets the vocoder state and
     * drops the audio still queued from the previous call (OpenGD77
     * codecInit() on every RX start). Restarted just below.
     */
    if (info.callSeq != callSeq) {
        callSeq = info.callSeq;
        if (transmitting == false)
            dmrCodec_stop();
    }

    // A call carrying another vocoder is shown, but not played
    bool play = info.active && isOwnVoice(info.fid);

    if (play && (transmitting == false) && codecOk) {
        if (audioPath_getStatus(rxAudioPath) != PATH_OPEN)
            rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);

        if ((audioPath_getStatus(rxAudioPath) == PATH_OPEN)
            && (dmrCodec_running() == false))
            dmrCodec_startDecode(rxAudioPath);
    }

    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        if (dmr_popRxFrame(frame) < 0)
            break;

        if (play && dmrCodec_running() && (transmitting == false))
            dmrCodec_pushFrame(frame);
    }

    // Call over and queued audio played: close the speaker path
    if ((play == false) && (transmitting == false) && (dmrCodec_queued() == 0))
        stopRxAudio();
}

void OpMode_DMR::txState(rtxStatus_t *const status)
{
    uint8_t frame[DMR_VOICE_FRAME_BYTES];
    bool ptt = platform_getPttStatus();
    bool canTx = codecOk && (status->txDisable == 0) && (status->dmrOwnId != 0);

    if (ptt && canTx && (transmitting == false) && (dmr_txActive() == false)) {
        stopRxAudio();
        txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
        dmr_startTx();
        transmitting = true;
        encoderStarts = 0;
    }

    if (transmitting == false)
        return;

    /*
     * Start the encoder once the link layer is transmitting: on radios where
     * the microphone comes over I2S, the HR_C6000 only clocks it after the
     * vocoder encode has been started. Retried if the stream fails to start.
     */
    if ((dmrCodec_running() == false) && (dmr_radioState() == DMR_RADIO_TX)
        && (audioPath_getStatus(txAudioPath) == PATH_OPEN)) {
        dmrCodec_startEncode(txAudioPath);
        encoderStarts++;
    }

    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        if (dmrCodec_popFrame(frame) < 0)
            break;

        dmr_pushTxFrame(frame);
    }

    if ((ptt == false) || dmr_txFailed() || (status->txDisable != 0)) {
        dmr_stopTx();
        stopTxAudio();
        transmitting = false;
    }
}

void OpMode_DMR::stopRxAudio()
{
    if (audioPath_getStatus(rxAudioPath) == PATH_CLOSED)
        return;

    dmrCodec_stop();
    audioPath_release(rxAudioPath);
    rxAudioPath = -1;
}

void OpMode_DMR::stopTxAudio()
{
    if (audioPath_getStatus(txAudioPath) == PATH_CLOSED)
        return;

    dmrCodec_stop();
    audioPath_release(txAudioPath);
    txAudioPath = -1;
}
