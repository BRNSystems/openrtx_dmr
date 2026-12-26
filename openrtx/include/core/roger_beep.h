/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ROGER_BEEP_H
#define ROGER_BEEP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * FM roger beep patterns, the values of settings_t.rogerBeep
 * (docs/specs/roger-beep.md). Values past the last pattern mean Off.
 */
// clang-format off
enum rogerBeep {
    ROGER_BEEP_OFF      = 0, ///< No beep.
    ROGER_BEEP_SINGLE   = 1, ///< One 1000 Hz beep.
    ROGER_BEEP_HIGH_LOW = 2, ///< 1200 Hz then 800 Hz.
    ROGER_BEEP_RISING   = 3, ///< 800, 1000, 1200 Hz.
    ROGER_BEEP_K        = 4, ///< Morse K at 20 WPM.
    ROGER_BEEP_CHIRP    = 5, ///< Four fast rising notes.
    ROGER_BEEP_COUNT,        ///< Number of choices, not a pattern.
};
// clang-format on

/**
 * One note of a roger beep pattern.
 */
struct rogerNote {
    uint16_t freqHz; ///< Tone frequency, 0 for a silent gap.
    uint16_t ms;     ///< Note length.
};

/**
 * Note of a roger beep pattern.
 *
 * @param pattern: the pattern, enum rogerBeep.
 * @param step: the note index, from 0.
 * @param note: filled with the note.
 * @return true if the pattern has a note at step, false past its end and
 * for Off or an unknown pattern.
 */
bool rogerBeep_note(const uint8_t pattern, const size_t step,
                    struct rogerNote *note);

/**
 * Name of a roger beep pattern, for the menu.
 *
 * @param pattern: the pattern, enum rogerBeep.
 * @return the name; "Off" for an unknown pattern.
 */
const char *rogerBeep_name(const uint8_t pattern);

#ifdef __cplusplus
}
#endif

#endif // ROGER_BEEP_H
