/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_BLOCKS_H
#define GAME_BLOCKS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Falling blocks: pieces of four cells fall, full rows vanish. A step is
 * 25 ms.
 */

#define BLOCKS_COLUMNS 10
#define BLOCKS_ROWS 18
#define BLOCKS_PIECES 7
#define BLOCKS_BOX 4 ///< A piece lies in a square of this many cells.

/**
 * A piece and where it is.
 */
struct blocksPiece {
    int8_t x;         ///< Column of its box, may be outside.
    int8_t y;
    uint8_t kind;     ///< 0 to BLOCKS_PIECES - 1.
    uint8_t rotation; ///< Quarter turns to the right.
};

/**
 * State of a game.
 */
struct blocks {
    uint32_t random;
    uint8_t cells[BLOCKS_ROWS][BLOCKS_COLUMNS]; ///< 0, or kind + 1.
    struct blocksPiece piece;
    uint16_t score;
    uint16_t lines;
    uint8_t next;  ///< Kind of the piece after this one.
    uint8_t level; ///< Rises every ten lines.
    uint8_t start; ///< Level at the start.
    uint8_t wait;  ///< Steps until the piece falls a row.
    bool over;
};

/**
 * Start a game.
 *
 * @param game: its state.
 * @param level: 0 to 2, how fast it starts.
 * @param seed: for the pieces.
 */
void blocks_init(struct blocks *game, const uint8_t level, const uint32_t seed);

/**
 * Check a cell of a piece's box.
 *
 * @param kind: the piece.
 * @param rotation: quarter turns.
 * @param x: column in the box.
 * @param y: row in the box.
 * @return true if the piece covers it.
 */
bool blocks_covers(const uint8_t kind, const uint8_t rotation, const uint8_t x,
                   const uint8_t y);

/**
 * Move the piece aside, if there is room.
 *
 * @param game: the game.
 * @param direction: -1 left, 1 right.
 */
void blocks_move(struct blocks *game, const int8_t direction);

/**
 * Turn the piece to the right, a cell or two aside if it needs that.
 *
 * @param game: the game.
 */
void blocks_turn(struct blocks *game);

/**
 * Let the piece fall to the ground.
 *
 * @param game: the game.
 */
void blocks_drop(struct blocks *game);

/**
 * One step.
 *
 * @param game: the game.
 * @param fast: let the piece fall fast.
 */
void blocks_step(struct blocks *game, const bool fast);

#ifdef __cplusplus
}
#endif

#endif // GAME_BLOCKS_H
