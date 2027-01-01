/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_COLORCODE_H
#define DMR_COLORCODE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Which colour code is on the channel. In simplex a radio sends in every other
 * slot, and the receiver finds a random colour code in the noise between: the
 * right one never comes twice in a row, but in half of the slots.
 */

#define DMR_CC_SLOTS 8 ///< Slots looked at, 30 ms each.
#define DMR_CC_VOTES 4 ///< Of them with the same colour code.

/**
 * The colour codes of the last slots.
 */
struct dmrColorCodes {
    uint8_t heard[DMR_CC_SLOTS]; ///< A ring, 0xFF where nothing was heard.
    uint8_t next;                ///< Where the next one goes.
};

/**
 * Forget what was heard.
 *
 * @param codes: the colour codes.
 */
void dmrColorCode_reset(struct dmrColorCodes *codes);

/**
 * Take the colour code of a slot.
 *
 * @param codes: the colour codes.
 * @param cc: the one of this slot.
 * @return true if it is the one on the channel.
 */
bool dmrColorCode_heard(struct dmrColorCodes *codes, const uint8_t cc);

#ifdef __cplusplus
}
#endif

#endif // DMR_COLORCODE_H
