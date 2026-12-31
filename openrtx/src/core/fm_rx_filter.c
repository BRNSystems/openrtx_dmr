/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/fm_rx_filter.h"

#include <stdlib.h>
#include <string.h>

#include "core/audio_loop.h"
#include "core/audio_path.h"
#include "core/audio_rate.h"
#include "core/fm_rxid.h"
#include "core/rx_filter.h"
#include "core/state.h"
#include "hwconfig.h"

// Whether SOURCE_RTX is the discriminator, not the voice audio of the chip
#ifndef CONFIG_FM_RX_FLAT
#define CONFIG_FM_RX_FLAT false
#endif

#define SILENT_BLOCKS 10 ///< Only zeros for 200 ms: the chip sends nothing.

/**
 * What the loop thread works with, on the heap while it runs.
 */
struct rxAudio {
    struct rxFilter *filter;           ///< The filters.
    int16_t block[AUDIO_LOOP_SAMPLES]; ///< Filtered, to be played.
    uint8_t zeros;                     ///< Blocks of zeros at the start.
    bool heard;                        ///< Something else came.
};

static struct rxAudio *audio;
static pathId rxPath = -1;
static pathId speakerPath = -1;

/*
 * In the duplex loop the block played follows the one received at once, on
 * the same thread.
 */
static void take(const int16_t *samples, size_t count)
{
    memcpy(audio->block, samples, count * sizeof(*samples));

    for (size_t i = 0; !audio->heard && (i < count); i++)
        audio->heard = (samples[i] != 0);
    if (!audio->heard && (audio->zeros < SILENT_BLOCKS))
        audio->zeros++;

    rxFilter_process(audio->filter, audio->block, count);
}

static bool give(int16_t *samples, size_t count)
{
    memcpy(samples, audio->block, count * sizeof(*samples));
    return true;
}

bool fmRxFilter_start(void)
{
    if (!rxFilter_wanted(&state.settings) || audioLoop_busy())
        return false;

    // Not while a prompt plays: the caller tries again
    speakerPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
    if (speakerPath < 0)
        return false;

    // Its decoders listen to the input of this loop meanwhile
    fmRxId_pause();

    // A recording and the PC may take the received audio
    rxPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_BEEP);
    audio = calloc(1, sizeof(*audio));
    if (audio != NULL)
        audio->filter = rxFilter_create(speakerPath, CONFIG_FM_RX_FLAT);

    if ((rxPath >= 0) && (audio != NULL) && (audio->filter != NULL)
        && (audioLoop_startDuplex(AUDIO_LOOP_FM_FILTER, rxPath,
                                  AUDIO_RATE_HZ_8K, take, give)
            == 0)) {
        audioLoop_setOutput(AUDIO_LOOP_FM_FILTER, speakerPath);
        return true;
    }

    fmRxFilter_stop();
    return false;
}

bool fmRxFilter_running(void)
{
    return (audio != NULL) && audioLoop_running(AUDIO_LOOP_FM_FILTER)
        && (audio->zeros < SILENT_BLOCKS) && rxFilter_wanted(&state.settings);
}

void fmRxFilter_stop(void)
{
    audioLoop_stop(AUDIO_LOOP_FM_FILTER);
    audioPath_release(speakerPath);
    audioPath_release(rxPath);
    speakerPath = -1;
    rxPath = -1;

    if (audio != NULL)
        rxFilter_destroy(audio->filter);
    free(audio);
    audio = NULL;
}
