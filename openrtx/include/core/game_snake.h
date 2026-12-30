/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_SNAKE_H
#define GAME_SNAKE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Snake: it eats, grows, and must not hit the wall or itself. A step is
 * 25 ms.
 */

#define SNAKE_COLUMNS 20
#define SNAKE_ROWS 14
#define SNAKE_CELLS (SNAKE_COLUMNS * SNAKE_ROWS)

/**
 * State of a game. A cell is row * SNAKE_COLUMNS + column.
 */
struct snake {
    uint32_t random;
    uint16_t body[SNAKE_CELLS]; ///< Cells, a ring from the tail to the head.
    uint16_t tail;              ///< Index of the tail in body.
    uint16_t length;
    uint16_t food;
    uint16_t score;
    int8_t dx;     ///< Direction it goes.
    int8_t dy;
    int8_t nextDx; ///< ... from the next cell on.
    int8_t nextDy;
    uint8_t wait;  ///< Steps until the next cell.
    uint8_t level;
    bool over;
};

/**
 * Start a game.
 *
 * @param game: its state.
 * @param level: 0 to 2, the speed.
 * @param seed: for the food.
 */
void snake_init(struct snake *game, const uint8_t level, const uint32_t seed);

/**
 * Turn the snake. Straight back is no turn.
 *
 * @param game: the game.
 * @param dx: -1 left, 1 right, else 0.
 * @param dy: -1 up, 1 down, else 0.
 */
void snake_turn(struct snake *game, const int8_t dx, const int8_t dy);

/**
 * @param game: the game.
 * @param index: 0 the tail, length - 1 the head.
 * @return a cell of the snake.
 */
uint16_t snake_cell(const struct snake *game, const uint16_t index);

/**
 * Whether the snake is on a cell.
 *
 * @param game: the game.
 * @param cell: the cell.
 * @param skip: cells of the tail that do not count.
 * @return true if it is.
 */
bool snake_covers(const struct snake *game, const uint16_t cell,
                  const uint16_t skip);

/**
 * Move the head to a cell, without any check.
 *
 * @param game: the game.
 * @param cell: the cell.
 * @param grows: whether the tail stays.
 */
void snake_advance(struct snake *game, const uint16_t cell, const bool grows);

/**
 * One step.
 *
 * @param game: the game.
 */
void snake_step(struct snake *game);

#ifdef __cplusplus
}
#endif

#endif // GAME_SNAKE_H
