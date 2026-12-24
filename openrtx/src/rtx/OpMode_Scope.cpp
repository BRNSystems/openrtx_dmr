/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_BAND_SCOPE

#include <cstdlib>
#include "core/rssi.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_Scope.hpp"

static constexpr rssi_t LEVEL_MIN = SCOPE_NO_LEVEL + 1; ///< Lowest stored.
static constexpr rssi_t LEVEL_MAX = INT8_MAX;           ///< Highest stored.

OpMode_Scope::OpMode_Scope()
    : ready(nullptr)
    , work(nullptr)
    , seq(0)
    , rxAudioPath(0)
    , settleUs(scope_settleUs(SCOPE_SETTLE_DEFAULT))
    , bin(0)
    , listening(false)
    , keepFirst(false)
    , rfSqlOpen(false)
    , sqlOpen(false)
{
}

OpMode_Scope::~OpMode_Scope()
{
}

void OpMode_Scope::enable()
{
    const size_t size = sizeof(struct scopeSweep);

    // Without them update() only listens; it never touches a NULL buffer
    ready = static_cast<struct scopeSweep *>(malloc(size));
    work = static_cast<struct scopeSweep *>(malloc(size));
    if ((ready == nullptr) || (work == nullptr)) {
        free(ready);
        free(work);
        ready = nullptr;
        work = nullptr;
    }

    seq = 0;
    bin = 0;
    listening = false;
    rfSqlOpen = false;
    sqlOpen = false;
}

void OpMode_Scope::disable()
{
    stopListening();
    radio_disableRtx();

    // rtx.cpp clears rtxStatus.scopeSweep before this mode is left
    free(ready);
    free(work);
    ready = nullptr;
    work = nullptr;
}

void OpMode_Scope::update(rtxStatus_t *const status, const bool newCfg)
{
    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    if (newCfg)
        configure(status);

    if (listening || (work == nullptr)) {
        listen(status);
        sleepFor(0u, LISTEN_MS);
        return;
    }

    const long long start = getTick();
    do {
        if (measureBin(status))
            publish(status);
    } while ((getTick() - start) < BUSY_MS);

    sleepFor(0u, IDLE_MS);
}

bool OpMode_Scope::rxSquelchOpen()
{
    return sqlOpen;
}

void OpMode_Scope::configure(const rtxStatus_t *const status)
{
    listening = (status->scopeListen != 0);
    if (!listening)
        stopListening();

    if (work == nullptr)
        return;

    // A sweep in progress is dropped: its bins may be of the old geometry
    work->step = scope_stepHz(status->scopeStep);
    work->bins = scope_binCount(status->scopeBins);
    work->first = scope_firstFreq(status->rxFrequency, work->step, work->bins);
    work->wrapHz = 0;
    work->wrapBin = 0;
    work->wrapBelow = 0;
    if (status->scopeWrap != 0)
        scope_setWrap(work, platform_getHwInfo());
    settleUs = scope_settleUs(status->scopeSettle);
    keepFirst = (status->scopeKeep != 0);
    bin = 0;
}

bool OpMode_Scope::measureBin(const rtxStatus_t *const status)
{
    const freq_t freq = scope_binFreq(work, bin);
    int8_t level = SCOPE_NO_LEVEL;

    if (scope_inBand(freq, platform_getHwInfo())) {
        radio_setRxFrequency(freq);
        delayUs(settleUs);

        // The first reading after a retune may be full scale
        if (!keepFirst)
            (void)radio_getRssi();
        rssi_t rssi = radio_getRssi();
#ifdef CONFIG_RSSI_CAL
        rssi += rssi_bandOffset(freq, status->rssiOffsetVhf,
                                status->rssiOffsetUhf);
#else
        (void)status;
#endif
        if (rssi < LEVEL_MIN)
            rssi = LEVEL_MIN;
        if (rssi > LEVEL_MAX)
            rssi = LEVEL_MAX;
        level = static_cast<int8_t>(rssi);
    }

    work->level[bin] = level;
    bin++;

    return bin >= work->bins;
}

void OpMode_Scope::publish(rtxStatus_t *const status)
{
    work->seq = seq++;

    struct scopeSweep *const done = work;
    work = ready;
    ready = done;
    status->scopeSweep = ready;

    work->first = ready->first;
    work->step = ready->step;
    work->bins = ready->bins;
    work->wrapHz = ready->wrapHz;
    work->wrapBin = ready->wrapBin;
    work->wrapBelow = ready->wrapBelow;
    bin = 0;
}

void OpMode_Scope::listen(const rtxStatus_t *const status)
{
#ifdef CONFIG_RSSI_CAL
    const rssi_t squelch = status->sqlDbm;
#else
    const rssi_t squelch = -127 + (status->sqlLevel * 66) / 15;
#endif
    const rssi_t rssi = rtx_getRssi();

    if (!rfSqlOpen && (rssi > (squelch + 1)))
        rfSqlOpen = true;
    if (rfSqlOpen && (rssi < (squelch - 1)))
        rfSqlOpen = false;

    if (!sqlOpen && rfSqlOpen) {
        rxAudioPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);
        if (rxAudioPath > 0)
            sqlOpen = true;
    }

    if (sqlOpen && !rfSqlOpen) {
        audioPath_release(rxAudioPath);
        sqlOpen = false;
    }
}

void OpMode_Scope::stopListening()
{
    if (sqlOpen)
        audioPath_release(rxAudioPath);

    sqlOpen = false;
    rfSqlOpen = false;
}

#endif // CONFIG_BAND_SCOPE
