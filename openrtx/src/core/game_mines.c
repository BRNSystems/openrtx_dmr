/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_mines.h"
#include "core/game_random.h"
#include <stdlib.h>
#include <string.h>

#define MINES_LEVEL_0 10
#define MINES_LEVEL 5 ///< More with each level.
#define CELLS (MINES_COLUMNS * MINES_ROWS)

void mines_init(struct mines *game, const uint8_t level, const uint32_t seed)
{
    memset(game, 0, sizeof(*game));
    game->random = seed;
    game->mines = MINES_LEVEL_0 + (level * MINES_LEVEL);
}

/*
 * A mine on a cell: the cells around count it.
 */
static void layMine(struct mines *game, const uint8_t column, const uint8_t row)
{
    game->cells[row][column] |= MINES_MINE;

    for (int8_t y = row - 1; y <= (row + 1); y++) {
        for (int8_t x = column - 1; x <= (column + 1); x++) {
            if ((x >= 0) && (x < MINES_COLUMNS) && (y >= 0) && (y < MINES_ROWS))
                game->cells[y][x]++;
        }
    }
}

static void layMines(struct mines *game, const uint8_t column,
                     const uint8_t row)
{
    uint8_t left = game->mines;

    while (left > 0) {
        const uint8_t at = game_random(&game->random, CELLS);
        const uint8_t x = at % MINES_COLUMNS;
        const uint8_t y = at / MINES_COLUMNS;
        const bool near = (abs(x - column) <= 1) && (abs(y - row) <= 1);

        if (near || ((game->cells[y][x] & MINES_MINE) != 0))
            continue;
        layMine(game, x, y);
        left--;
    }

    game->laid = true;
}

static void openCell(struct mines *game, const uint8_t column,
                     const uint8_t row)
{
    uint8_t *cell = &game->cells[row][column];

    if ((*cell & (MINES_OPEN | MINES_FLAG)) != 0)
        return;

    *cell |= MINES_OPEN;
    game->open++;
}

/*
 * Open the cells around those without a mine near; true if any was.
 */
static bool spread(struct mines *game)
{
    const uint8_t before = game->open;

    for (uint8_t i = 0; i < CELLS; i++) {
        const uint8_t column = i % MINES_COLUMNS;
        const uint8_t row = i / MINES_COLUMNS;
        if ((game->cells[row][column] & (MINES_OPEN | MINES_AROUND))
            != MINES_OPEN)
            continue;

        for (int8_t y = row - 1; y <= (row + 1); y++) {
            for (int8_t x = column - 1; x <= (column + 1); x++) {
                if ((x >= 0) && (x < MINES_COLUMNS) && (y >= 0)
                    && (y < MINES_ROWS))
                    openCell(game, x, y);
            }
        }
    }

    return game->open != before;
}

void mines_open(struct mines *game, const uint8_t column, const uint8_t row)
{
    if (game->over || ((game->cells[row][column] & MINES_FLAG) != 0))
        return;

    if (game->laid == false)
        layMines(game, column, row);

    openCell(game, column, row);
    if ((game->cells[row][column] & MINES_MINE) != 0) {
        game->over = true;
        return;
    }

    while (spread(game))
        ;
    game->won = (game->open == (CELLS - game->mines));
    game->over = game->won;
}

void mines_flag(struct mines *game, const uint8_t column, const uint8_t row)
{
    uint8_t *cell = &game->cells[row][column];

    if (game->over || ((*cell & MINES_OPEN) != 0))
        return;

    *cell ^= MINES_FLAG;
    if ((*cell & MINES_FLAG) != 0)
        game->flags++;
    else
        game->flags--;
}
