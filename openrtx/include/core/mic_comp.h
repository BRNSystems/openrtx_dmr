/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MIC_COMP_H
#define MIC_COMP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Compressor of the transmitted microphone (docs/specs/mic-comp.md): quiet
 * speech is raised, loud speech lowered, a pause left as it is. Pure integer
 * arithmetic, no memory of its own.
 */

/**
 * Setting mic_comp: the most a quiet voice is raised.
 */
enum micCompMode {
    MIC_COMP_OFF = 0, ///< Samples are left alone.
    MIC_COMP_LIGHT,   ///< By 6 dB.
    MIC_COMP_MEDIUM,  ///< By 12 dB.
    MIC_COMP_STRONG,  ///< By 18 dB.
    MIC_COMP_NUM,     ///< Number of choices, not a choice.
};

/**
 * State of one over.
 */
struct micComp {
    uint32_t level; ///< Peak level followed, 1/256 of a sample's unit.
    uint16_t gain;  ///< Gain at the end of the last samples, 1/256.
};

/**
 * Begin an over, at the gain 1.
 *
 * @param c: its state.
 */
void micComp_reset(struct micComp *c);

/**
 * Compress samples in place.
 *
 * @param c: state of the over.
 * @param mode: enum micCompMode.
 * @param samples: samples at 8 kHz.
 * @param count: their number.
 */
void micComp_apply(struct micComp *c, const uint8_t mode, int16_t *samples,
                   const size_t count);

#ifdef __cplusplus
}
#endif

#endif // MIC_COMP_H
