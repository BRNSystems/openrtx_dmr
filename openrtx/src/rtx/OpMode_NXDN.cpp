/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "core/ambe.h"
#include "core/dmr_codec.h"
#include "core/hostlink.h"
#include "core/recorder.h"
#include "core/trace.h"
#include "rtx/OpMode_NXDN.hpp"
#include <cstring>
#include <new>

#ifdef CONFIG_NXDN

using namespace NXDN;

/*
 * Wait for the vocoder: a poll every 5 ms, up to five frames of 80 ms.
 */
static constexpr uint32_t VOICE_POLL_MS = 5;
static constexpr uint32_t VOICE_TIMEOUT_POLLS = 80;

/*
 * Bit synchronisation before the preamble, table 4.4-1: symbols, 100 ms, which
 * is also the head start of the vocoder.
 */
static constexpr size_t BIT_SYNC_4800 = 240;
static constexpr size_t BIT_SYNC_9600 = 480;
static constexpr std::array<int8_t, PREAMBLE_SYMBOLS> PREAMBLE = {
    3, 3, 3, -3, 3, -3, 3, 3, -3, -3, -3, 3,
};

/*
 * Symbols for the shaping filter to end with.
 */
static constexpr size_t TAIL_SYMBOLS = 9;

#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
static constexpr bool TX_INVERTED = true; // As M17
#else
static constexpr bool TX_INVERTED = false;
#endif

/*
 * The PTT of live speech: the key, or the PC's over the host link.
 */
static bool livePtt()
{
#ifdef CONFIG_HOSTLINK
    return platform_getPttStatus() || hostlink_ptt();
#else
    return platform_getPttStatus();
#endif
}

/*
 * Whether a call may be started: PTT, no inhibit, and an own ID to send.
 */
static bool txWanted(const rtxStatus_t *const status)
{
    return livePtt() && (rtx_txDisabled(status) == false)
        && (status->nxdnOwnId != 0);
}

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
    , txAudioPath(-1)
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
    audioPath_release(txAudioPath);
    rxAudioPath = -1;
    txAudioPath = -1;
    receiver.reset();
    transmitter.reset();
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
        case TX:
            txState(status);
            break;
        default:
            break;
    }

    if (status->opStatus == TX)
        rtx_ledOn(RED);
    else
        rtx_ledOff(RED);
    if (callActive)
        rtx_ledOn(GREEN);
    else
        rtx_ledOff(GREEN);
}

void OpMode_NXDN::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

    if (codecOk && txWanted(status) && startTransmission(status)) {
        status->opStatus = TX;
        return;
    }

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

    if (codecOk && txWanted(status)) {
        stopReceiver(status);
        status->opStatus = OFF;
    }
}

void OpMode_NXDN::txState(rtxStatus_t *const status)
{
    std::array<ambe_t, 4> voice;
    FrameEncoder &encoder = transmitter->encoder;
    bool more = livePtt() && (rtx_overDisabled(status) == false);

    if (more && encoder.wantsVoice())
        more = popVoice(voice);
    if (more) {
        for (size_t i = 0; encoder.wantsVoice() && (i < voice.size()); i++)
            recordVoice(voice[i], status->nxdnOwnId, status->nxdnDstId,
                        REC_FLAG_TX);
        encoder.encodeNext(transmitter->frame, voice);
        sendFrame();
        return;
    }

    stopTransmission(true);
    status->opStatus = OFF;
}

bool OpMode_NXDN::startTransmission(const rtxStatus_t *const status)
{
    FrameEncoder::Config config = {};
    config.source = status->nxdnOwnId;
    config.destination = status->nxdnDstId;
    config.ran = status->nxdnRan;
    config.rate = rate;
    config.individual = (status->nxdnPrivate != 0);

    transmitter.reset(new (std::nothrow) Transmitter(rate));
    if (!transmitter)
        return false;

    txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
    if (dmrCodec_startEncode(txAudioPath) != 0) {
        trace_event("nxdn: no voice encoder");
        stopTransmission(false);
        return false;
    }

    radio_enableTx();
    if (transmitter->baseband.start(TX_INVERTED) != 0) {
        stopTransmission(false);
        radio_disableRtx();
        return false;
    }

    const size_t length = (rate == Rate::BPS_4800) ? BIT_SYNC_4800 :
                                                     BIT_SYNC_9600;
    for (size_t i = 0; i < length; i++)
        sendSymbol(((i % 4) < 2) ? 3 : -3);
    for (const int8_t symbol : PREAMBLE)
        sendSymbol(symbol);

    transmitter->encoder.start(config);
    transmitter->encoder.encodeHeader(transmitter->frame);
    sendFrame();
    return true;
}

void OpMode_NXDN::stopTransmission(const bool finish)
{
    // The codec after the baseband, which must not run dry
    if (finish) {
        transmitter->encoder.encodeEnd(transmitter->frame);
        sendFrame();
        for (size_t i = 0; i < TAIL_SYMBOLS; i++)
            sendSymbol(0);
        transmitter->baseband.stop();
    }

    dmrCodec_stop();
    audioPath_release(txAudioPath);
    txAudioPath = -1;
    transmitter.reset();
}

void OpMode_NXDN::sendSymbol(const int8_t symbol)
{
    Shaper &shaper = transmitter->shaper;

    shaper.input(symbol);
    for (size_t i = 0; i < shaper.samplesPerSymbol(); i++)
        transmitter->baseband.write(shaper.output());
}

void OpMode_NXDN::sendFrame()
{
    for (const int8_t symbol : transmitter->frame)
        sendSymbol(symbol);
}

bool OpMode_NXDN::popVoice(std::array<ambe_t, 4> &voice)
{
    for (ambe_t &ambe : voice) {
        uint32_t polls = 0;
        while (dmrCodec_popFrame(ambe.data()) < 0) {
            if ((dmrCodec_running() == false)
                || (polls++ >= VOICE_TIMEOUT_POLLS))
                return false;
            sleepFor(0, VOICE_POLL_MS);
        }
    }

    return true;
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
