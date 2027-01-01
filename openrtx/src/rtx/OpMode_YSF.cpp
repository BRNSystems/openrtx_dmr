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
#include "core/hotspot.h"
#include "core/recorder.h"
#include "core/state.h"
#include "core/trace.h"
#include "rtx/OpMode_YSF.hpp"
#include <cstring>
#include <new>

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

using namespace YSF;

/*
 * Wait for the vocoder: a poll every 5 ms, up to four frames of 100 ms.
 */
static constexpr uint32_t VOICE_POLL_MS = 5;
static constexpr uint32_t VOICE_TIMEOUT_POLLS = 80;

/*
 * Wait for a frame of a hotspot program: half of one is still to be sent.
 */
static constexpr uint32_t HOST_WAIT_MS = 30;

/*
 * Destination of the calls sent: everyone.
 */
static constexpr char DESTINATION[] = "ALL";

/*
 * A callsign received, space padded, as text without the padding.
 */
static void callsignText(char *dst, const callsign_t &src)
{
    size_t len = src.size();
    while ((len > 0) && ((src[len - 1] == ' ') || (src[len - 1] == '\0')))
        len--;

    memcpy(dst, src.data(), len);
    dst[len] = '\0';
}

/*
 * Hand a voice frame to the voice recorder: the AMBE+2 frame of DMR.
 */
static void recordVoice(const ambe_t &ambe, const char *source,
                        const uint8_t flags)
{
#ifdef CONFIG_VOICE_RECORDER
    struct recCall call;

    memset(&call, 0, sizeof(call));
    call.mode = OPMODE_YSF;
    call.flags = flags;
    call.format = REC_FORMAT_AMBE;
    memcpy(call.callsign, source, strnlen(source, REC_CALLSIGN_SIZE));
    recorder_frame(&call, ambe.data());
#else
    (void)ambe;
    (void)source;
    (void)flags;
#endif
}

/*
 * Whether calls with a DG-ID (squelch code) are received. The settings are
 * read without the state mutex: single bytes.
 */
static bool dgIdWanted(const uint8_t id)
{
    return (state.settings.ysfDgIdRx == 0) || (state.settings.ysfDgIdRx == id);
}

OpMode_YSF::OpMode_YSF()
    : rxAudioPath(-1)
    , txAudioPath(-1)
    , codecOk(false)
    , startRx(false)
    , startTx(false)
    , callActive(false)
    , hostTx(false)
    , hostRx(false)
    , callRecorded(false)
    , recSource{}
    , invertTxPhase(false)
    , invertRxPhase(false)
#ifdef CONFIG_CHIP_MODEM_ONLY
    , chipPath(true)
#elif defined(CONFIG_CHIP_MODEM)
    , chipPath(false)
#endif
{
}

OpMode_YSF::~OpMode_YSF()
{
    disable();
}

void OpMode_YSF::enable()
{
    // Held while the mode is enabled; without it the mode stays off
    chain.reset(new (std::nothrow) SignalChain());
    if (!chain)
        return;

    codecOk = (dmrCodec_init(&ambe_ops) == 0);
#ifdef CONFIG_YSF_CHIP
    chain->modulator.setChipPath(chipPath);
    chain->demodulator.setChipPath(chipPath);
#endif
    chain->modulator.init();
    chain->demodulator.init();
    chain->decoder.reset();
    startRx = true;
    startTx = false;
    callActive = false;
}

void OpMode_YSF::disable()
{
    startRx = false;
    startTx = false;
    callActive = false;
    hostRx = false;
#ifdef CONFIG_HOTSPOT
    hotspot_sent(false);
#endif
    dmrCodec_stop();
    dmrCodec_terminate();
    codecOk = false;
    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    rxAudioPath = -1;
    txAudioPath = -1;
    radio_disableRtx();
    // The destructors terminate the modulator and the demodulator
    chain.reset();
    rtx_ledOff(GREEN);
    rtx_ledOff(RED);
}

#ifdef CONFIG_YSF_CHIP
void OpMode_YSF::chipSettings(const rtxStatus_t *const status)
{
    const bool chip = (status->chipPath != 0);
    if ((chip != chipPath) && (status->opStatus != TX)) {
        disable();
        chipPath = chip;
        enable();
    }

    if ((chain == nullptr) || (chipPath == false))
        return;

    const hwInfo_t *hwinfo = platform_getHwInfo();
    const bool vhf = (status->rxFrequency <= (hwinfo->vhf_maxFreq * 1000000U));
    invertTxPhase = (status->chipTxInvert != 0);
    invertRxPhase = (vhf ? status->chipRxInvVhf : status->chipRxInvUhf) != 0;
    chain->demodulator.setChipGain(status->chipRxGain);
}
#endif

void OpMode_YSF::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;

#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    // As M17: TX inverted on the MDx radios, RX on the VHF ones
    invertTxPhase = true;
    invertRxPhase = (platform_getHwInfo()->vhf_band == 1);
#endif
#ifdef CONFIG_YSF_CHIP
    // The radio's own modem: inverted as set, by default not at all
    chipSettings(status);
#endif

    // Out of memory when the mode was enabled, or re-enabled above
    if (!chain) {
        status->opStatus = OFF;
        sleepFor(0, 30);
        return;
    }

#ifdef CONFIG_DEVIATION_SETTINGS
    chain->modulator.setDeviation(status->ysfDeviationHz);
#endif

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

    if (status->opStatus == TX) {
        rtx_ledOff(GREEN);
        rtx_ledOn(RED);
    } else {
        rtx_ledOff(RED);
        if (callActive)
            rtx_ledOn(GREEN);
        else
            rtx_ledOff(GREEN);
    }
}

void OpMode_YSF::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

    if (startRx) {
        status->opStatus = RX;
        return;
    }

    if (livePtt() && (rtx_txDisabled(status) == false) && codecOk) {
        startTx = true;
        hostTx = false;
        status->opStatus = TX;
        return;
    }

#ifdef CONFIG_HOTSPOT
    if (hotspot_maySend(status)) {
        startTx = true;
        hostTx = true;
        status->opStatus = TX;
        return;
    }
#endif

    // The reason to leave RX is gone again
    sleepFor(0, 30);
    startRx = true;
}

void OpMode_YSF::rxState(rtxStatus_t *const status)
{
    if (startRx) {
        chain->demodulator.startBasebandSampling();
        radio_enableRx();
        startRx = false;
    }

    if (chain->demodulator.update(invertRxPhase)) {
        const frame_t &frame = chain->demodulator.frame();

        const bool good = chain->decoder.decode(frame);

        toHost(good, &frame);
        if (good && dgIdWanted(chain->decoder.fich().dgId())) {
            switch (chain->decoder.fich().frameType()) {
                case FrameType::HEADER:
                    endCall(status);
                    callActive = true;
                    publishCall(status);
                    break;
                case FrameType::COMMUNICATIONS:
                    callActive = true;
                    publishCall(status);
                    if (chain->decoder.fich().dataType() == DataType::VD_MODE2)
                        takeVoice(frame);
                    break;
                case FrameType::TERMINATOR:
                    endCall(status);
                    break;
                default:
                    break;
            }
        }
    }

    status->rxActivity = chain->demodulator.isLocked();
    if (chain->demodulator.isLocked() == false)
        toHost(false, nullptr);

    // The signal is gone: let the decoder play what is queued, then stop
    if (callActive && (chain->demodulator.isLocked() == false)
        && (dmrCodec_queued() == 0))
        endCall(status);

    bool leave = livePtt() && (rtx_txDisabled(status) == false);
#ifdef CONFIG_HOTSPOT
    leave = leave || hotspot_maySend(status);
#endif
    if (leave) {
        chain->demodulator.stopBasebandSampling();
        toHost(false, nullptr);
        endCall(status);
        status->opStatus = OFF;
    }
}

void OpMode_YSF::txState(rtxStatus_t *const status)
{
    frame_t frame;

    if (startTx) {
        startTx = false;
        // Memory for the encoder's thread; back at the end
        chain->demodulator.terminate();
        if (hostTx)
            keyUp();
        else
            startTransmission(status);
        return;
    }

    if (hostTx) {
        hostTxState(status);
        return;
    }

    bool last = (livePtt() == false) || rtx_overDisabled(status)
             || (popVoice() == false);
    if (last == false) {
        for (const ambe_t &ambe : voice)
            recordVoice(ambe, status->source_address, REC_FLAG_TX);
        chain->encoder.encodeVoice(frame, voice);
        chain->modulator.sendFrame(frame);
        return;
    }

    chain->encoder.encodeTerminator(frame);
    chain->modulator.sendFrame(frame);
    chain->modulator.stop();

    dmrCodec_stop();
    audioPath_release(txAudioPath);
    txAudioPath = -1;
    chain->demodulator.init();

    startRx = true;
    status->opStatus = OFF;
}

void OpMode_YSF::startTransmission(const rtxStatus_t *const status)
{
    frame_t frame;

    chain->encoder.reset(status->source_address, DESTINATION,
                         state.settings.ysfDgIdTx);

    txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
    if (dmrCodec_startEncode(txAudioPath) != 0)
        trace_event("ysf: no voice encoder");

    keyUp();
    chain->encoder.encodeHeader(frame);
    chain->modulator.sendFrame(frame);
}

void OpMode_YSF::keyUp()
{
    radio_enableTx();
    chain->modulator.invertPhase(invertTxPhase);
    chain->modulator.start();
    // Frames of preamble, settings.ysfPreamble (default 2, as MMDVM's TX delay)
    chain->modulator.sendPreamble(state.settings.ysfPreamble);
}

void OpMode_YSF::hostTxState(rtxStatus_t *const status)
{
#ifdef CONFIG_HOTSPOT
    frame_t frame;

    if ((livePtt() == false) && (rtx_ownTxDisabled(status, false) == false)
        && (hotspot_take(frame.data(), HOST_WAIT_MS) == HOTSPOT_YSF_DATA)) {
        chain->modulator.sendFrame(frame);
        return;
    }

    chain->modulator.stop();
    chain->demodulator.init();
    hotspot_sent(true);
#endif
    hostTx = false;
    startRx = true;
    status->opStatus = OFF;
}

void OpMode_YSF::toHost(const bool isGood, const frame_t *const frame)
{
#ifdef CONFIG_HOTSPOT
    if (frame == nullptr) {
        if (hostRx)
            hotspot_receive(HOTSPOT_YSF_LOST, nullptr);
        hostRx = false;
        return;
    }

    // A frame the checks found bad may still be of use in a call
    if (isGood || hostRx)
        hotspot_receive(HOTSPOT_YSF_DATA, frame->data());
    if (isGood)
        hostRx = chain->decoder.fich().frameType() != FrameType::TERMINATOR;
#else
    (void)isGood;
    (void)frame;
#endif
}

bool OpMode_YSF::popVoice()
{
    for (size_t i = 0; i < BLOCKS; i++) {
        uint32_t polls = 0;
        while (dmrCodec_popFrame(voice[i].data()) < 0) {
            if ((dmrCodec_running() == false)
                || (polls++ >= VOICE_TIMEOUT_POLLS))
                return false;
            sleepFor(0, VOICE_POLL_MS);
        }
    }

    return true;
}

void OpMode_YSF::takeVoice(const frame_t &frame)
{
    char source[CALLSIGN_LENGTH + 1];

    // The callsign may come after the first voice, which does not make another
    // call of it; another callsign after the first does
    callsignText(source, chain->decoder.source());
    if ((callRecorded == false)
        || ((recSource[0] != '\0') && (source[0] != '\0')))
        memcpy(recSource, source, sizeof(recSource));
    callRecorded = true;

    for (size_t i = 0; i < BLOCKS; i++) {
        ambe_t ambe;
        chain->decoder.decodeVoice(frame, i, ambe);
        recordVoice(ambe, recSource, REC_FLAG_RX);
    }

    playVoice(frame);
}

void OpMode_YSF::playVoice(const frame_t &frame)
{
    if (codecOk == false)
        return;

    if (rxAudioPath < 0)
        rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
    if (audioPath_getStatus(rxAudioPath) != PATH_OPEN)
        return;

    if (dmrCodec_running() == false)
        dmrCodec_startDecode(rxAudioPath);

    for (size_t i = 0; i < BLOCKS; i++) {
        ambe_t ambe;
        chain->decoder.decodeVoice(frame, i, ambe);
        dmrCodec_pushFrame(ambe.data());
    }
}

void OpMode_YSF::endCall(rtxStatus_t *const status)
{
    callActive = false;
    callRecorded = false;
    dmrCodec_stop();
    audioPath_release(rxAudioPath);
    rxAudioPath = -1;
    chain->decoder.reset();

#ifdef CONFIG_YSF
    status->ysfRxActive = 0;
#else
    (void)status;
#endif
}

void OpMode_YSF::publishCall(rtxStatus_t *const status)
{
#ifdef CONFIG_YSF
    callsignText(status->ysfRxSrc, chain->decoder.source());
    callsignText(status->ysfRxDst, chain->decoder.destination());
    callsignText(status->ysfRxVia, chain->decoder.downlink());
    status->ysfRxDgId = chain->decoder.fich().dgId();
    status->ysfRxActive = 1;
#else
    (void)status;
    (void)callsignText;
#endif
}
