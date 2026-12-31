/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/OpMode_Sonde.hpp"

#include <cstdio>
#include <cstring>
#include <new>

#include "core/sonde_rx.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "rtx/rtx.h"

#ifdef CONFIG_SONDE

static_assert(SONDE_RX_COMMENT_SIZE <= APRS_STATION_COMMENT_SIZE,
              "the description of a sonde does not fit");

OpMode_Sonde::OpMode_Sonde() : rxStream(-1), rxPath(-1)
{
}

OpMode_Sonde::~OpMode_Sonde()
{
    disable();
}

void OpMode_Sonde::enable()
{
    // Without memory the mode stays silent
    receiver.reset(new (std::nothrow) Receiver());
    sondeRx_open();
}

void OpMode_Sonde::disable()
{
    stopRx();
    radio_disableRtx();
    receiver.reset();
    sondeRx_close();
    rtx_ledOff(GREEN);
}

bool OpMode_Sonde::startRx()
{
    if (rxStream >= 0)
        return true;

    rxPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    if (rxPath < 0)
        return false;

    receiver->demodulator.reset();
    receiver->buffer.fill(0);
    rxStream = audioStream_start(rxPath, receiver->buffer.data(),
                                 receiver->buffer.size(),
                                 Rs41Demodulator::SAMPLE_RATE,
                                 STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (rxStream < 0) {
        stopRx();
        return false;
    }

    return true;
}

void OpMode_Sonde::stopRx()
{
    if (rxStream >= 0)
        audioStream_terminate(rxStream);
    if (rxPath >= 0)
        audioPath_release(rxPath);

    rxStream = -1;
    rxPath = -1;
}

void OpMode_Sonde::report(rtxStatus_t *const status,
                          const struct rs41_data &data)
{
    struct aprs_station *heard = &status->aprsHeard;

    memset(heard, 0, sizeof(*heard));
    sniprintf(heard->callsign, sizeof(heard->callsign), "%s", data.serial);
    sondeRx_describe(&data, heard->comment, sizeof(heard->comment));
    heard->hasPosition = (data.hasPosition != 0);
    heard->latitude = data.latitude;
    heard->longitude = data.longitude;
    status->aprsHeardGeneration++;

    sondeRx_add(&data, static_cast<uint32_t>(getTick()));
}

void OpMode_Sonde::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;

    if (status->opStatus == OFF) {
        // The main screen shows the last station: not one of the APRS mode
        memset(&status->aprsHeard, 0, sizeof(status->aprsHeard));
        radio_enableRx();
        status->opStatus = RX;
    }

    if (!receiver || !startRx()) {
        sleepFor(0, 30);
        return;
    }

    const dataBlock_t block = inputStream_getData(rxStream);
    if (block.data == nullptr)
        return;

    struct rs41_data data;
    if (receiver->demodulator.update(block.data, block.len, &data))
        report(status, data);

    status->rxActivity = receiver->demodulator.isLocked();
    if (status->rxActivity)
        rtx_ledOn(GREEN);
    else
        rtx_ledOff(GREEN);
}

#endif // CONFIG_SONDE
