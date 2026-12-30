/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef USB_SOUND_H
#define USB_SOUND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * USB sound card, the device independent half: the received audio or the
 * microphone, taken at 8 or 16 kHz (the audio_rate setting) through the
 * audio loop, and handed to the USB driver one 1 ms packet at a time. The
 * card shows the rate the audio runs at, so nothing is resampled: the
 * capture rate for the recording stream, 8 kHz for the PC's audio. With
 * usb_sound_48k it shows 48 kHz both ways instead, each sample repeated
 * 6 or 3 times by straight lines, and the PC's audio is taken down to
 * 8 kHz. A packet is one sample longer or shorter than the rate gives as
 * the ring fills or drains, which follows the clock of the PC without a
 * feedback endpoint.
 */

#define USB_SOUND_RATE_48K 48000 ///< Rate of the card with usb_sound_48k.
#define USB_SOUND_PACKET_MAX 49  ///< Samples in a packet, at most.
#define USB_SOUND_RING 512      ///< 8 kHz samples held, a power of two.
#define USB_SOUND_RING_MULT_MAX 2 ///< Capture ring factor at 16 kHz.
#define USB_SOUND_TARGET 256    ///< Ring fill aimed at, 32 ms.
#define USB_SOUND_VOX_LEVEL 328 ///< Above it a sample keys the VOX, -40 dBFS.
#define USB_SOUND_VOX_HANG_UNIT 100   ///< ms of a step of usb_vox_hang.
#define USB_SOUND_VOX_HANG_DEFAULT 5  ///< usb_vox_hang by default, 0.5 s.
#define USB_SOUND_VOX_HANG_MAX 30     ///< usb_vox_hang at most, 3 s.
#define USB_SOUND_SLACK 64      ///< Fill around the target left alone.

/**
 * Allocate the rings of both directions, once: they stay for good. Without
 * them the recording stream is silent and the PC's audio is dropped.
 *
 * @return 0, or -ENOMEM.
 */
int usbSound_allocate(void);

/**
 * The PC's direction of usbSound_allocate(), which calls it.
 *
 * @return 0, or -ENOMEM.
 */
int usbSound_allocatePlay(void);

/**
 * Whether the USB device shows the sound card, from the usb_sound setting:
 * the driver asks when the PC reads the descriptors.
 *
 * @return true when it does.
 */
bool usbSound_enabled(void);

/**
 * Whether the sound card records the microphone rather than the radio,
 * from the usb_sound setting.
 *
 * @return true for the microphone.
 */
bool usbSound_mic(void);

/**
 * The PC opened or closed the recording stream; from the USB interrupt.
 *
 * @param on: true when the stream is open.
 */
void usbSound_setStreaming(const bool on);

/**
 * Next 1 ms packet of the recording stream; from the USB interrupt.
 * Silence until the ring has filled up to the target, and on underrun.
 *
 * @param out: USB_SOUND_PACKET_MAX samples.
 * @return the number of samples written: the rate's samples per ms, one
 * more or one less.
 */
size_t usbSound_packet(int16_t *out);

/**
 * Rate of the recording stream the card should show, from the settings:
 * the capture rate, or 48 kHz with usb_sound_48k.
 *
 * @return Hz.
 */
uint32_t usbSound_inHz(void);

/**
 * Rate of the playback stream the card should show, from the settings:
 * 8 kHz, or 48 kHz with usb_sound_48k.
 *
 * @return Hz.
 */
uint32_t usbSound_outHz(void);

/**
 * The rates the card shows, set by the USB driver at enumeration; both
 * 48 kHz until it does. Empties both rings.
 *
 * @param inHz: recording stream, 48000 or a multiple of the capture rate.
 * @param outHz: playback stream, 48000 or 8000.
 */
void usbSound_setUsbRates(uint32_t inHz, uint32_t outHz);

/**
 * Set the rate of the samples that usbSound_push() gives, and empty the
 * ring: the ring, its target and its slack grow with it so they keep the
 * same time. At the next packet; call before starting the audio loop.
 *
 * @param hz: 8000 or 16000.
 */
void usbSound_setRate(uint32_t hz);

/**
 * Append samples at the rate usbSound_setRate() set (8 kHz at first) to
 * the ring; what does not fit is dropped. Called by the audio loop's
 * thread.
 *
 * @param samples: the samples.
 * @param count: how many.
 */
void usbSound_push(const int16_t *samples, size_t count);

/**
 * Empty the ring and restart the interpolation, at the next packet.
 */
void usbSound_reset(void);

/**
 * Start or stop the audio loop to follow the stream; from the device
 * thread. A recording, memo, playback or send the user started has the
 * audio first: the stream is silent while it runs.
 */
void usbSound_task(void);

/**
 * Make the PC enumerate the device again when what it was given no longer
 * matches the usb_sound setting: USB starts before the settings are read,
 * and the setting may change. Implemented by the USB driver of a target
 * with CONFIG_USB_SOUND; from the device thread, it may wait a few
 * milliseconds.
 */
void usbSound_refresh(void);

/**
 * The PC opened or closed the playback stream; from the USB interrupt.
 *
 * @param on: true when open.
 */
void usbSound_setPlaying(bool on);

/**
 * Count a USB frame, at every start of frame; from the USB interrupt.
 */
void usbSound_frame(void);

/**
 * Rate of the PC's playback packets; from usbSound_setUsbRates().
 *
 * @param hz: 48000 or 8000.
 */
void usbSound_setPlayRate(uint32_t hz);

/**
 * A playback packet from the PC, its samples taken to 8 kHz (at 48 kHz,
 * six at a time); from the USB interrupt.
 *
 * @param samples: the samples.
 * @param n: how many.
 */
void usbSound_received(const int16_t *samples, size_t n);

/**
 * Whether the PC plays: the stream is open and a packet came in the last
 * 50 ms.
 *
 * @return true while the PC plays.
 */
bool usbSound_playing(void);

/**
 * VOX on the PC's audio: it plays and a sample was above
 * USB_SOUND_VOX_LEVEL in the last hangMs.
 *
 * @param hangMs: ms of quiet before the VOX lets go.
 * @return true while the PC's audio should key the transmitter.
 */
bool usbSound_voxActive(const uint32_t hangMs);

/**
 * Source of the audio loop for TX and for the speaker: 8 kHz samples from
 * the PC, silence until enough are queued or when they run out. An
 * audioLoopSource.
 *
 * @param out: filled with n samples.
 * @param n: how many.
 * @return true, always: the PTT ends the TX, not the PC.
 */
bool usbSound_txSamples(int16_t *out, size_t n);

/**
 * Take the audio loop for a TX of the PC's audio: the recording stream
 * stops until usbSound_giveLoop(). From the rtx thread.
 *
 * @return true when the PC plays and the loop is free for the caller.
 */
bool usbSound_takeLoop(void);

/**
 * The operating mode changes. Before a mode that decodes the received audio
 * itself, the recording stream is stopped, and waited for: the mode may ask
 * for the audio only once, as it starts. From the rtx thread, before the new
 * mode is enabled.
 *
 * @param mode: enum opmode value of the new mode.
 */
void usbSound_setMode(const uint8_t mode);

/**
 * Whether the PC records silence because the radio uses the audio itself: a
 * mode that decodes it (SSTV, RTTY, M17, ...) or a recording. False in the
 * first second, for the short changes of a mode or a TX not to show.
 *
 * @return true while the recording stream is held off.
 */
bool usbSound_blocked(void);

/**
 * Give the audio loop back after the TX; from the rtx thread.
 */
void usbSound_giveLoop(void);

#ifdef __cplusplus
}
#endif

#endif // USB_SOUND_H
