/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_FOUR_H
#define GAME_FOUR_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Four in a row: two sides drop stones into columns.
 */

#define FOUR_COLUMNS 7
#define FOUR_ROWS 6

/**
 * State of a game.
 */
struct four {
    int8_t cells[FOUR_COLUMNS][FOUR_ROWS]; ///< 1 first side, -1 the other.
    uint8_t height[FOUR_COLUMNS];          ///< Stones in a column.
    uint8_t stones;                        ///< Stones in all.
    int8_t winner;                         ///< Side that won, or 0.
};

/**
 * Start a game.
 *
 * @param game: its state.
 */
void four_init(struct four *game);

/**
 * @param game: the game.
 * @return the side to move: 1 or -1.
 */
int8_t four_side(const struct four *game);

/**
 * @param game: the game.
 * @return true if a side won or the field is full.
 */
bool four_over(const struct four *game);

/**
 * Drop a stone of the side to move.
 *
 * @param game: the game.
 * @param column: the column.
 * @return false if it is full, or the game is over.
 */
bool four_play(struct four *game, const uint8_t column);

/**
 * Find a column for the side to move.
 *
 * @param game: the game, not over.
 * @param depth: stones looked ahead, from 1.
 * @param seed: chooses among columns that are as good.
 * @param stop: set to true from elsewhere to give up.
 * @return the column, -ENOENT when the game is over, -EINTR when stopped.
 */
int four_think(const struct four *game, const uint8_t depth,
               const uint32_t seed, const volatile bool *stop);

#ifdef __cplusplus
}
#endif

#endif // GAME_FOUR_H
