/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "core/dmr_codec.h"
#include "core/hostlink.h"
#include "hwconfig.h"
#include "rtx/ModemVoice.hpp"

/*
 * Wait for the vocoder: a poll every 5 ms, up to five NXDN frames of 80 ms.
 */
static constexpr uint32_t POLL_MS = 5;
static constexpr uint32_t TIMEOUT_POLLS = 80;

ModemVoice::ModemVoice() : rxPath(-1), txPath(-1), available(false)
{
}

ModemVoice::~ModemVoice()
{
}

void ModemVoice::enable(const struct vocoder_ops &ops)
{
    available = (dmrCodec_init(&ops) == 0);
}

void ModemVoice::disable()
{
    stopPlaying();
    stopEncoding();
    dmrCodec_terminate();
    available = false;
}

bool ModemVoice::isAvailable() const
{
    return available;
}

void ModemVoice::play(const uint8_t *frame)
{
    if (available == false)
        return;

    if (rxPath < 0)
        rxPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
    if (audioPath_getStatus(rxPath) != PATH_OPEN)
        return;

    if (dmrCodec_running() == false)
        dmrCodec_startDecode(rxPath);
    dmrCodec_pushFrame(frame);
}

bool ModemVoice::isPlayed() const
{
    return dmrCodec_queued() == 0;
}

void ModemVoice::stopPlaying()
{
    dmrCodec_stop();
    audioPath_release(rxPath);
    rxPath = -1;
}

bool ModemVoice::startEncoding()
{
    txPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
    if (dmrCodec_startEncode(txPath) == 0)
        return true;

    stopEncoding();
    return false;
}

bool ModemVoice::waitFrame(uint8_t *frame)
{
    uint32_t polls = 0;

    while (dmrCodec_popFrame(frame) < 0) {
        if ((dmrCodec_running() == false) || (polls++ >= TIMEOUT_POLLS))
            return false;
        sleepFor(0, POLL_MS);
    }

    return true;
}

void ModemVoice::stopEncoding()
{
    dmrCodec_stop();
    audioPath_release(txPath);
    txPath = -1;
}

bool ModemVoice::livePtt()
{
#ifdef CONFIG_HOSTLINK
    return platform_getPttStatus() || hostlink_ptt();
#else
    return platform_getPttStatus();
#endif
}
