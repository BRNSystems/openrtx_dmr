/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_four.h"
#include "core/game_random.h"
#include <errno.h>
#include <string.h>

#define LINE 4
#define SCORE_WIN 1000
#define SCORE_MAX 30000

void four_init(struct four *game)
{
    memset(game, 0, sizeof(*game));
}

int8_t four_side(const struct four *game)
{
    return ((game->stones & 1) == 0) ? 1 : -1;
}

bool four_over(const struct four *game)
{
    return (game->winner != 0) || (game->stones == (FOUR_COLUMNS * FOUR_ROWS));
}

/*
 * Stones of a side in a row from a cell on, without that cell.
 */
static uint8_t run(const struct four *game, const uint8_t column,
                   const uint8_t row, const int8_t dx, const int8_t dy)
{
    const int8_t side = game->cells[column][row];
    int8_t x = column + dx;
    int8_t y = row + dy;
    uint8_t n = 0;

    while ((x >= 0) && (x < FOUR_COLUMNS) && (y >= 0) && (y < FOUR_ROWS)
           && (game->cells[x][y] == side)) {
        n++;
        x += dx;
        y += dy;
    }

    return n;
}

static bool wins(const struct four *game, const uint8_t column,
                 const uint8_t row)
{
    static const int8_t ways[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 1, -1 } };

    for (uint8_t i = 0; i < 4; i++) {
        const int8_t dx = ways[i][0];
        const int8_t dy = ways[i][1];
        if ((run(game, column, row, dx, dy) + run(game, column, row, -dx, -dy)
             + 1)
            >= LINE)
            return true;
    }

    return false;
}

bool four_play(struct four *game, const uint8_t column)
{
    if (four_over(game) || (column >= FOUR_COLUMNS)
        || (game->height[column] >= FOUR_ROWS))
        return false;

    const int8_t side = four_side(game);
    const uint8_t row = game->height[column]++;
    game->cells[column][row] = side;
    game->stones++;
    if (wins(game, column, row))
        game->winner = side;
    return true;
}

static void takeBack(struct four *game, const uint8_t column)
{
    game->height[column]--;
    game->cells[column][game->height[column]] = 0;
    game->stones--;
    game->winner = 0;
}

/*
 * Stones near the middle take part in more rows.
 */
static int16_t evaluate(const struct four *game)
{
    int16_t score = 0;

    for (uint8_t x = 0; x < FOUR_COLUMNS; x++) {
        const uint8_t worth = (x <= 3) ? x : (6 - x);
        for (uint8_t y = 0; y < game->height[x]; y++)
            score += game->cells[x][y] * worth;
    }

    return score * four_side(game);
}

/*
 * Worth for the side to move, by negamax between alpha and beta.
 */
static int16_t look(struct four *game, const uint8_t depth, int16_t alpha,
                    const int16_t beta, const volatile bool *stop)
{
    if (game->winner != 0)
        return -SCORE_WIN - depth; // The other side won, the sooner the worse
    if (four_over(game))
        return 0;
    if (depth == 0)
        return evaluate(game);

    for (uint8_t i = 0; (i < FOUR_COLUMNS) && (alpha < beta) && !*stop; i++) {
        // From the middle: 3, 2, 4, 1, 5, 0, 6
        const uint8_t away = (i + 1) / 2;
        const uint8_t column = ((i & 1) != 0) ? (3 - away) : (3 + away);
        if (!four_play(game, column))
            continue;
        const int16_t score = -look(game, depth - 1, -beta, -alpha, stop);
        takeBack(game, column);
        if (score > alpha)
            alpha = score;
    }

    return alpha;
}

int four_think(const struct four *game, const uint8_t depth,
               const uint32_t seed, const volatile bool *stop)
{
    struct four trial = *game;
    uint32_t random = seed;
    int16_t best = -SCORE_MAX;
    uint8_t equal = 0;
    int column = -ENOENT;

    for (uint8_t i = 0; (i < FOUR_COLUMNS) && !*stop; i++) {
        if (!four_play(&trial, i))
            continue;
        const int16_t score = -look(&trial, depth - 1, -SCORE_MAX, SCORE_MAX,
                                    stop);
        takeBack(&trial, i);
        if (score > best) {
            best = score;
            equal = 0;
        }
        if (score == best) {
            equal++;
            if (game_random(&random, equal) == 0)
                column = i;
        }
    }

    return *stop ? -EINTR : column;
}
