/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/selcall.h"

#include <math.h>
#include <string.h>

#include "core/utils.h"

#define CALL_LEAD_MS 500U   ///< Silence before a call.
#define CALL_LEVEL 12000.0f ///< As DTMF, see dtmf.c.

/*
 * Standard tone tables, digits 0-9 then the repeat tone, Hz: the published
 * ZVEI1, CCIR and EEA tables (docs/specs/selcall.md), verify on the radio.
 */
static const uint16_t zvei1Tones[SELCALL_TONES] = {
    2400, 1060, 1160, 1270, 1400, 1530, 1670, 1830, 2000, 2200, 2600,
};

static const uint16_t ccirTones[SELCALL_TONES] = {
    1981, 1124, 1197, 1275, 1358, 1446, 1540, 1640, 1747, 1860, 2110,
};

struct selcallStandard {
    const char *name;
    const uint16_t *tones;
    uint16_t toneMs;
};

static const struct selcallStandard standards[SELCALL_COUNT] = {
    [SELCALL_OFF] = { .name = "Off" },
    [SELCALL_ZVEI1] = { .name = "ZVEI1", .tones = zvei1Tones, .toneMs = 70 },
    [SELCALL_CCIR] = { .name = "CCIR", .tones = ccirTones, .toneMs = 100 },
    [SELCALL_EEA] = { .name = "EEA", .tones = ccirTones, .toneMs = 40 },
};

static bool isDigit(const char c)
{
    return (c >= '0') && (c <= '9');
}

/*
 * Tone table index of each digit of an ID up to step: the repeat tone where
 * a digit equals the tone sent before it.
 */
static size_t toneIndex(const char *id, const size_t step)
{
    size_t prev = SELCALL_REPEAT_TONE;

    for (size_t i = 0; i < step; i++) {
        const size_t digit = (size_t)(id[i] - '0');
        prev = (digit == prev) ? SELCALL_REPEAT_TONE : digit;
    }

    const size_t digit = (size_t)(id[step] - '0');
    return (digit == prev) ? SELCALL_REPEAT_TONE : digit;
}

bool selcall_note(const uint8_t standard, const char *id, const size_t step,
                  struct rogerNote *note)
{
    if ((standard >= SELCALL_COUNT) || (standard == SELCALL_OFF)
        || (step >= SELCALL_DIGITS))
        return false;

    // A short or wrong ID sends nothing rather than part of itself
    for (size_t i = 0; i < SELCALL_DIGITS; i++) {
        if (!isDigit(id[i]))
            return false;
    }

    const struct selcallStandard *std = &standards[standard];
    note->freqHz = std->tones[toneIndex(id, step)];
    note->ms = std->toneMs;
    return true;
}

uint16_t selcall_toneHz(const uint8_t standard, const size_t tone)
{
    if ((standard >= SELCALL_COUNT) || (standard == SELCALL_OFF)
        || (tone >= SELCALL_TONES))
        return 0;

    return standards[standard].tones[tone];
}

uint16_t selcall_toneMs(const uint8_t standard)
{
    return (standard < SELCALL_COUNT) ? standards[standard].toneMs : 0;
}

const char *selcall_name(const uint8_t standard)
{
    if (standard >= ARRAY_SIZE(standards))
        return standards[SELCALL_OFF].name;

    return standards[standard].name;
}

bool selcall_sendsAt(const uint8_t when, const bool release)
{
    if (when == SELCALL_AT_BOTH)
        return true;

    return release ? (when == SELCALL_AT_RELEASE) : (when == SELCALL_AT_PRESS);
}

bool selcall_valid(const char *id, const size_t length)
{
    if (length != SELCALL_DIGITS)
        return false;

    for (size_t i = 0; i < length; i++) {
        if ((id[i] < '0') || (id[i] > '9'))
            return false;
    }

    return true;
}

bool selcall_startCall(struct selcall_generator *gen, const uint8_t standard,
                       const char *id, const uint32_t sampleRate)
{
    if (!selcall_valid(id, SELCALL_DIGITS) || (selcall_toneMs(standard) == 0))
        return false;

    memset(gen, 0, sizeof(*gen));
    memcpy(gen->id, id, sizeof(gen->id));
    gen->standard = standard;
    gen->sampleRate = sampleRate;
    gen->left = sampleRate * CALL_LEAD_MS / 1000;

    return true;
}

size_t selcall_render(struct selcall_generator *gen, int16_t *out,
                      const size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (gen->left == 0) {
            struct rogerNote note;
            if (!selcall_note(gen->standard, gen->id, gen->step, &note))
                return i;

            gen->step++;
            gen->left = gen->sampleRate * note.ms / 1000;
            gen->phaseStep = (uint32_t)(((uint64_t)note.freqHz << 32)
                                        / gen->sampleRate);
        }

        const float turns = (float)gen->phase / 4294967296.0f;
        out[i] = (gen->phaseStep == 0) ?
                     0 :
                     (int16_t)(CALL_LEVEL * sinf(6.2831853f * turns));
        gen->phase += gen->phaseStep;
        gen->left--;
    }

    return count;
}
