/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_2048.h"
#include "core/game_random.h"
#include <string.h>

#define FOUR_OF 10 ///< One new number in so many is a 4.

static void newNumber(struct game2048 *game)
{
    uint8_t empty = 0;

    for (uint8_t i = 0; i < (G2048_SIDE * G2048_SIDE); i++) {
        if (game->cells[i / G2048_SIDE][i % G2048_SIDE] == 0)
            empty++;
    }
    if (empty == 0)
        return;

    uint8_t left = game_random(&game->random, empty);
    const uint8_t power = (game_random(&game->random, FOUR_OF) == 0) ? 2 : 1;
    for (uint8_t i = 0; i < (G2048_SIDE * G2048_SIDE); i++) {
        uint8_t *cell = &game->cells[i / G2048_SIDE][i % G2048_SIDE];
        if (*cell != 0)
            continue;
        if (left == 0) {
            *cell = power;
            return;
        }
        left--;
    }
}

void game2048_init(struct game2048 *game, const uint32_t seed)
{
    memset(game, 0, sizeof(*game));
    game->random = seed;
    newNumber(game);
    newNumber(game);
}

/*
 * Slide a line to its start; the points it makes, -1 if nothing moved.
 */
static int32_t slideLine(uint8_t line[G2048_SIDE])
{
    uint8_t out[G2048_SIDE] = { 0 };
    uint8_t n = 0;
    bool joined = false; // The last number of out is a sum
    int32_t points = 0;

    for (uint8_t i = 0; i < G2048_SIDE; i++) {
        if (line[i] == 0)
            continue;
        if ((n > 0) && !joined && (out[n - 1] == line[i])) {
            out[n - 1]++;
            points += (int32_t)1 << out[n - 1];
            joined = true;
        } else {
            out[n++] = line[i];
            joined = false;
        }
    }

    if (memcmp(line, out, sizeof(out)) == 0)
        return -1;
    memcpy(line, out, sizeof(out));
    return points;
}

/*
 * A cell of a line, counted from the side the numbers slide to.
 */
static uint8_t *cellOf(struct game2048 *game, const int8_t dx, const int8_t dy,
                       const uint8_t line, const uint8_t i)
{
    const uint8_t at = ((dx + dy) > 0) ? (G2048_SIDE - 1 - i) : i;
    return (dx != 0) ? &game->cells[line][at] : &game->cells[at][line];
}

static bool slideAll(struct game2048 *game, const int8_t dx, const int8_t dy)
{
    bool moved = false;

    for (uint8_t line = 0; line < G2048_SIDE; line++) {
        uint8_t numbers[G2048_SIDE];
        for (uint8_t i = 0; i < G2048_SIDE; i++)
            numbers[i] = *cellOf(game, dx, dy, line, i);

        const int32_t points = slideLine(numbers);
        if (points < 0)
            continue;

        moved = true;
        game->score += points;
        for (uint8_t i = 0; i < G2048_SIDE; i++)
            *cellOf(game, dx, dy, line, i) = numbers[i];
    }

    return moved;
}

bool game2048_slide(struct game2048 *game, const int8_t dx, const int8_t dy)
{
    if (game->over || !slideAll(game, dx, dy))
        return false;

    newNumber(game);

    // Over when no way moves anything
    struct game2048 trial = *game;
    game->over = !slideAll(&trial, 1, 0) && !slideAll(&trial, -1, 0)
              && !slideAll(&trial, 0, 1) && !slideAll(&trial, 0, -1);
    return true;
}
