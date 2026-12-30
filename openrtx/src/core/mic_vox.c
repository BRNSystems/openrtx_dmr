/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/mic_vox.h"
#include "core/audio_loop.h"
#include "core/audio_path.h"
#include "core/audio_rate.h"
#include "core/state.h"
#include "interfaces/delays.h"

#define ATTACK_BLOCKS 3 ///< Loud blocks in a row that count as speech, 60 ms.
#define QUIET_BLOCKS (MIC_VOX_QUIET_MS / AUDIO_BLOCK_MS)

/**
 * Mean level of a block by vox_level. Measured on an MD-UV390 Plus: silence is
 * 5 to 20, speech some way off 170 to 500.
 */
static const uint16_t thresholds[MIC_VOX_LEVELS] = {
    1500, 1000, 700, 450, 300, 200, 135, 90, 60,
};

// Written by the loop thread
static volatile uint32_t loudAt;     ///< Time of the last speech.
static volatile bool heard;          ///< loudAt is set.
static volatile uint8_t loud;        ///< Loud blocks in a row.

static volatile uint8_t quietLeft;   ///< Quiet blocks still to come, 20 ms.
static volatile uint32_t listenFrom; ///< Blocks before it are not looked at.
static pathId path = -1;
static uint32_t triedAt;
static bool tried;

static bool isLoud(const int16_t *samples, const size_t count)
{
    const uint8_t level = state.settings.voxLevel;
    uint32_t sum = 0;

    if ((level == 0) || (level > MIC_VOX_LEVELS) || (count == 0))
        return false;

    for (size_t i = 0; i < count; i++)
        sum += (samples[i] < 0) ? -samples[i] : samples[i];

    return (sum / count) >= thresholds[level - 1];
}

void micVox_samples(const int16_t *samples, const size_t count)
{
    const uint32_t now = (uint32_t)getTick();

    if ((int32_t)(now - listenFrom) < 0)
        return;

    if (!isLoud(samples, count)) {
        loud = 0;
        if (quietLeft > 0)
            quietLeft--;
        return;
    }

    if (quietLeft > 0) {
        quietLeft = QUIET_BLOCKS;
        return;
    }

    // A click is no speech; what goes on is
    if (loud < ATTACK_BLOCKS)
        loud++;
    if (loud == ATTACK_BLOCKS) {
        loudAt = now;
        heard = true;
    }
}

static void closeMic(void)
{
    if (path < 0)
        return;

    audioLoop_stop(AUDIO_LOOP_MIC_VOX);
    audioPath_release(path);
    path = -1;
}

static void openMic(const uint32_t now)
{
    if (tried && ((now - triedAt) < MIC_VOX_RETRY_MS))
        return;

    tried = true;
    triedAt = now;
    if (audioLoop_busy())
        return;

    // The lowest priority: whoever wants the microphone takes it
    path = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_BEEP);
    if (path < 0)
        return;

    listenFrom = now + MIC_VOX_SETTLE_MS;
    if (audioLoop_start(AUDIO_LOOP_MIC_VOX, path, -1, AUDIO_RATE_HZ_8K,
                        micVox_samples)
        != 0)
        closeMic();
}

void micVox_listen(const bool want, const uint32_t now)
{
    // The loop ends by itself when someone else takes the microphone
    if ((path >= 0) && (!want || !audioLoop_running(AUDIO_LOOP_MIC_VOX)))
        closeMic();

    if (!want)
        tried = false;
    else if (path < 0)
        openMic(now);
}

bool micVox_active(const uint32_t hangMs)
{
    if (!heard)
        return false;

    // Read before the clock: speech never ends after now
    const uint32_t last = loudAt;
    if (((uint32_t)getTick() - last) < hangMs)
        return true;

    heard = false;
    return false;
}

void micVox_waitQuiet(void)
{
    micVox_reset();
    quietLeft = QUIET_BLOCKS;
}

void micVox_reset(void)
{
    heard = false;
    loud = 0;
}
