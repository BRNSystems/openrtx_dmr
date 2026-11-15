/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_OOK

#include "rtx/OpMode_OOK.hpp"

#include <cstddef>
#include <cstring>

#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"

OpMode_OOK::OpMode_OOK() : pulseCount(0U), carrierReadyAt(0),
                           transmitting(false), carrierPending(false),
                           waitPttRelease(true)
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
    platform_ledOff(RED);
}

bool OpMode_OOK::startTx()
{
    if (state.settings.ook_selected_profile >= OOK_REMOTE_PROFILE_COUNT)
        return false;

    struct ook_remote_profile profile;
    const size_t profileOffset = offsetof(settings_t, ook_profiles) +
                                 state.settings.ook_selected_profile *
                                     sizeof(profile);
    memcpy(&profile, (const uint8_t *)&state.settings + profileOffset,
           sizeof(profile));

    // Settings come from NVM: bound repeats before sizing the buffer on it,
    // ook_encode() validates the rest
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

    if (!transmitting && ptt && waitPttRelease && (status->txDisable == 0U)) {
        waitPttRelease = false;
        if (startTx())
            status->opStatus = TX;
    }

    if (transmitting) {
        if (status->txDisable != 0U) {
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
        platform_ledOn(RED);
    else
        platform_ledOff(RED);

    sleepFor(0u, 5u);
}

    #endif
