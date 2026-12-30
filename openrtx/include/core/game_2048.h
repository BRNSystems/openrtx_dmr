/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_2048_H
#define GAME_2048_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 2048: numbers slide on a square of 16 cells, equal ones become their sum.
 */

#define G2048_SIDE 4

/**
 * State of a game.
 */
struct game2048 {
    uint32_t random;
    uint32_t score;
    uint8_t cells[G2048_SIDE][G2048_SIDE]; ///< 0, or the power of two.
    bool over;                             ///< No move is left.
};

/**
 * Start a game.
 *
 * @param game: its state.
 * @param seed: for the new numbers.
 */
void game2048_init(struct game2048 *game, const uint32_t seed);

/**
 * Slide the numbers. A new one comes if anything moved.
 *
 * @param game: the game.
 * @param dx: -1 left, 1 right, else 0.
 * @param dy: -1 up, 1 down, else 0.
 * @return true if anything moved.
 */
bool game2048_slide(struct game2048 *game, const int8_t dx, const int8_t dy);

#ifdef __cplusplus
}
#endif

#endif // GAME_2048_H
