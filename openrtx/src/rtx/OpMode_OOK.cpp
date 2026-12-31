/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_OOK

#include "rtx/OpMode_OOK.hpp"

#include <cstddef>
#include <cstdio>
#include <new>

#include "core/eventlog.h"
#include "core/ook_presets.h"
#include "core/ook_rx.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"

static constexpr unsigned int STEP_MS = 5;

OpMode_OOK::OpMode_OOK()
    : pulseCount(0U)
    , carrierReadyAt(0)
    , rxStream(-1)
    , rxPath(-1)
    , transmitting(false)
    , carrierPending(false)
    , waitPttRelease(true)
{
}

OpMode_OOK::~OpMode_OOK()
{
    disable();
}

void OpMode_OOK::enable()
{
    transmitting = false;
    waitPttRelease = !platform_getPttStatus();
}

void OpMode_OOK::disable()
{
    stopTx();
    closeRx();
    radio_disableRtx();
    rtx_ledOff(RED);
    rtx_ledOff(GREEN);
}

void OpMode_OOK::stopRx()
{
    if (rxStream >= 0)
        audioStream_terminate(rxStream);
    if (rxPath >= 0)
        audioPath_release(rxPath);

    rxStream = -1;
    rxPath = -1;
}

void OpMode_OOK::closeRx()
{
    stopRx();
    if (receiver) {
        receiver.reset();
        ookRx_close();
    }
}

#ifdef CONFIG_OOK_RX
/*
 * A device heard after a while, as a reception in the event log.
 */
static void logHeard(const rtxStatus_t *status, const struct ookMessage *m)
{
    struct eventRecord record = {};

    record.time = eventlog_packTime(&state.time);
    record.frequency = status->rxFrequency;
    record.kind = EVENT_RX;
    record.mode = OPMODE_OOK;
    record.level = static_cast<int8_t>(rtx_getRssi());
    sniprintf(record.src, sizeof(record.src), "%lX",
              static_cast<unsigned long>(m->id));
    sniprintf(record.dst, sizeof(record.dst), "%s", ookKind_name(m->kind));
    eventlog_append(&record);
}

bool OpMode_OOK::startRx()
{
    if (rxStream >= 0)
        return true;

    if (!receiver) {
        receiver.reset(new (std::nothrow) Receiver());
        if (!receiver)
            return false;
        // Without memory for the list there is still the LED
        ookRx_open();
    }

    rxPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    if (rxPath < 0)
        return false;

    receiver->reader.reset();
    receiver->buffer.fill(0);
    rxStream = audioStream_start(rxPath, receiver->buffer.data(),
                                 receiver->buffer.size(),
                                 OokReader::SAMPLE_RATE,
                                 STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (rxStream < 0) {
        stopRx();
        return false;
    }

    return true;
}

void OpMode_OOK::readFrames(const rtxStatus_t *status, const size_t count)
{
    struct ookCollector *collector = &receiver->collector;

    for (size_t i = 0; i < count; i++) {
        struct ookMessage message;
        const uint32_t now = static_cast<uint32_t>(getTick());
        const enum ookFound found =
            ookCollector_add(collector, receiver->times[i], now, &message);

        if (found == OOK_FOUND_MESSAGE) {
            if (ookRx_add(&message, now))
                logHeard(status, &message);
        } else if (found == OOK_FOUND_FRAME) {
            const struct ookTrain frame = ookCollector_frame(collector);
            ookRx_addUnknown(&frame, now);
        }
    }
}

void OpMode_OOK::receive(const rtxStatus_t *status)
{
    if (state.settings.ookRx == 0) {
        closeRx();
        rtx_ledOff(GREEN);
        sleepFor(0U, STEP_MS);
        return;
    }
    if (!startRx()) {
        sleepFor(0U, STEP_MS);
        return;
    }

    const dataBlock_t block = inputStream_getData(rxStream);
    if (block.data == nullptr)
        return;

    OokReader &reader = receiver->reader;
    reader.setSensitivity(state.settings.ookRxLevel);
    const size_t count = reader.process(
        block.data, block.len, receiver->times.data(), receiver->times.size());

    struct ookSignal signal;
    signal.noise = reader.noiseLevel();
    signal.level = reader.carrierLevel();
    signal.carrier = reader.carrier();

    ookRx_pushSamples(block.data, block.len, static_cast<uint32_t>(getTick()));
    ookRx_pushTimes(receiver->times.data(), count, &signal);
    readFrames(status, count);

    if (signal.carrier)
        rtx_ledOn(GREEN);
    else
        rtx_ledOff(GREEN);
}
#else
void OpMode_OOK::receive(const rtxStatus_t *status)
{
    (void)status;
    sleepFor(0U, STEP_MS);
}
#endif

bool OpMode_OOK::startTx(const freq_t txFrequency)
{
    struct ookPreset preset;
    if (!ookPresets_getActive(&preset))
        return false;

    // The preset changes before the configuration tunes the radio to it
    if ((preset.frequency != 0) && (preset.frequency != txFrequency))
        return false;

    const struct ook_remote_profile &profile = preset.remote;

    // The preset comes from a file: bound repeats before sizing the buffer
    // on it, ook_encode() validates the rest
    if (!profile.configured || (profile.repeats > OOK_MAX_REPEATS))
        return false;

    const size_t capacity = OOK_MAX_PULSES_PER_FRAME * profile.repeats;
    pulses = std::make_unique<struct ook_pulse[]>(capacity);
    if (!ook_encode((enum ook_protocol)profile.protocol, profile.code,
                    profile.argument, profile.extra, profile.pulse_us,
                    profile.repeats, pulses.get(), capacity, &pulseCount)) {
        pulses.reset();
        pulseCount = 0U;
        return false;
    }

    stopRx();
    radio_enableTx();
    carrierReadyAt = getTick() + state.settings.pulse_pa_lead_ms;
    carrierPending = true;
    transmitting = true;
    return true;
}

void OpMode_OOK::stopTx()
{
    if (transmitting)
        radio_disableRtx();
    pulses.reset();
    pulseCount = 0U;
    carrierPending = false;
    transmitting = false;
}

void OpMode_OOK::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    const bool ptt = platform_getPttStatus();
    if (!ptt)
        waitPttRelease = true;

    if (!transmitting && ptt && waitPttRelease
        && (rtx_txDisabled(status) == false)) {
        waitPttRelease = false;
        if (startTx(status->txFrequency))
            status->opStatus = TX;
    }

    if (transmitting) {
        if (rtx_txDisabled(status)) {
            stopTx();
            status->opStatus = OFF;
        } else if (carrierPending && (getTick() >= carrierReadyAt)) {
            carrierPending = false;
            if (radio_ookTransmit(pulses.get(), pulseCount) < 0) {
                stopTx();
                status->opStatus = OFF;
            }
        } else if (!carrierPending && !radio_ookActive()) {
            stopTx();
            status->opStatus = OFF;
        }
    }

    if (transmitting) {
        rtx_ledOff(GREEN);
        rtx_ledOn(RED);
    } else {
        rtx_ledOff(RED);
    }

    if (status->opStatus == RX)
        receive(status);
    else
        sleepFor(0U, STEP_MS);
}

#endif
