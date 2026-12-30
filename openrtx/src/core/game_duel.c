/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_duel.h"
#include "core/game_random.h"
#include "core/utils.h"
#include <string.h>

#define START_LENGTH 4
#define START_EDGE 2 ///< Cells between the tail and the edge.
#define STEER_STEPS 9
#define RUN_STEPS 4

/**
 * Directions; the opposite differs in bit 1, the axis is bit 0.
 */
enum direction { RIGHT = 0, DOWN, LEFT, UP };

/*
 * The cell beside another, DUEL_NOWHERE outside the field.
 */
static uint16_t beside(const uint16_t cell, const uint8_t direction)
{
    static const int8_t dx[] = { 1, 0, -1, 0 };
    static const int8_t dy[] = { 0, 1, 0, -1 };

    if (cell == DUEL_NOWHERE)
        return DUEL_NOWHERE;

    const int8_t column = (cell % SNAKE_COLUMNS) + dx[direction];
    const int8_t row = (cell / SNAKE_COLUMNS) + dy[direction];
    if ((column < 0) || (column >= SNAKE_COLUMNS) || (row < 0)
        || (row >= SNAKE_ROWS))
        return DUEL_NOWHERE;

    return (row * SNAKE_COLUMNS) + column;
}

static uint16_t head(const struct duel *game, const uint8_t side)
{
    const struct snake *snake = &game->snakes[side];
    return snake_cell(snake, snake->length - 1);
}

/*
 * Food on any cell free of both snakes.
 */
static void newFood(struct duel *game)
{
    const uint16_t taken = game->snakes[0].length + game->snakes[1].length;

    if (taken >= SNAKE_CELLS) {
        game->food = DUEL_NOWHERE;
        return;
    }

    uint16_t left = game_random(&game->random, SNAKE_CELLS - taken);
    for (uint16_t cell = 0; cell < SNAKE_CELLS; cell++) {
        if (snake_covers(&game->snakes[0], cell, 0)
            || snake_covers(&game->snakes[1], cell, 0))
            continue;
        if (left == 0) {
            game->food = cell;
            return;
        }
        left--;
    }
}

void duel_init(struct duel *game, const uint8_t own, const uint32_t seed)
{
    memset(game, 0, sizeof(*game));
    game->random = seed;
    game->own = own;
    game->wait = STEER_STEPS;

    // Towards each other, in rows of their own
    const uint16_t first = (4 * SNAKE_COLUMNS) + START_EDGE;
    const uint16_t second = SNAKE_CELLS - 1 - first;
    for (uint16_t i = 0; i < START_LENGTH; i++) {
        game->snakes[0].body[i] = first + i;
        game->snakes[1].body[i] = second - i;
    }
    game->snakes[0].length = START_LENGTH;
    game->snakes[1].length = START_LENGTH;
    memset(game->path[0], RIGHT, DUEL_ROUND);
    memset(game->path[1], LEFT, DUEL_ROUND);
    game->next = game->path[own][0];
    newFood(game);
}

void duel_turn(struct duel *game, const int8_t dx, const int8_t dy)
{
    const bool begun = (game->phase == DUEL_STEERING) && (game->cell > 0);
    const uint8_t last =
        game->path[game->own][begun ? (game->cell - 1) : (DUEL_ROUND - 1)];
    const uint8_t direction = (dx > 0) ? RIGHT :
                              (dx < 0) ? LEFT :
                              (dy > 0) ? DOWN :
                                         UP;

    // Along the way it goes, either way, changes nothing
    if (((direction ^ last) & 1) != 0)
        game->next = direction;
}

/*
 * One more cell of the own way.
 */
static void steer(struct duel *game)
{
    const uint16_t from = (game->cell == 0) ? head(game, game->own) :
                                              game->trail[game->cell - 1];

    game->path[game->own][game->cell] = game->next;
    game->trail[game->cell] = beside(from, game->next);
    game->cell++;
    if (game->cell == DUEL_ROUND)
        game->phase = DUEL_WAITING;
}

/*
 * Message: the round, then two bits for each direction, the first lowest.
 */
static void makeMessage(struct duel *game)
{
    uint16_t bits = 0;

    for (uint8_t i = 0; i < DUEL_ROUND; i++)
        bits |= game->path[game->own][i] << (2 * i);

    game->message[0] = game->round;
    putLe16(game->message + 1, bits);
    game->send = true;
    game->sent = true;
}

bool duel_ready(const struct duel *game)
{
    return game->over || (game->phase != DUEL_RUNNING);
}

bool duel_receive(struct duel *game, const uint8_t *data, const size_t len)
{
    uint8_t *path = game->path[1 - game->own];
    uint8_t last = path[DUEL_ROUND - 1];
    uint8_t theirs[DUEL_ROUND];

    // While both run, the way of the last round is still needed
    if ((len < DUEL_MESSAGE) || game->over || game->haveTheirs
        || !duel_ready(game) || (data[0] != game->round))
        return false;

    const uint16_t bits = getLe16(data + 1);
    for (uint8_t i = 0; i < DUEL_ROUND; i++) {
        theirs[i] = (bits >> (2 * i)) & 3;
        if ((theirs[i] ^ last) == 2)
            return false; // Straight back
        last = theirs[i];
    }

    memcpy(path, theirs, DUEL_ROUND);
    game->haveTheirs = true;
    return true;
}

/*
 * The end: who still lives, else who ate more.
 */
static void finish(struct duel *game, const bool dead[2])
{
    const uint16_t first = game->snakes[0].score;
    const uint16_t second = game->snakes[1].score;

    game->over = true;
    if (dead[0] != dead[1])
        game->winner = dead[0] ? 1 : 0;
    else if (first == second)
        game->winner = DUEL_DRAW;
    else
        game->winner = (first > second) ? 0 : 1;
}

/*
 * Both snakes go on by a cell at the same time.
 */
static void run(struct duel *game)
{
    uint16_t cells[2];
    bool eats[2];
    bool dead[2];

    for (uint8_t i = 0; i < 2; i++) {
        cells[i] = beside(head(game, i), game->path[i][game->cell]);
        eats[i] = (cells[i] != DUEL_NOWHERE) && (cells[i] == game->food);
    }

    // The last cell of a tail moves away, unless that snake grows
    for (uint8_t i = 0; i < 2; i++)
        dead[i] = (cells[i] == DUEL_NOWHERE) || (cells[0] == cells[1])
               || snake_covers(&game->snakes[0], cells[i], eats[0] ? 0 : 1)
               || snake_covers(&game->snakes[1], cells[i], eats[1] ? 0 : 1);

    for (uint8_t i = 0; i < 2; i++) {
        if (dead[i])
            continue;
        snake_advance(&game->snakes[i], cells[i], eats[i]);
        if (eats[i])
            game->snakes[i].score++;
    }

    if (dead[0] || dead[1]) {
        finish(game, dead);
        return;
    }
    if (eats[0] || eats[1])
        newFood(game);
}

void duel_step(struct duel *game)
{
    if (game->over)
        return;

    if (game->phase == DUEL_WAITING) {
        // One after the other: both at once would not be heard
        if (!game->sent && ((game->own == 0) || game->haveTheirs))
            makeMessage(game);
        if (!game->sent || !game->haveTheirs)
            return;
        game->phase = DUEL_RUNNING;
        game->cell = 0;
        game->wait = RUN_STEPS;
        return;
    }

    game->wait--;
    if (game->wait > 0)
        return;

    if (game->phase == DUEL_STEERING) {
        steer(game);
        game->wait = STEER_STEPS;
        return;
    }

    run(game);
    game->wait = RUN_STEPS;
    game->cell++;
    if ((game->cell < DUEL_ROUND) || game->over)
        return;

    game->phase = DUEL_STEERING;
    game->cell = 0;
    game->wait = STEER_STEPS;
    game->round++;
    game->haveTheirs = false;
    game->sent = false;
}
