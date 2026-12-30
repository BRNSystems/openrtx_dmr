/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_RANDOM_H
#define GAME_RANDOM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Next number of a small random generator (xorshift), for games.
 *
 * @param state: its state, changed; any value.
 * @param range: numbers wanted, above 0.
 * @return a number from 0 to range - 1.
 */
uint32_t game_random(uint32_t *state, const uint32_t range);

#ifdef __cplusplus
}
#endif

#endif // GAME_RANDOM_H
