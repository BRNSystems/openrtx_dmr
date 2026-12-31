/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_P25.hpp"
#include "rtx/rtx.h"
#include <new>

#ifdef CONFIG_P25

using namespace P25;

OpMode_P25::OpMode_P25() : callActive(false)
{
}

OpMode_P25::~OpMode_P25()
{
    disable();
}

void OpMode_P25::enable()
{
    callActive = false;
}

void OpMode_P25::disable()
{
    callActive = false;
    receiver.reset();
    radio_disableRtx();
    rtx_ledOff(GREEN);
}

void OpMode_P25::update(rtxStatus_t *const status, const bool newCfg)
{
    // A new configuration takes the call out of the status
    if (newCfg && callActive && receiver)
        showCall(status);

    if (status->opStatus == OFF)
        offState(status);
    else
        rxState(status);

    if (callActive)
        rtx_ledOn(GREEN);
    else
        rtx_ledOff(GREEN);
}

void OpMode_P25::offState(rtxStatus_t *const status)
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

void OpMode_P25::rxState(rtxStatus_t *const status)
{
    const dataBlock_t block = receiver->baseband.read();

    for (size_t i = 0; (block.data != NULL) && (i < block.len); i++) {
        switch (receiver->demodulator.sample(block.data[i])) {
            case Demodulator::Event::UNIT:
                takeUnit(status);
                break;
            case Demodulator::Event::LOST:
                endCall(status);
                break;
            default:
                break;
        }
    }

    status->rxActivity = receiver->demodulator.isLocked();
}

void OpMode_P25::takeUnit(rtxStatus_t *const status)
{
    const Demodulator &demodulator = receiver->demodulator;
    const Nid &nid = demodulator.nid();

    switch (receiver->decoder.take(nid.unit(), nid.accessCode(),
                                   demodulator.unit())) {
        case CallDecoder::Event::CALL:
            callActive = true;
            showCall(status);
            break;
        case CallDecoder::Event::END:
            endCall(status);
            break;
        default:
            break;
    }
}

void OpMode_P25::showCall(rtxStatus_t *const status)
{
    const Call &call = receiver->decoder.call();

    status->p25RxSrc = call.source;
    status->p25RxDst = call.destination;
    status->p25RxNac = call.accessCode;
    status->p25RxAlgorithm = call.algorithm;
    status->p25RxIndividual = call.individual;
    status->p25RxEmergency = call.emergency;
    status->p25RxActive = 1;
}

void OpMode_P25::endCall(rtxStatus_t *const status)
{
    callActive = false;
    receiver->decoder.reset();
    status->p25RxActive = 0;
}

#endif // CONFIG_P25
