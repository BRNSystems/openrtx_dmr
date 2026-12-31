/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/ambe.h"
#include "core/dmr_codec.h"
#include "core/recorder.h"
#include "rtx/OpMode_NXDN.hpp"
#include <cstring>
#include <new>

#ifdef CONFIG_NXDN

using namespace NXDN;

/*
 * Hand a voice frame to the voice recorder.
 */
static void recordVoice(const ambe_t &ambe, const uint16_t source,
                        const uint16_t destination, const uint8_t flags)
{
#ifdef CONFIG_VOICE_RECORDER
    struct recCall call;

    memset(&call, 0, sizeof(call));
    call.srcId = source;
    call.dstId = destination;
    call.mode = OPMODE_NXDN;
    call.flags = flags;
    call.format = REC_FORMAT_AMBE;
    recorder_frame(&call, ambe.data());
#else
    (void)ambe;
    (void)source;
    (void)destination;
    (void)flags;
#endif
}

OpMode_NXDN::OpMode_NXDN()
    : rxAudioPath(-1)
    , rate(Rate::BPS_4800)
    , codecOk(false)
    , callActive(false)
    , callEnding(false)
{
}

OpMode_NXDN::~OpMode_NXDN()
{
    disable();
}

void OpMode_NXDN::enable()
{
    codecOk = (dmrCodec_init(&ambe_ops) == 0);
    callActive = false;
}

void OpMode_NXDN::disable()
{
    callActive = false;
    dmrCodec_stop();
    dmrCodec_terminate();
    codecOk = false;
    audioPath_release(rxAudioPath);
    rxAudioPath = -1;
    receiver.reset();
    radio_disableRtx();
    rtx_ledOff(GREEN);
    rtx_ledOff(RED);
}

void OpMode_NXDN::update(rtxStatus_t *const status, const bool newCfg)
{
    if (newCfg) {
        const Rate wanted = static_cast<Rate>(status->nxdnRate);
        if ((wanted != rate) && (status->opStatus == RX)) {
            stopReceiver(status);
            status->opStatus = OFF;
        }
        if (status->opStatus != TX)
            rate = wanted;
    }

    switch (status->opStatus) {
        case OFF:
            offState(status);
            break;
        case RX:
            rxState(status);
            break;
        default:
            break;
    }

    if (callActive)
        rtx_ledOn(GREEN);
    else
        rtx_ledOff(GREEN);
}

void OpMode_NXDN::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

    receiver.reset(new (std::nothrow) Receiver(rate));
    if (!receiver || (receiver->baseband.start() != 0)) {
        receiver.reset();
        sleepFor(0, 30);
        return;
    }

    radio_enableRx();
    status->opStatus = RX;
}

void OpMode_NXDN::rxState(rtxStatus_t *const status)
{
    const dataBlock_t block = receiver->baseband.read();

    for (size_t i = 0; (block.data != NULL) && (i < block.len); i++) {
        if (receiver->demodulator.sample(block.data[i]))
            takeFrame(status);
    }

    status->rxActivity = receiver->demodulator.isLocked();

    // Ended or lost: let the decoder play what is queued, then stop
    const bool gone = callEnding || !receiver->demodulator.isReceiving();
    if (callActive && gone && (dmrCodec_queued() == 0))
        endCall(status);
}

void OpMode_NXDN::takeFrame(rtxStatus_t *const status)
{
    FrameDecoder &decoder = receiver->decoder;

    switch (
        decoder.decode(receiver->demodulator.frame(), status->nxdnRanWanted)) {
        case FrameDecoder::Event::CALL: {
            const Call &call = decoder.call();
            callActive = true;
            callEnding = false;
            status->nxdnRxSrc = call.source;
            status->nxdnRxDst = call.destination;
            status->nxdnRxType = static_cast<uint8_t>(call.type);
            status->nxdnRxCipher = static_cast<uint8_t>(call.cipher);
            status->nxdnRxEmergency = call.emergency;
            status->nxdnRxFullRate = call.fullRate;
            status->nxdnRxRan = decoder.ran();
            status->nxdnRxActive = 1;
            playVoice(status);
            break;
        }
        case FrameDecoder::Event::END:
            callEnding = callActive;
            break;
        default:
            break;
    }
}

void OpMode_NXDN::playVoice(const rtxStatus_t *const status)
{
    const FrameDecoder &decoder = receiver->decoder;

    if ((decoder.voices() == 0) || (codecOk == false))
        return;

    if (rxAudioPath < 0)
        rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
    const bool open = (audioPath_getStatus(rxAudioPath) == PATH_OPEN);
    if (open && (dmrCodec_running() == false))
        dmrCodec_startDecode(rxAudioPath);

    for (size_t i = 0; i < decoder.voices(); i++) {
        ambe_t ambe;
        decoder.voice(i, ambe);
        recordVoice(ambe, status->nxdnRxSrc, status->nxdnRxDst, REC_FLAG_RX);
        if (open)
            dmrCodec_pushFrame(ambe.data());
    }
}

void OpMode_NXDN::endCall(rtxStatus_t *const status)
{
    callActive = false;
    callEnding = false;
    dmrCodec_stop();
    audioPath_release(rxAudioPath);
    rxAudioPath = -1;
    if (receiver)
        receiver->decoder.reset();
    status->nxdnRxActive = 0;
}

void OpMode_NXDN::stopReceiver(rtxStatus_t *const status)
{
    endCall(status);
    receiver.reset();
    status->rxActivity = 0;
}

#endif // CONFIG_NXDN
