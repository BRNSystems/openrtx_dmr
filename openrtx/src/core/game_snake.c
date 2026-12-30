/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_snake.h"
#include "core/game_random.h"
#include <string.h>

#define START_LENGTH 4
#define STEPS_LEVEL_0 9 ///< Steps for a cell.
#define STEPS_LEVEL 2   ///< Fewer with each level.
#define STEPS_MIN 3
#define FASTER_EVERY 10 ///< Meals that take a step off.

uint16_t snake_cell(const struct snake *game, const uint16_t index)
{
    return game->body[(game->tail + index) % SNAKE_CELLS];
}

bool snake_covers(const struct snake *game, const uint16_t cell,
                  const uint16_t skip)
{
    for (uint16_t i = skip; i < game->length; i++) {
        if (snake_cell(game, i) == cell)
            return true;
    }

    return false;
}

/*
 * Food on any free cell.
 */
static void newFood(struct snake *game)
{
    uint16_t left = game_random(&game->random, SNAKE_CELLS - game->length);

    for (uint16_t cell = 0; cell < SNAKE_CELLS; cell++) {
        if (snake_covers(game, cell, 0))
            continue;
        if (left == 0) {
            game->food = cell;
            return;
        }
        left--;
    }
}

static uint8_t cellSteps(const struct snake *game)
{
    const int16_t steps = STEPS_LEVEL_0 - (game->level * STEPS_LEVEL)
                        - (game->score / FASTER_EVERY);
    return (steps < STEPS_MIN) ? STEPS_MIN : steps;
}

void snake_init(struct snake *game, const uint8_t level, const uint32_t seed)
{
    memset(game, 0, sizeof(*game));
    game->random = seed;
    game->level = level;
    game->length = START_LENGTH;
    game->dx = 1;
    game->nextDx = 1;
    for (uint16_t i = 0; i < START_LENGTH; i++)
        game->body[i] = ((SNAKE_ROWS / 2) * SNAKE_COLUMNS) + 2 + i;
    game->wait = cellSteps(game);
    newFood(game);
}

void snake_turn(struct snake *game, const int8_t dx, const int8_t dy)
{
    // Along the way it goes, either way, changes nothing
    if (((dx != 0) && (game->dx != 0)) || ((dy != 0) && (game->dy != 0)))
        return;

    game->nextDx = dx;
    game->nextDy = dy;
}

void snake_advance(struct snake *game, const uint16_t cell, const bool grows)
{
    game->body[(game->tail + game->length) % SNAKE_CELLS] = cell;
    if (grows)
        game->length++;
    else
        game->tail = (game->tail + 1) % SNAKE_CELLS;
}

static void moveOn(struct snake *game)
{
    const uint16_t head = snake_cell(game, game->length - 1);
    const int8_t column = (head % SNAKE_COLUMNS) + game->dx;
    const int8_t row = (head / SNAKE_COLUMNS) + game->dy;
    const uint16_t cell = (row * SNAKE_COLUMNS) + column;

    if ((column < 0) || (column >= SNAKE_COLUMNS) || (row < 0)
        || (row >= SNAKE_ROWS)) {
        game->over = true;
        return;
    }

    // The last cell of the tail moves away, unless the snake grows
    const bool eats = (cell == game->food);
    if (snake_covers(game, cell, eats ? 0 : 1)) {
        game->over = true;
        return;
    }

    snake_advance(game, cell, eats);
    if (eats == false)
        return;

    game->score++;
    if (game->length == SNAKE_CELLS)
        game->over = true;
    else
        newFood(game);
}

void snake_step(struct snake *game)
{
    if (game->over)
        return;

    game->wait--;
    if (game->wait > 0)
        return;

    game->dx = game->nextDx;
    game->dy = game->nextDy;
    moveOn(game);
    game->wait = cellSteps(game);
}
