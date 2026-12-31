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
    receiver->dfm.reset();
    receiver->beacons.reset();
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
                          const struct sondeData &data)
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

bool OpMode_Sonde::isNew(const struct beacon406 &beacon)
{
    const uint32_t now = static_cast<uint32_t>(getTick());
    struct beacon406 &last = receiver->lastBeacon;
    const bool same = (strcmp(beacon.id, last.id) == 0)
                   && (beacon.test == last.test)
                   && (beacon.cancelled == last.cancelled)
                   && (beacon.hasPosition == last.hasPosition);
    if (same && ((now - receiver->beaconTick) < BEACON_AGAIN_MS))
        return false;

    last = beacon;
    receiver->beaconTick = now;
    return true;
}

void OpMode_Sonde::report(rtxStatus_t *const status,
                          const struct beacon406 &beacon)
{
    struct aprs_station *heard = &status->aprsHeard;

    // Who it is, or the start of its number
    memset(heard, 0, sizeof(*heard));
    strncpy(heard->callsign, (beacon.owner[0] != '\0') ? beacon.owner : beacon.id,
            sizeof(heard->callsign) - 1);
    strncpy(heard->comment, beacon.test ? "TEST beacon" : "Distress beacon",
            sizeof(heard->comment) - 1);
    heard->hasPosition = beacon.hasPosition;
    heard->latitude = beacon.latitude;
    heard->longitude = beacon.longitude;
    status->aprsHeardGeneration++;

    // One comes every 50 seconds
    if (!isNew(beacon))
        return;

    beacon406_describe(&beacon, status->smsRxText, sizeof(status->smsRxText));
    status->smsRxSource = 0;
    status->smsRxDestination = 0;
    memcpy(status->smsRxSourceCall, heard->callsign,
           sizeof(status->smsRxSourceCall));
    status->smsRxDestinationCall[0] = '\0';
    status->smsRxTransport = SMS_TRANSPORT_BEACON;
    status->smsRxGeneration++;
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

    struct sondeData data;
    if (receiver->demodulator.update(block.data, block.len, &data))
        report(status, data);
    if (receiver->dfm.update(block.data, block.len, &data))
        report(status, data);
    if (receiver->beacons.update(block.data, block.len))
        report(status, receiver->beacons.message());

    status->rxActivity = receiver->demodulator.isLocked()
                      || receiver->dfm.isLocked()
                      || receiver->beacons.isLocked();
    if (status->rxActivity)
        rtx_ledOn(GREEN);
    else
        rtx_ledOff(GREEN);
}

#endif // CONFIG_SONDE
