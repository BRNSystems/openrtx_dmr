/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AIR_CHANNEL_H
#define AIR_CHANNEL_H

#include <cstdint>
#include <cstdlib>
#include <deque>
#include <functional>

#include "core/dmr_net.h"
#include "core/net_air.h"
#include "core/net_services.h"
#include "core/netbridge.h"
#include "core/state.h"
#include "rtx/rtx.h"

/**
 * A radio channel in which one station at a time is heard, some 200 bytes a
 * second, and the radio with its services on it. The functions of the rtx
 * thread and of the host link thread are called as the firmware does, with a
 * clock of its own. To be linked with --wrap for the functions below.
 */
class AirChannel
{
public:
    static constexpr uint32_t STEP_MS = 10;
    static constexpr uint32_t OVERHEAD_MS = 600; ///< Preamble and header.
    static constexpr uint32_t BYTE_MS = 5;

    static uint32_t airtime(const size_t len)
    {
        return OVERHEAD_MS + (len * BYTE_MS);
    }

    /// Another station sends a packet, if the channel is free.
    bool send(const struct dmrDataPacket &pkt)
    {
        if (busy())
            return false;
        onAir = pkt;
        otherUntil = now + airtime(pkt.len);
        return true;
    }

    bool busy() const
    {
        return transmitting || (otherUntil != 0) || jammed;
    }

    /// Let some time pass.
    void step()
    {
        now += STEP_MS;
        if (hasThread == false)
            netServices_run(netAir_run(now), now);
        if ((++steps % 5) == 0)
            dmrNet_poll(now);

        if (stop && transmitting) {
            transmitting = false;
            cut++;
        }
        stop = false;
        if (transmitting && ((int32_t)(now - txUntil) >= 0)) {
            transmitting = false;
            if (fromPc)
                netbridge_txDone(0);
            fromPc = false;
            if (!isLost())
                heard(out);
        }
        if ((otherUntil != 0) && ((int32_t)(now - otherUntil) >= 0)) {
            otherUntil = 0;
            if (!isLost()) {
                if (!netAir_rx(&onAir, state.settings.dmr_id))
                    netbridge_rx(&onAir, state.settings.dmr_id);
                dmrNet_rx(&onAir, state.settings.dmr_id, now);
            }
        }
        if (!busy() && netbridge_takeTx(&out)) {
            out.src = state.settings.dmr_id;
            out.reply = false;
            fromPc = true;
            transmitting = true;
            sentByPc++;
            txUntil = now + airtime(out.len);
        }
        if (!busy() && dmrNet_takeTx(&out, state.settings.dmr_id, now)) {
            // As the operating modes do, in one place
            const rtxStatus_t status = txStatus();
            if (rtx_replyDisabled(&status, true))
                return;
            replies = replies && out.reply;
            transmitting = true;
            sent++;
            sentMs += airtime(out.len);
            txUntil = now + airtime(out.len) + extra;
        }
    }

    static uint32_t now;
    static bool transmitting;
    static bool stop;
    static bool jammed; ///< Someone else talks.
    static uint32_t freq;

    std::function<void(const struct dmrDataPacket &)> heard =
        [](const struct dmrDataPacket &) {};
    uint32_t loss = 0; ///< Percent of the packets, both ways.
    uint32_t extra = 0; ///< Longer transmissions than they should be.
    uint32_t sent = 0; ///< Transmissions of the radio.
    uint32_t sentMs = 0;
    uint32_t sentByPc = 0; ///< Transmissions for the PC on USB Network.
    uint32_t cut = 0; ///< Ended by the radio before their time.
    bool hasThread = false; ///< The host link thread runs by itself.
    bool txDisable = false;
    bool replies = true; ///< All were marked as answers.

private:
    rtxStatus_t txStatus() const
    {
        rtxStatus_t status = {};
        status.txDisable = txDisable;
        return status;
    }

    bool isLost()
    {
        dice = (dice * 1103515245U) + 12345U;
        return ((dice >> 16) % 100) < loss;
    }

    struct dmrDataPacket out = {};
    struct dmrDataPacket onAir = {};
    bool fromPc = false;
    uint32_t txUntil = 0;
    uint32_t otherUntil = 0;
    uint32_t dice = 42;
    uint32_t steps = 0;
};

uint32_t AirChannel::now = 1000;
bool AirChannel::transmitting = false;
bool AirChannel::stop = false;
bool AirChannel::jammed = false;
uint32_t AirChannel::freq = 433450000;

extern "C" {
bool __wrap_rtx_isTransmitting()
{
    return AirChannel::transmitting;
}
freq_t __wrap_rtx_getTxFrequency()
{
    return AirChannel::freq;
}
void __wrap_rtx_stopTx()
{
    AirChannel::stop = true;
}
bool __wrap_platform_getPttStatus()
{
    return false;
}
bool __wrap_rtx_channelQuiet();
}

#endif // AIR_CHANNEL_H
