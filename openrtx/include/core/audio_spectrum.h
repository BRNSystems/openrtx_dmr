/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AUDIO_SPECTRUM_H
#define AUDIO_SPECTRUM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Spectrum of the received audio, docs/specs/comfort.md. Whoever has the
 * audio of the receiver, core/fm_rxid.h in FM, gives it a copy while it is
 * open. About 4 KB on the heap meanwhile.
 */

#define SPECTRUM_SAMPLES 256                 ///< Of a block, a power of 2.
#define SPECTRUM_BINS (SPECTRUM_SAMPLES / 2) ///< From 0 to 4 kHz.
#define SPECTRUM_RATE 8000                   ///< Samples per second.
#define SPECTRUM_FLOOR (-90)                 ///< Lowest level, dB.

/**
 * A spectrum, in dB below a sine of full scale.
 */
struct audioSpectrum {
    int8_t level[SPECTRUM_BINS]; ///< Of the last block.
    int8_t peak[SPECTRUM_BINS];  ///< Highest ones, they fall slowly.
    uint16_t strongest;          ///< Hz, 0 without any audio yet.
    int16_t wave[SPECTRUM_SAMPLES]; ///< The block itself.
    /// Frequency of the tone in the last second, tenths of Hz; 0 for none.
    uint32_t tone;
};

/**
 * Start to take audio.
 *
 * @return 0, or -ENOMEM.
 */
int audioSpectrum_open(void);

/**
 * Stop, and free the memory. Safe when it is closed.
 */
void audioSpectrum_close(void);

/**
 * @return true while it is open: the audio is wanted.
 */
bool audioSpectrum_isOpen(void);

/**
 * Give audio, from the thread that has it: only copied, and dropped while the
 * last block has not been used yet.
 *
 * @param samples: at SPECTRUM_RATE, or a multiple of it.
 * @param count: their number.
 * @param rate: samples per second.
 */
void audioSpectrum_feed(const int16_t *samples, const size_t count,
                        const uint32_t rate);

/**
 * Compute the spectrum when a block is complete, and take the tone counted. Only the thread that opens
 * and closes it may call this.
 *
 * @param spectrum: updated; all zero before the first call.
 * @return true if it was.
 */
bool audioSpectrum_update(struct audioSpectrum *spectrum);

#ifdef __cplusplus
}
#endif

#endif // AUDIO_SPECTRUM_H
