/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef POCSAG_MODULATOR_H
#define POCSAG_MODULATOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "protocols/data/pocsag.h"

#ifdef __cplusplus
extern "C" {
#endif

/** State for streaming packed POCSAG bits as NRZ baseband samples. */
struct pocsag_modulator {
    const uint8_t *frame;
    size_t bit_count;
    size_t bit_position;
    uint64_t sample_phase;
    uint32_t sample_rate;
    int32_t comp_lowpass; ///< Compensation low-pass state, Q8.
    uint16_t baud;
    uint16_t comp_gain;   ///< Compensation gain, Q8; 0 when disabled.
    uint16_t comp_beta;   ///< Compensation low-pass coefficient, Q16.
    int16_t amplitude;
    int16_t slew;  ///< Largest step between samples, 0 for no limit.
    int16_t level; ///< Last sample before the compensation.
    bool inverted;
};

/**
 * State for streaming POCSAG NRZ discriminator samples into the decoder.
 *
 * The slicer works on any DC level, so raw unsigned ADC samples and signed
 * audio both work: the decision threshold follows the mean of the smoothed
 * signal, fast while it waits for a sync codeword, slow during a frame.
 */
struct pocsag_demodulator {
    size_t capture_bits;   ///< Bits of the frame captured so far.
    uint32_t sample_rate;  ///< Input sample rate, Hz.
    uint32_t baud;         ///< Bit rate.
    uint32_t bit_phase;    ///< Clock phase, a bit ends at sample_rate.
    uint32_t sync_shift;   ///< Last 32 bits, while waiting for a sync.
    int32_t smooth;        ///< Low-passed signal, Q8.
    int32_t mean;          ///< Mean of the smoothed signal (threshold), Q8.
    int32_t integral;      ///< Sum of the signal over the current bit.
    uint8_t smooth_shift;  ///< Low-pass time constant, power of two.
    uint8_t fast_shift;    ///< Threshold time constant waiting for a sync.
    uint8_t slow_shift;    ///< Threshold time constant during a frame.
    uint8_t sync_bits;     ///< Valid bits in sync_shift, up to 32.
    uint8_t primed : 1,    ///< Filters started from the first sample.
        level : 1,         ///< Last sliced level.
        timing_locked : 1, ///< A transition has set the bit clock.
        capturing : 1,     ///< Capturing a frame after a sync.
        _reserved : 4;
    uint8_t frame[POCSAG_BATCH_COUNT * POCSAG_BATCH_BYTES]; ///< Captured bits.
};

/**
 * Initialise a POCSAG NRZ sample stream.
 *
 * Logical one is mapped to negative baseband (lower RF frequency) unless
 * `inverted` is true. The frame is consumed MSB first and must remain valid
 * until generation completes.
 *
 * @return true on success.
 */
bool pocsag_modulator_init(struct pocsag_modulator *modulator,
                           const uint8_t *frame, size_t frame_size,
                           uint32_t sample_rate, uint16_t baud,
                           int16_t amplitude, bool inverted);

/**
 * Pre-compensate a transmitter whose frequency response to the baseband is
 * flat above a corner and boosted below it, as with a two-point modulator
 * whose low-frequency path dominates: the output becomes
 * x + gain * (x - lowpass(x)). For a transmitter that passes a fraction B of
 * the signal at once and the rest with a time constant tau, use
 * gain = B / (1 - B) and time_constant = (1 - B) * tau. The peak output is
 * (1 + 2 * gain) times the amplitude: choose the amplitude accordingly.
 *
 * @param gain_q8: high-frequency boost, Q8 (256 = 1.0); 0 disables it.
 * @param time_constant_us: low-pass time constant, in microseconds.
 */
void pocsag_modulator_set_compensation(struct pocsag_modulator *modulator,
                                       uint16_t gain_q8,
                                       uint32_t time_constant_us);

/**
 * Round the edges between the bits, for a narrower signal. Call after
 * pocsag_modulator_init().
 *
 * @param samples: samples of an edge, at most those of a bit.
 */
void pocsag_modulator_setSlope(struct pocsag_modulator *modulator,
                               const uint8_t samples);

/**
 * Generate up to `capacity` samples into a caller-owned buffer.
 *
 * @return number of samples produced; zero after the frame is complete.
 */
size_t pocsag_modulator_generate(struct pocsag_modulator *modulator,
                                 int16_t *output, size_t capacity);

/**
 * Initialise a POCSAG NRZ discriminator receiver.
 *
 * @return true on success.
 */
bool pocsag_demodulator_init(struct pocsag_demodulator *demodulator,
                             uint32_t sample_rate, uint16_t baud);

/**
 * Consume discriminator samples and attempt a decode after a complete batch
 * pair is acquired. The output text is only modified when a page is decoded.
 *
 * @return true when a page was decoded.
 */
bool pocsag_demodulator_process(struct pocsag_demodulator *demodulator,
                                const int16_t *samples, size_t sample_count,
                                struct pocsag_address *sender, char *message,
                                size_t message_capacity);

#ifdef __cplusplus
}
#endif

#endif // POCSAG_MODULATOR_H