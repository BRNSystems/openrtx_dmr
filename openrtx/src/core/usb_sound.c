/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/usb_sound.h"
#include "core/audio_loop.h"
#include "core/audio_path.h"
#include "core/state.h"
#include "core/trace.h"
#include "core/recorder.h"
#include "interfaces/delays.h"
#include <pthread.h>

#define UPSAMPLE (USB_SOUND_RATE / 8000) ///< USB samples per 8 kHz sample.
#define PACKET (USB_SOUND_RATE / 1000)   ///< Samples of a 1 ms packet.
#define RETRY_MS 500 ///< Wait before trying to open the audio loop again.

/*
 * Ring of 8 kHz samples. head is written by the audio loop's thread only,
 * tail and frac by the USB interrupt only: free running counters, so their
 * difference is the fill.
 */
static int16_t ring[USB_SOUND_RING];
static volatile uint32_t head;
static volatile uint32_t tail;
static uint8_t frac; ///< Position between ring[tail] and the next.
static bool filled;  ///< Up to the target once since the last reset.
static volatile bool resetWanted; ///< Taken by the reader, which owns tail.
static volatile bool streaming;

/*
 * The recording stream's hold on the audio loop, shared by the device
 * thread (usbSound_task()) and the rtx thread (a TX of the PC's audio).
 */
static pthread_mutex_t loopMutex = PTHREAD_MUTEX_INITIALIZER;
static bool running;      ///< The recording stream has the loop.
static bool txOwned;      ///< A TX of the PC's audio has it.
static pathId path = -1;  ///< Path of the recording stream.
static long long retryAt; ///< Next try at opening the loop.

bool usbSound_enabled(void)
{
    return state.settings.usbSound != USB_SOUND_OFF;
}

bool usbSound_mic(void)
{
    return state.settings.usbSound == USB_SOUND_MIC;
}

void usbSound_setStreaming(const bool on)
{
    if (on)
        resetWanted = true;
    streaming = on;
}

void usbSound_reset(void)
{
    resetWanted = true;
}

void usbSound_push(const int16_t *samples, size_t count)
{
    uint32_t h = head;

    for (size_t i = 0; i < count; i++) {
        if ((h - tail) >= USB_SOUND_RING)
            break;
        ring[h % USB_SOUND_RING] = samples[i];
        h++;
    }

    // The samples first, then the index the reader goes by
    __sync_synchronize();
    head = h;
}

/*
 * Packet length that steers the fill towards the target: one sample more
 * drains the ring a little faster, one less lets it fill.
 */
static size_t packetLength(const uint32_t fill)
{
    if (fill > (USB_SOUND_TARGET + USB_SOUND_SLACK))
        return PACKET + 1;
    if (fill < (USB_SOUND_TARGET - USB_SOUND_SLACK))
        return PACKET - 1;
    return PACKET;
}

static size_t silence(int16_t *out)
{
    for (size_t i = 0; i < PACKET; i++)
        out[i] = 0;
    return PACKET;
}

size_t usbSound_packet(int16_t *out)
{
    if (resetWanted) {
        resetWanted = false;
        tail = head;
        frac = 0;
        filled = false;
    }

    const uint32_t fill = head - tail;

    if ((filled == false) && (fill >= USB_SOUND_TARGET))
        filled = true;

    // The last sample of the packet sits between two ring samples
    const size_t len = packetLength(fill);
    const uint32_t need = ((frac + len - 1) / UPSAMPLE) + 2;
    if ((filled == false) || (fill < need)) {
        filled = false;
        return silence(out);
    }

    __sync_synchronize();
    uint32_t t = tail;
    for (size_t i = 0; i < len; i++) {
        const int32_t a = ring[t % USB_SOUND_RING];
        const int32_t b = ring[(t + 1) % USB_SOUND_RING];
        out[i] = (int16_t)(a + (((b - a) * frac) / UPSAMPLE));

        frac++;
        if (frac == UPSAMPLE) {
            frac = 0;
            t++;
        }
    }
    tail = t;

    return len;
}

/*
 * Tap of the audio loop: 20 ms blocks at 8 kHz.
 */
static void take(const int16_t *samples, size_t count)
{
    usbSound_push(samples, count);
}

/*
 * A recording, a memo, a playback or a send the user started takes the
 * audio paths first; the PC hears silence meanwhile. Auto recording does
 * not: it would cut the stream at every signal.
 */
static bool recorderBusy(void)
{
    struct recorderStatus st;

    recorder_getStatus(&st);
    if ((st.state == RECORDER_PLAYING) || (st.state == RECORDER_SENDING))
        return true;

    return (st.flags & (RECORDER_FLAG_MANUAL | RECORDER_FLAG_MEMO)) != 0;
}

static void stopCapture(const long long now)
{
    audioLoop_stop();
    audioPath_release(path);
    path = -1;
    running = false;
    retryAt = now + RETRY_MS;
    trace_event("usb sound off");
}

static void startCapture(const long long now)
{
    retryAt = now + RETRY_MS;
    const enum AudioSource src = usbSound_mic() ? SOURCE_MIC : SOURCE_RTX;
    path = audioPath_request(src, SINK_MCU, PRIO_RX);
    if (path < 0)
        return;

    usbSound_reset();
    if (audioLoop_start(path, -1, take) != 0) {
        audioPath_release(path);
        path = -1;
        return;
    }

    running = true;
    trace_event("usb sound on, src %u", (unsigned)src);
}

void usbSound_task(void)
{
    const long long now = getTick();
    const bool want = streaming && usbSound_enabled() && !recorderBusy();

    pthread_mutex_lock(&loopMutex);
    if (txOwned) {
        // The TX has the loop
    } else if (running) {
        // Closed by the PC, or the loop ended as its path was taken
        if (!want || !audioLoop_running())
            stopCapture(now);
    } else if (want && (now >= retryAt) && !audioLoop_running()) {
        // The loop serves one user: the recorder may hold it
        startCapture(now);
    }
    pthread_mutex_unlock(&loopMutex);
}

bool usbSound_takeLoop(void)
{
    if (!usbSound_enabled() || !usbSound_playing())
        return false;

    pthread_mutex_lock(&loopMutex);
    if (running)
        stopCapture(getTick());
    txOwned = true;
    pthread_mutex_unlock(&loopMutex);

    return true;
}

void usbSound_giveLoop(void)
{
    pthread_mutex_lock(&loopMutex);
    txOwned = false;
    pthread_mutex_unlock(&loopMutex);
}
