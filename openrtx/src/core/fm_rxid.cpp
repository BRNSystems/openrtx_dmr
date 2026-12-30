/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/fm_rxid.h"

#include <cstring>
#include <memory>
#include <new>
#include <pthread.h>

#include "core/SelcallDecoder.hpp"
#include "core/audio_loop.h"
#include "core/audio_path.h"
#include "core/audio_rate.h"

#define RETRY_MS 2000 ///< Time between two tries to get the audio.

/*
 * The decoder and heardId are shared with the audio loop thread, under
 * mutex; the rest is of the rtx thread.
 */
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static std::unique_ptr<SelcallDecoder> decoder;
static char heardId[SELCALL_DIGITS + 1];

static char shownId[SELCALL_DIGITS + 1];
static uint8_t running = SELCALL_OFF; ///< Standard of the decoder.
static pathId path = -1;
static uint32_t openedAt;             ///< Last try to get the audio.
static uint32_t signalAt;             ///< Last signal, or ID.
static bool tried;                    ///< openedAt is valid.

/*
 * A block of received audio, from the thread of the audio loop. At 16 kHz
 * two samples make one; the tones are far below the images.
 */
static void listen(const int16_t *samples, size_t count)
{
    pthread_mutex_lock(&mutex);
    if (decoder != nullptr) {
        bool found = false;
        if (count > AUDIO_LOOP_SAMPLES) {
            for (size_t i = 0; (i + 1) < count; i += 2) {
                const int16_t sample = (samples[i] + samples[i + 1]) / 2;
                found |= decoder->update(&sample, 1);
            }
        } else {
            found = decoder->update(samples, count);
        }

        if (found)
            memcpy(heardId, decoder->id(), sizeof(heardId));
    }
    pthread_mutex_unlock(&mutex);
}

static void closeAudio(void)
{
    if (path < 0)
        return;

    audioLoop_stop(AUDIO_LOOP_FM_RX);
    audioPath_release(path);
    path = -1;
}

/*
 * The lowest priority: whoever wants the received audio takes it.
 */
static void openAudio(const uint32_t now)
{
    if (tried && ((now - openedAt) < RETRY_MS))
        return;

    tried = true;
    openedAt = now;
    if (audioLoop_busy())
        return;

    path = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_BEEP);
    if (path < 0)
        return;

    if (audioLoop_start(AUDIO_LOOP_FM_RX, path, -1, AUDIO_RATE_HZ_8K, NULL)
        != 0)
        closeAudio();
}

static void start(const uint8_t standard)
{
    pthread_mutex_lock(&mutex);
    decoder.reset(new (std::nothrow) SelcallDecoder(standard));
    const bool ok = (decoder != nullptr);
    pthread_mutex_unlock(&mutex);

    if (ok) {
        running = standard;
        audioLoop_setListener(listen);
    }
}

void fmRxId_update(const uint8_t standard, const bool signal,
                   const uint32_t now)
{
    if (standard != running)
        fmRxId_stop();
    if ((standard == SELCALL_OFF) || (standard >= SELCALL_COUNT))
        return;
    if (running == SELCALL_OFF)
        start(standard);
    if (running == SELCALL_OFF)
        return;

    if ((path >= 0) && !audioLoop_running(AUDIO_LOOP_FM_RX))
        closeAudio();
    if (path < 0)
        openAudio(now);

    // An ID lasts for its over and some time after, not into the next over
    const uint32_t quiet = now - signalAt;
    if ((signal && (quiet > FM_RXID_GAP_MS)) || (quiet > FM_RXID_SHOW_MS))
        shownId[0] = '\0';
    if (signal)
        signalAt = now;

    pthread_mutex_lock(&mutex);
    if (heardId[0] != '\0') {
        memcpy(shownId, heardId, sizeof(shownId));
        heardId[0] = '\0';
        signalAt = now;
    }
    pthread_mutex_unlock(&mutex);
}

void fmRxId_stop(void)
{
    if (running == SELCALL_OFF)
        return;

    audioLoop_setListener(NULL);
    closeAudio();

    pthread_mutex_lock(&mutex);
    decoder.reset();
    heardId[0] = '\0';
    pthread_mutex_unlock(&mutex);

    shownId[0] = '\0';
    running = SELCALL_OFF;
    tried = false;
}

void fmRxId_get(char id[SELCALL_DIGITS + 1])
{
    memcpy(id, shownId, sizeof(shownId));
}
