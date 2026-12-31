/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SELCALL_H
#define SELCALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/roger_beep.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Digits of a 5-tone ID. */
#define SELCALL_DIGITS 5

/** Tones of a standard: the ten digits, then the repeat tone. */
#define SELCALL_TONES 11
#define SELCALL_REPEAT_TONE 10

/**
 * 5-tone standards, the values of settings_t.selcallStd
 * (docs/specs/selcall.md). Values past the last mean Off.
 */
// clang-format off
enum selcallStd {
    SELCALL_OFF   = 0, ///< No 5-tone ID.
    SELCALL_ZVEI1 = 1, ///< ZVEI1, 70 ms tones.
    SELCALL_CCIR  = 2, ///< CCIR, 100 ms tones.
    SELCALL_EEA   = 3, ///< EEA, 40 ms tones.
    SELCALL_COUNT,     ///< Number of choices, not a standard.
};
// clang-format on

/**
 * When the 5-tone ID is sent, the values of settings_t.selcallWhen.
 */
// clang-format off
enum selcallWhen {
    SELCALL_AT_PRESS   = 0, ///< At PTT press, before the microphone.
    SELCALL_AT_RELEASE = 1, ///< At PTT release, before the roger beep.
    SELCALL_AT_BOTH    = 2, ///< At press and at release.
    SELCALL_AT_NEVER   = 3, ///< Not sent: the standard is for receiving.
};
// clang-format on

/**
 * Tone of a 5-tone ID, the repeat tone in place of a digit equal to the
 * tone sent before it: "111" goes out as 1, repeat, 1.
 *
 * @param standard: the standard, enum selcallStd.
 * @param id: the ID, SELCALL_DIGITS characters, not NUL terminated.
 * @param step: the tone index, from 0.
 * @param note: filled with the tone.
 * @return true if there is a tone at step; false past the last digit, for
 * an ID that is not all digits, and for Off or an unknown standard.
 */
bool selcall_note(const uint8_t standard, const char *id, const size_t step,
                  struct rogerNote *note);

/**
 * Frequency of a tone.
 *
 * @param standard: the standard, enum selcallStd.
 * @param tone: a digit or SELCALL_REPEAT_TONE.
 * @return the frequency in Hz, 0 for Off or an unknown standard or tone.
 */
uint16_t selcall_toneHz(const uint8_t standard, const size_t tone);

/**
 * Length of the tones of a standard.
 *
 * @param standard: the standard, enum selcallStd.
 * @return the length in ms, 0 for Off or an unknown standard.
 */
uint16_t selcall_toneMs(const uint8_t standard);

/**
 * Name of a 5-tone standard, for the menu.
 *
 * @param standard: the standard, enum selcallStd.
 * @return the name; "Off" for an unknown standard.
 */
const char *selcall_name(const uint8_t standard);

/**
 * Check whether the ID is sent at PTT press or at release.
 *
 * @param when: enum selcallWhen.
 * @param release: true for PTT release, false for PTT press.
 * @return true if the ID is sent then.
 */
bool selcall_sendsAt(const uint8_t when, const bool release);

/**
 * State of a call under way, see selcall_startCall().
 */
struct selcall_generator {
    char id[SELCALL_DIGITS];
    uint8_t standard;    ///< enum selcallStd.
    uint8_t step;        ///< Tone, 0 is the silence before the first.
    uint32_t sampleRate;
    uint32_t left;       ///< Samples of the tone to come.
    uint32_t phase;      ///< Turns, times 2^32.
    uint32_t phaseStep;  ///< Per sample, 0 for silence.
};

/**
 * Check the ID of a station to call.
 *
 * @param id: the characters.
 * @param length: number of them.
 * @return true for SELCALL_DIGITS digits.
 */
bool selcall_valid(const char *id, const size_t length);

/**
 * Prepare to send the ID of a station: half a second of silence, in which its
 * receiver opens, then the tones.
 *
 * @param gen: state.
 * @param standard: enum selcallStd.
 * @param id: SELCALL_DIGITS digits.
 * @param sampleRate: of the audio, Hz.
 * @return false for Off, an unknown standard or an ID with other characters.
 */
bool selcall_startCall(struct selcall_generator *gen, const uint8_t standard,
                       const char *id, const uint32_t sampleRate);

/**
 * Next samples of a call.
 *
 * @param gen: state.
 * @param out: filled with audio.
 * @param count: room in it, samples.
 * @return samples written, less than count at the end.
 */
size_t selcall_render(struct selcall_generator *gen, int16_t *out,
                      const size_t count);

#ifdef __cplusplus
}
#endif

#endif // SELCALL_H
