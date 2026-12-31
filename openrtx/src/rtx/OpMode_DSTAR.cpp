/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/ambe.h"
#include "protocols/DSTAR/Coding.hpp"
#include "rtx/OpMode_DSTAR.hpp"
#include "rtx/rtx.h"
#include <cstdio>
#include <cstring>
#include <new>

#ifdef CONFIG_DSTAR

using namespace DSTAR;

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
        default:
            break;
    }

    if (callActive)
        rtx_ledOn(GREEN);
    else
        rtx_ledOff(GREEN);
}

void OpMode_DSTAR::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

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
    const char *via = (strcmp(caller.rpt1, "DIRECT") == 0) ? "" : caller.rpt1;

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

#endif // CONFIG_DSTAR
