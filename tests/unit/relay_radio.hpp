/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RELAY_RADIO_H
#define RELAY_RADIO_H

#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "hwconfig.h"
#include "core/recorder.h"
#include "core/relay_tx.h"
#include "core/state.h"
#include "rtx/rtx.h"

/**
 * A radio without hardware for what relays by itself: it transmits what the
 * recorder is asked to send, and notes when it is keyed. relay_radio.cpp has
 * the functions of the firmware it stands for.
 */
struct RelayRadio {
    static constexpr uint32_t STEP_MS = 20;

    static RelayRadio *it; ///< The one of the test.

    uint32_t now = 1000000;
    bool busy = false; ///< Another station is heard.
    bool ptt = false;
    bool transmitting = false;
    uint32_t txLeft = 0;     ///< Of the transmission, ms.
    uint32_t onAir = 0;      ///< All transmissions so far, ms.
    uint32_t sendMs = 10000; ///< How long the next recording is.
    freq_t rxFrequency = 433450000;
    rtxStatus_t status;
    std::vector<std::string> sent;     ///< Recordings, and "ID:" with a text.
    std::vector<struct recorderOver> overs;
    std::function<void(uint32_t)> run; ///< What is tested.

    RelayRadio()
    {
        it = this;
        memset(&status, 0, sizeof(status));
        memset(&state.settings, 0, sizeof(state.settings));
        strcpy(state.settings.callsign, "OK1ABC");
        state.settings.dmr_id = 2308093;
        state.settings.relayTime = SCRIPT_TX_30S;
        state.settings.relayShare = SCRIPT_TX_50_PERCENT;
        state.channel.mode = OPMODE_FM;
        state.channel.rx_only = false;
        state.txDisable = false;
        state.uiTxDisable = false;
        state.scopeActive = false;
        state.scheduleAway = false;
        state.scanReport.state = 0;
        // The airtime of the test before is long forgotten
        static uint32_t start = 1000000;
        start += 1000000;
        now = start;
    }

    void pass(const uint32_t ms)
    {
        for (uint32_t t = 0; t < ms; t += STEP_MS) {
            now += STEP_MS;
            if (transmitting) {
                onAir += STEP_MS;
                txLeft = (txLeft > STEP_MS) ? (txLeft - STEP_MS) : 0;
                transmitting = (txLeft != 0);
            }
            relayTx_run(now);
            run(now);
        }
    }

    void key(const uint32_t ms)
    {
        transmitting = true;
        txLeft = ms;
    }
};

#endif // RELAY_RADIO_H
