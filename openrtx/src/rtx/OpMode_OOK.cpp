/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_OOK

#include "rtx/OpMode_OOK.hpp"

#include <cstddef>

#include "core/ook_presets.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"

OpMode_OOK::OpMode_OOK()
    : pulseCount(0U)
    , carrierReadyAt(0)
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
    radio_disableRtx();
    rtx_ledOff(RED);
}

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

    if (transmitting)
        rtx_ledOn(RED);
    else
        rtx_ledOff(RED);

    sleepFor(0u, 5u);
}

#endif
