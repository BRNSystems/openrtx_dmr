/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_Detect.hpp"
#include "rtx/rtx.h"
#include <new>

#ifdef CONFIG_RX_ALL

using Signal = ModeDetector::Signal;

OpMode_Detect::OpMode_Detect() : found(Signal::NONE), carrier(false)
{
}

OpMode_Detect::~OpMode_Detect()
{
    disable();
}

void OpMode_Detect::enable()
{
    found = Signal::NONE;
    carrier = false;
}

void OpMode_Detect::disable()
{
    carrier = false;
    receiver.reset();
    radio_disableRtx();
}

void OpMode_Detect::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;

    if (status->opStatus == OFF)
        offState(status);
    else
        rxState(status);
}

void OpMode_Detect::offState(rtxStatus_t *const status)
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

void OpMode_Detect::rxState(rtxStatus_t *const status)
{
    const dataBlock_t block = receiver->baseband.read();

    for (size_t i = 0; (block.data != NULL) && (i < block.len); i++) {
        const Signal signal = receiver->detector.sample(block.data[i]);
        if (signal != Signal::NONE)
            found = signal;
    }

    carrier = rtx_squelchUpdate(status, carrier);
}

uint8_t OpMode_Detect::takeFound(uint8_t &nxdnRate)
{
    const Signal signal = found;

    found = Signal::NONE;
    nxdnRate = (signal == Signal::NXDN_9600) ? 1 : 0;

    switch (signal) {
        case Signal::DMR:
            return OPMODE_DMR;
        case Signal::P25:
            return OPMODE_P25;
        case Signal::DSTAR:
            return OPMODE_DSTAR;
        case Signal::YSF:
            return OPMODE_YSF;
        case Signal::NXDN_4800:
        case Signal::NXDN_9600:
            return OPMODE_NXDN;
        case Signal::M17:
            return OPMODE_M17;
        default:
            return OPMODE_NONE;
    }
}

#endif // CONFIG_RX_ALL
