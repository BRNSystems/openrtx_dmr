/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/roger_beep.h"
#include "core/utils.h"

/** Longest pattern, notes. */
#define ROGER_MAX_NOTES 5

/** Morse dit at 20 WPM, ms (1200 / WPM): a multiple of the 30 ms FM loop. */
#define ROGER_DIT_MS 60

struct rogerPattern {
    const char *name;
    struct rogerNote notes[ROGER_MAX_NOTES];
};

// clang-format off
static const struct rogerPattern patterns[ROGER_BEEP_COUNT] = {
    [ROGER_BEEP_OFF]      = { .name = "Off" },
    [ROGER_BEEP_SINGLE]   = {
        .name  = "Beep",
        .notes = { { 1000, 150 }, },
    },
    [ROGER_BEEP_HIGH_LOW] = {
        .name  = "High-low",
        .notes = { { 1200, 90 }, { 800, 90 }, },
    },
    [ROGER_BEEP_RISING]   = {
        .name  = "Rising",
        .notes = { { 800, 60 }, { 1000, 60 }, { 1200, 60 }, },
    },
    [ROGER_BEEP_K]        = {
        .name  = "K",
        .notes = {
            { 1000, 3 * ROGER_DIT_MS },
            { 0,    ROGER_DIT_MS },
            { 1000, ROGER_DIT_MS },
            { 0,    ROGER_DIT_MS },
            { 1000, 3 * ROGER_DIT_MS },
        },
    },
    [ROGER_BEEP_CHIRP]    = {
        .name  = "Chirp",
        .notes = { { 600, 30 }, { 900, 30 }, { 1200, 30 }, { 1500, 30 }, },
    },
};
// clang-format on

bool rogerBeep_note(const uint8_t pattern, const size_t step,
                    struct rogerNote *note)
{
    if ((pattern >= ROGER_BEEP_COUNT) || (step >= ROGER_MAX_NOTES))
        return false;

    // A zero length ends the pattern: unused entries are all zero
    const struct rogerNote *n = &patterns[pattern].notes[step];
    if (n->ms == 0)
        return false;

    *note = *n;
    return true;
}

const char *rogerBeep_name(const uint8_t pattern)
{
    if (pattern >= ARRAY_SIZE(patterns))
        return patterns[ROGER_BEEP_OFF].name;

    return patterns[pattern].name;
}
