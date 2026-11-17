/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DTMF_H
#define DTMF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DTMF transmitter: digits 0-9, *, # and A-D as dual tones (ITU-T Q.23),
 * for repeater control and caller identification on FM.
 */

#define DTMF_TONE_MS 100 ///< Duration of a digit.
#define DTMF_GAP_MS 100  ///< Silence after a digit.
#define DTMF_LEAD_MS 200 ///< Silence before the first digit, for the PTT.

/**
 * Transmitter state.
 */
struct dtmf_generator {
    const char *digits; ///< Digits being sent, not copied.
    size_t len;         ///< Number of digits.
    uint32_t sample;    ///< Samples generated in the current period.
    uint32_t toneSamples;
    uint32_t gapSamples;
    uint32_t leadSamples;
    uint32_t phase[2]; ///< Low and high tone phases.
    uint32_t step[2];  ///< Low and high tone phase steps.
    uint32_t sampleRate;
    size_t index;      ///< Digit being sent.
    bool lead;         ///< In the lead-in silence.
};

/**
 * Frequencies of a digit.
 *
 * @param digit: 0-9, *, #, A-D or a-d.
 * @param low: low group frequency, in Hz.
 * @param high: high group frequency, in Hz.
 * @return true if digit is a DTMF digit.
 */
bool dtmf_frequencies(const char digit, uint16_t *low, uint16_t *high);

/**
 * @param digits: text.
 * @param len: text length.
 * @return true if every character is a DTMF digit, and there is one.
 */
bool dtmf_valid(const char *digits, const size_t len);

/**
 * Prepare the transmission of digits.
 *
 * @param gen: transmitter state.
 * @param digits: digits to send; must stay valid until the end.
 * @param len: number of digits.
 * @param sampleRate: audio sample rate, in Hz.
 * @return true, false if the digits are not all DTMF digits.
 */
bool dtmf_init(struct dtmf_generator *gen, const char *digits, const size_t len,
               const uint32_t sampleRate);

/**
 * Generate the next audio samples.
 *
 * @param gen: transmitter state.
 * @param out: destination.
 * @param count: samples wanted.
 * @return samples written, fewer than count after the last digit.
 */
size_t dtmf_render(struct dtmf_generator *gen, int16_t *out,
                   const size_t count);

#ifdef __cplusplus
}
#endif

#endif // DTMF_H
