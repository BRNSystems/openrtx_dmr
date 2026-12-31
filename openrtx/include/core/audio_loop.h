/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AUDIO_LOOP_H
#define AUDIO_LOOP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/audio_path.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Audio through the MCU: a thread reads an input path in 20 ms blocks of
 * samples at 8 or 16 kHz (core/audio_rate.h), filtered as the Codec2
 * encoder filters them (DC block, gain, decimation), hands each block to a
 * tap and, with an output path, writes it there: at AUDIO_OUT_HZ to the
 * transmitter, at AUDIO_SPK_HZ to the speaker, as every decoder feeds it.
 * The FM OpMode uses it for TX through the MCU, the voice recorder for its
 * WAV capture (core/rec_capture.h). Without an input, it writes the blocks
 * of a source instead (a recording sent). Duplex, the input goes to the
 * tap and a source's 8 kHz blocks to an output that may come and go (the
 * USB sound card: recording stream and the PC's audio on the speaker).
 */

#define AUDIO_LOOP_SAMPLES 160 ///< Samples of a block at 8 kHz, 20 ms.

/**
 * Who started the loop. One user holds it at a time, from different
 * threads, so each stops and asks after its own loop only.
 */
enum audioLoopUser {
    AUDIO_LOOP_FM_TX,     ///< FM OpMode: TX through the MCU, a send.
    AUDIO_LOOP_RECORDER,  ///< Voice recorder: WAV capture.
    AUDIO_LOOP_USB_SOUND, ///< USB sound card: the recording stream.
    AUDIO_LOOP_FM_RX,     ///< FM caller ID; gives way to every other user.
    AUDIO_LOOP_MIC_VOX,   ///< VOX listening; gives way as well.
    AUDIO_LOOP_FM_FILTER, ///< FM voice through the filters; as well.
};

/**
 * Called from the loop thread with each block.
 *
 * @param samples: a block of samples at the rate of the loop.
 * @param count: their number, audioRate_block() of the rate.
 */
typedef void (*audioLoopTap)(const int16_t *samples, size_t count);

/**
 * Set a second consumer of the received audio, called from the loop thread
 * with each input block that comes from the receiver, whoever holds the
 * loop.
 *
 * @param listener: called with each block at the rate of the loop, or NULL.
 */
void audioLoop_setListener(audioLoopTap listener);

/**
 * Called from the loop thread for each block to write out.
 *
 * @param samples: filled with a block of samples at the rate of the loop.
 * @param count: their number.
 * @return false when there is no more: the loop ends.
 */
typedef bool (*audioLoopSource)(int16_t *samples, size_t count);

/**
 * Start the loop.
 *
 * @param user: who starts it.
 * @param in: an open input path to the MCU.
 * @param out: an open output path from the MCU, or a negative value for
 * none.
 * @param rate: loop rate, 8000 or 16000 Hz. Anything transmitted stays at
 * 8000.
 * @param tap: called with each block, or NULL.
 * @return 0, -EBUSY if running, -EINVAL for another rate, -ENOMEM.
 */
int audioLoop_start(const enum audioLoopUser user, const pathId in,
                    const pathId out, const uint32_t rate, audioLoopTap tap);

/**
 * Start the loop without an input: the source's blocks to the output.
 *
 * @param user: who starts it.
 * @param out: an open output path from the MCU.
 * @param rate: loop rate, 8000 or 16000 Hz.
 * @param source: gives each block.
 * @return 0, -EBUSY if running, -EINVAL for another rate, -ENOMEM.
 */
int audioLoop_startSource(const enum audioLoopUser user, const pathId out,
                          const uint32_t rate, audioLoopSource source);

/**
 * Start the loop on an input, with an output given later: the input's
 * blocks to the tap and, while an output is set and its path open, the
 * source's blocks to it. A suspended output path stops the output stream
 * and the input goes on; it starts again when the path is resumed.
 *
 * @param user: who starts it.
 * @param in: an open input path to the MCU.
 * @param rate: loop rate, 8000 or 16000 Hz.
 * @param tap: called with each input block.
 * @param source: gives each output block, AUDIO_LOOP_SAMPLES at 8 kHz.
 * @return 0, -EBUSY if running, -EINVAL for another rate, -ENOMEM.
 */
int audioLoop_startDuplex(const enum audioLoopUser user, const pathId in,
                          const uint32_t rate, audioLoopTap tap,
                          audioLoopSource source);

/**
 * Set the output of this user's duplex loop; any thread. The loop thread
 * takes it at its next block. Nothing for another user's loop.
 *
 * @param user: whose loop.
 * @param out: an open output path from the MCU, or a negative value for
 * none.
 */
void audioLoop_setOutput(const enum audioLoopUser user, const pathId out);

/**
 * Stop the loop and wait for its thread, if this user started it: a loop
 * another user holds stays.
 *
 * @param user: who stops it.
 */
void audioLoop_stop(const enum audioLoopUser user);

/**
 * Stop a loop that gives way to others, before the audio it reads is used
 * without a loop, as by a vocoder.
 */
void audioLoop_yield(void);

/**
 * @param user: whose loop.
 * @return true while the thread of this user's loop runs; it ends by
 * itself when a path closes.
 */
bool audioLoop_running(const enum audioLoopUser user);

/**
 * @return true while any user holds the loop, even after its thread ended,
 * until that user stops it: audioLoop_start() returns -EBUSY meanwhile.
 * False for those that give way, whose loop ends when another one starts.
 */
bool audioLoop_busy(void);

/**
 * @return the loudest sample of the last block, 0 - 32767, for a level
 * meter.
 */
uint16_t audioLoop_peak(void);

#ifdef __cplusplus
}
#endif

#endif // AUDIO_LOOP_H
