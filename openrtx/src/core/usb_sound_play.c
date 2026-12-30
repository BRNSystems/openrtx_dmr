/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/usb_sound.h"
#include <errno.h>
#include <stdlib.h>

#define PLAY_TIMEOUT_FRAMES 50 ///< Frames without a packet: not playing.

/*
 * Ring of 8 kHz samples from the PC. head, sum and count are written by
 * the USB interrupt only, tail by the audio loop's thread only. On the heap
 * once the card was on, usbSound_allocate().
 */
static int16_t *ring;
static volatile uint32_t head;
static volatile uint32_t tail;
static int32_t sum;   ///< Sum of the USB samples of the 8 kHz one.
static uint8_t count; ///< How many are in sum.
static bool filled;   ///< Up to the target once since the stream opened.
static volatile bool open;
static volatile bool resetWanted;    ///< Taken by the reader.
static volatile uint32_t frame;      ///< USB frames, 1 ms each.
static volatile uint32_t lastPacket; ///< Frame of the last packet.
static volatile uint32_t lastLoud;   ///< Frame of the last loud packet.
static uint8_t downsample = USB_SOUND_RATE_48K / 8000; ///< USB per 8 kHz.

int usbSound_allocatePlay(void)
{
    if (ring == NULL) {
        int16_t *mem = calloc(USB_SOUND_RING, sizeof(int16_t));
        __atomic_store_n(&ring, mem, __ATOMIC_RELEASE);
    }

    return (ring == NULL) ? -ENOMEM : 0;
}

void usbSound_setPlayRate(const uint32_t hz)
{
    downsample = (uint8_t)(hz / 8000);
    sum = 0;
    count = 0;
    resetWanted = true;
}

void usbSound_setPlaying(const bool on)
{
    // Quiet until a loud packet comes
    lastLoud = frame - (USB_SOUND_VOX_HANG_MAX * USB_SOUND_VOX_HANG_UNIT);
    sum = 0;
    count = 0;
    resetWanted = true;
    open = on;
}

void usbSound_frame(void)
{
    frame++;
}

bool usbSound_playing(void)
{
    // Read first: a packet that comes in between is not after the frame
    const uint32_t last = lastPacket;

    return open && ((frame - last) < PLAY_TIMEOUT_FRAMES);
}

bool usbSound_voxActive(const uint32_t hangMs)
{
    const uint32_t last = lastLoud; // Read first, as in usbSound_playing()

    return usbSound_playing() && ((frame - last) < hangMs);
}

void usbSound_received(const int16_t *samples, const size_t n)
{
    uint32_t h = head;

    if (ring == NULL)
        return;

    lastPacket = frame;
    for (size_t i = 0; i < n; i++) {
        if ((samples[i] > USB_SOUND_VOX_LEVEL)
            || (samples[i] < -USB_SOUND_VOX_LEVEL))
            lastLoud = frame;

        // At 48 kHz the average of six: a low-pass good enough for voice
        // and modems
        sum += samples[i];
        count++;
        if (count < downsample)
            continue;

        if ((h - tail) < USB_SOUND_RING) {
            ring[h % USB_SOUND_RING] = (int16_t)(sum / downsample);
            h++;
        }
        sum = 0;
        count = 0;
    }

    __sync_synchronize();
    head = h;
}

bool usbSound_txSamples(int16_t *out, const size_t n)
{
    if (resetWanted) {
        resetWanted = false;
        tail = head;
        filled = false;
    }

    uint32_t fill = head - tail;
    if ((filled == false) && (fill >= USB_SOUND_TARGET))
        filled = true;

    if ((filled == false) || (fill < n)) {
        filled = false;
        for (size_t i = 0; i < n; i++)
            out[i] = 0;
        return true;
    }

    // The PC's clock and ours differ a little: drop or repeat one sample
    // when the fill strays from the target
    __sync_synchronize();
    uint32_t t = tail;
    if (fill > (USB_SOUND_TARGET + USB_SOUND_SLACK))
        t++;

    for (size_t i = 0; i < n; i++) {
        out[i] = ring[t % USB_SOUND_RING];
        if ((i != 0) || (fill >= (USB_SOUND_TARGET - USB_SOUND_SLACK)))
            t++;
    }
    tail = t;

    return true;
}
