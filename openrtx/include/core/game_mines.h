/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_MINES_H
#define GAME_MINES_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Mines: open every cell without one; a number tells the mines around.
 */

#define MINES_COLUMNS 12
#define MINES_ROWS 8

/**
 * Flags of a cell, above the number of mines around it.
 */
enum minesCell {
    MINES_AROUND = 0x0F, ///< Mask of the number.
    MINES_MINE = 0x10,
    MINES_OPEN = 0x20,
    MINES_FLAG = 0x40,
};

/**
 * State of a game.
 */
struct mines {
    uint32_t random;
    uint8_t cells[MINES_ROWS][MINES_COLUMNS]; ///< enum minesCell.
    uint8_t mines;                            ///< Mines on the field.
    uint8_t flags;                            ///< Flags set.
    uint8_t open;                             ///< Cells opened.
    bool laid; ///< The mines are there: from the first cell opened on.
    bool over;
    bool won;
};

/**
 * Start a game.
 *
 * @param game: its state.
 * @param level: 0 to 2, how many mines.
 * @param seed: for the places of the mines.
 */
void mines_init(struct mines *game, const uint8_t level, const uint32_t seed);

/**
 * Open a cell, and those around while there is no mine near. The first one
 * is never a mine, nor next to one.
 *
 * @param game: the game.
 * @param column: column of the cell.
 * @param row: its row.
 */
void mines_open(struct mines *game, const uint8_t column, const uint8_t row);

/**
 * Set or take away the flag of a closed cell.
 *
 * @param game: the game.
 * @param column: column of the cell.
 * @param row: its row.
 */
void mines_flag(struct mines *game, const uint8_t column, const uint8_t row);

#ifdef __cplusplus
}
#endif

#endif // GAME_MINES_H
