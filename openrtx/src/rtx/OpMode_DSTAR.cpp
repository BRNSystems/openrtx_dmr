/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/ambe.h"
#include "core/state.h"
#include "core/trace.h"
#include "protocols/DSTAR/Coding.hpp"
#include "rtx/OpMode_DSTAR.hpp"
#include "rtx/rtx.h"
#include <cstdio>
#include <cstring>
#include <new>

#ifdef CONFIG_DSTAR

using namespace DSTAR;

/*
 * Bits 1010 before those of the standard, 40 ms: receivers and repeaters open
 * their squelch, and the vocoder gets a head start.
 */
static constexpr size_t EXTRA_SYNC_BITS = 192;

/*
 * Bits for the shaping filter to end with.
 */
static constexpr size_t TAIL_BITS = 4;

/*
 * What the header names without a repeater, docs/specs/dstar.md.
 */
static constexpr char NO_REPEATER[] = "DIRECT";

#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
static constexpr bool TX_INVERTED = true; // As M17
#else
static constexpr bool TX_INVERTED = false;
#endif

/*
 * Whether a call may be started: PTT, no inhibit, sending switched on, and a
 * callsign to send.
 */
static bool txWanted(const rtxStatus_t *const status)
{
    return ModemVoice::livePtt() && (rtx_txDisabled(status) == false)
        && (state.settings.dstarTx != 0) && (status->source_address[0] != '\0');
}

/*
 * The header of a call, from the settings.
 */
static Header txHeader(const rtxStatus_t *const status)
{
    const settings_t &s = state.settings;
    const bool direct = (s.dstarRpt1[0] == '\0');
    const char *rpt1 = direct ? NO_REPEATER : s.dstarRpt1;
    const char *rpt2 = (direct || (s.dstarRpt2[0] == '\0')) ? rpt1 :
                                                              s.dstarRpt2;
    Header header;

    sniprintf(header.rpt1, sizeof(header.rpt1), "%s", rpt1);
    sniprintf(header.rpt2, sizeof(header.rpt2), "%s", rpt2);
    sniprintf(header.ur, sizeof(header.ur), "%s", status->destination_address);
    sniprintf(header.my, sizeof(header.my), "%s", status->source_address);
    sniprintf(header.suffix, sizeof(header.suffix), "%s", s.dstarSuffix);
    header.flags = direct ? 0 : FLAG_REPEATER;
    return header;
}

OpMode_DSTAR::OpMode_DSTAR() : callActive(false), callEnding(false)
{
}

OpMode_DSTAR::~OpMode_DSTAR()
{
    disable();
}

void OpMode_DSTAR::enable()
{
    voicePath.enable(ambeDstar_ops);
    callActive = false;
}

void OpMode_DSTAR::disable()
{
    callActive = false;
    voicePath.disable();
    receiver.reset();
    transmitter.reset();
    radio_disableRtx();
    rtx_ledOff(GREEN);
    rtx_ledOff(RED);
}

void OpMode_DSTAR::update(rtxStatus_t *const status, const bool newCfg)
{
    // A new configuration takes the call out of the status
    if (newCfg && callActive && receiver)
        showCall(status);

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

void OpMode_DSTAR::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

    if (voicePath.isAvailable() && txWanted(status)
        && startTransmission(status)) {
        status->opStatus = TX;
        return;
    }

    receiver.reset(new (std::nothrow) Receiver());
    if (!receiver || (receiver->baseband.start() != 0)) {
        receiver.reset();
        sleepFor(0, 30);
        return;
    }

    radio_enableRx();
    status->opStatus = RX;
}

void OpMode_DSTAR::rxState(rtxStatus_t *const status)
{
    const dataBlock_t block = receiver->baseband.read();

    for (size_t i = 0; (block.data != NULL) && (i < block.len); i++) {
        switch (receiver->demodulator.sample(block.data[i])) {
            case Demodulator::Event::HEADER:
                takeHeader(status);
                break;
            case Demodulator::Event::FRAME:
                takeFrame(status);
                break;
            case Demodulator::Event::END:
            case Demodulator::Event::LOST:
                callEnding = callActive;
                break;
            default:
                break;
        }
    }

    status->rxActivity = receiver->demodulator.isLocked();

    // Ended or lost: let the decoder play what is queued, then stop
    if (callEnding && voicePath.isPlayed())
        endCall(status);

    if (voicePath.isAvailable() && txWanted(status)) {
        stopReceiver(status);
        status->opStatus = OFF;
    }
}

void OpMode_DSTAR::txState(rtxStatus_t *const status)
{
    voice_t voice;

    if (ModemVoice::livePtt() && (rtx_overDisabled(status) == false)
        && voicePath.waitFrame(voice.data())) {
        std::array<uint8_t, FRAME_BITS / 8> frame;
        transmitter->encoder.encodeNext(voice, frame);
        sendBytes(frame.data(), frame.size());
        return;
    }

    stopTransmission(true);
    status->opStatus = OFF;
}

bool OpMode_DSTAR::startTransmission(const rtxStatus_t *const status)
{
    transmitter.reset(new (std::nothrow) Transmitter());
    if (!transmitter)
        return false;

    if (voicePath.startEncoding() == false) {
        trace_event("dstar: no voice encoder");
        stopTransmission(false);
        return false;
    }

    radio_enableTx();
    if (transmitter->baseband.start(TX_INVERTED) != 0) {
        stopTransmission(false);
        radio_disableRtx();
        return false;
    }

    transmitter->encoder.start(txHeader(status), state.settings.dstarText);
    for (size_t i = 0; i < EXTRA_SYNC_BITS; i++)
        sendLevel(((i % 2) == 0) ? 1 : -1);
    for (size_t i = 0; i < FrameEncoder::START_BITS; i++)
        sendLevel(transmitter->encoder.startBit(i) ? 1 : -1);
    return true;
}

void OpMode_DSTAR::stopTransmission(const bool finish)
{
    // The codec after the baseband, which must not run dry
    if (finish) {
        sendBytes(SILENCE.data(), SILENCE.size());
        for (size_t i = 0; i < LAST_BITS; i++)
            sendLevel(FrameEncoder::endBit(i) ? 1 : -1);
        for (size_t i = 0; i < TAIL_BITS; i++)
            sendLevel(0);
        transmitter->baseband.stop();
    }

    voicePath.stopEncoding();
    transmitter.reset();
}

void OpMode_DSTAR::sendLevel(const int8_t level)
{
    transmitter->shaper.input(level);
    for (size_t i = 0; i < Shaper::SPS; i++)
        transmitter->baseband.write(transmitter->shaper.output());
}

void OpMode_DSTAR::sendBytes(const uint8_t *bytes, const size_t length)
{
    for (size_t i = 0; i < (8 * length); i++)
        sendLevel((((bytes[i / 8] >> (i % 8)) & 1) != 0) ? 1 : -1);
}

void OpMode_DSTAR::takeHeader(rtxStatus_t *const status)
{
    header_t bytes;
    const bool good = Coding::decodeHeader(receiver->demodulator.header(),
                                           bytes);

    receiver->demodulator.setConfirmed(good);
    if (good == false)
        return;

    beginCall();
    receiver->caller.parse(bytes);
    showCall(status);
}

void OpMode_DSTAR::takeFrame(rtxStatus_t *const status)
{
    const Demodulator &demodulator = receiver->demodulator;

    if (demodulator.isLocked() == false)
        return;
    if ((callActive == false) || callEnding) {
        beginCall();
        showCall(status);
    }

    if (demodulator.hasData())
        takeData(status);

    const bool data = ((receiver->caller.flags & FLAG_DATA) != 0)
                   || receiver->slowData.isFastData();
    if (data == false)
        voicePath.play(demodulator.voice().data());
}

void OpMode_DSTAR::takeData(rtxStatus_t *const status)
{
    const Demodulator &demodulator = receiver->demodulator;
    SlowDataDecoder &slowData = receiver->slowData;

    switch (slowData.take(demodulator.data(), demodulator.place())) {
        case SlowDataDecoder::Event::TEXT:
            sniprintf(receiver->text, sizeof(receiver->text), "%s",
                      slowData.text());
            showCall(status);
            break;
        case SlowDataDecoder::Event::LINE:
            reportPosition(status);
            break;
        case SlowDataDecoder::Event::HEADER:
            // A late entry learns here who is calling
            receiver->caller.parse(slowData.header());
            showCall(status);
            break;
        default:
            break;
    }
}

void OpMode_DSTAR::showCall(rtxStatus_t *const status)
{
    const Header &caller = receiver->caller;
    const char *via = (strcmp(caller.rpt1, NO_REPEATER) == 0) ? "" :
                                                                caller.rpt1;

    sniprintf(status->dstarRxMy, sizeof(status->dstarRxMy), "%s", caller.my);
    sniprintf(status->dstarRxSuffix, sizeof(status->dstarRxSuffix), "%s",
              caller.suffix);
    sniprintf(status->dstarRxUr, sizeof(status->dstarRxUr), "%s", caller.ur);
    sniprintf(status->dstarRxVia, sizeof(status->dstarRxVia), "%s", via);
    sniprintf(status->dstarRxText, sizeof(status->dstarRxText), "%s",
              receiver->text);
    status->dstarRxUrgent = ((caller.flags & FLAG_URGENT) != 0);
    status->dstarRxData = ((caller.flags & FLAG_DATA) != 0);
    status->dstarRxActive = 1;
}

void OpMode_DSTAR::reportPosition(rtxStatus_t *const status)
{
#ifdef CONFIG_APRS
    struct aprs_station station;

    if (receiver->position.read(receiver->slowData.line(), receiver->caller.my,
                                station)
        == false)
        return;

    status->aprsHeard = station;
    status->aprsHeardGeneration++;
#else
    (void)status;
#endif
}

void OpMode_DSTAR::beginCall()
{
    receiver->slowData.reset();
    memset(&receiver->caller, 0, sizeof(receiver->caller));
    receiver->text[0] = '\0';
    callActive = true;
    callEnding = false;
}

void OpMode_DSTAR::endCall(rtxStatus_t *const status)
{
    callActive = false;
    callEnding = false;
    voicePath.stopPlaying();
    status->dstarRxActive = 0;
}

void OpMode_DSTAR::stopReceiver(rtxStatus_t *const status)
{
    endCall(status);
    receiver.reset();
    status->rxActivity = 0;
}

#endif // CONFIG_DSTAR
