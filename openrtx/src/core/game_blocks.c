/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_blocks.h"
#include "core/game_random.h"
#include "core/utils.h"
#include <string.h>

#define FALL_STEPS 28 ///< Steps for a row at level 0.
#define FALL_LEVEL 3  ///< Fewer with each level.
#define FALL_START 3  ///< Levels a game starts further at each setting.
#define FALL_MIN 3
#define LEVEL_LINES 10
#define LINE_POINTS 10

/*
 * A piece: its cells, a bit each, rows of four from the highest bit, and the
 * side of the square it turns in.
 */
struct shape {
    uint16_t cells;
    uint8_t side;
};

static const struct shape shapes[BLOCKS_PIECES] = {
    { 0x0F00, 4 }, // Bar
    { 0xCC00, 2 }, // Square
    { 0x4E00, 3 }, // T
    { 0x6C00, 3 }, // S
    { 0xC600, 3 }, // Z
    { 0x8E00, 3 }, // J
    { 0x2E00, 3 }, // L
};

bool blocks_covers(const uint8_t kind, const uint8_t rotation, const uint8_t x,
                   const uint8_t y)
{
    const struct shape *shape = &shapes[kind];
    const uint8_t last = shape->side - 1;
    uint8_t column = x;
    uint8_t row = y;

    if ((x > last) || (y > last))
        return false;

    for (uint8_t i = 0; i < (rotation % 4); i++) {
        const uint8_t before = column;
        column = row;
        row = last - before;
    }

    return ((shape->cells << ((row * BLOCKS_BOX) + column)) & 0x8000) != 0;
}

static bool fits(const struct blocks *game, const struct blocksPiece *piece)
{
    for (uint8_t y = 0; y < BLOCKS_BOX; y++) {
        for (uint8_t x = 0; x < BLOCKS_BOX; x++) {
            if (!blocks_covers(piece->kind, piece->rotation, x, y))
                continue;

            const int8_t column = piece->x + x;
            const int8_t row = piece->y + y;
            if ((column < 0) || (column >= BLOCKS_COLUMNS) || (row < 0)
                || (row >= BLOCKS_ROWS) || (game->cells[row][column] != 0))
                return false;
        }
    }

    return true;
}

static uint8_t fallSteps(const struct blocks *game)
{
    const int16_t steps = FALL_STEPS - (game->level * FALL_LEVEL);
    return (steps < FALL_MIN) ? FALL_MIN : steps;
}

static void newPiece(struct blocks *game)
{
    game->piece.kind = game->next;
    game->piece.rotation = 0;
    game->piece.x = (BLOCKS_COLUMNS - shapes[game->next].side) / 2;
    game->piece.y = 0;
    game->next = game_random(&game->random, BLOCKS_PIECES);
    game->wait = fallSteps(game);
    game->over = !fits(game, &game->piece);
}

void blocks_init(struct blocks *game, const uint8_t level, const uint32_t seed)
{
    memset(game, 0, sizeof(*game));
    game->random = seed;
    game->start = level * FALL_START;
    game->level = game->start;
    game->next = game_random(&game->random, BLOCKS_PIECES);
    newPiece(game);
}

static bool tryPiece(struct blocks *game, const struct blocksPiece *piece)
{
    if (game->over || !fits(game, piece))
        return false;

    game->piece = *piece;
    return true;
}

void blocks_move(struct blocks *game, const int8_t direction)
{
    struct blocksPiece piece = game->piece;
    piece.x += direction;
    tryPiece(game, &piece);
}

void blocks_turn(struct blocks *game)
{
    static const int8_t aside[] = { 0, 1, -1, 2, -2 };

    for (uint8_t i = 0; i < ARRAY_SIZE(aside); i++) {
        struct blocksPiece piece = game->piece;
        piece.rotation = (piece.rotation + 1) % 4;
        piece.x += aside[i];
        if (tryPiece(game, &piece))
            return;
    }
}

static bool rowFull(const struct blocks *game, const uint8_t row)
{
    return memchr(game->cells[row], 0, BLOCKS_COLUMNS) == NULL;
}

void blocks_raise(struct blocks *game, const uint8_t rows, const uint8_t hole)
{
    const uint16_t coming = game->coming + rows;

    game->coming = (coming > BLOCKS_ROWS) ? BLOCKS_ROWS : coming;
    game->hole = hole;
}

/*
 * The rows of the other player push the ground up; true if it has no room.
 */
static bool pushUp(struct blocks *game)
{
    const uint8_t rows = game->coming;
    const uint8_t stay = BLOCKS_ROWS - rows;
    bool lost = false;

    for (uint16_t i = 0; i < (rows * BLOCKS_COLUMNS); i++)
        lost = lost
            || (game->cells[i / BLOCKS_COLUMNS][i % BLOCKS_COLUMNS] != 0);

    memmove(game->cells[0], game->cells[rows], stay * BLOCKS_COLUMNS);
    for (uint8_t row = stay; row < BLOCKS_ROWS; row++) {
        memset(game->cells[row], BLOCKS_RAISED, BLOCKS_COLUMNS);
        game->cells[row][game->hole] = 0;
    }
    game->coming = 0;
    return lost;
}

/*
 * The piece becomes part of the ground; full rows vanish.
 */
static void land(struct blocks *game)
{
    const struct blocksPiece *piece = &game->piece;
    uint8_t rows = 0;

    for (uint8_t y = 0; y < BLOCKS_BOX; y++) {
        for (uint8_t x = 0; x < BLOCKS_BOX; x++) {
            if (blocks_covers(piece->kind, piece->rotation, x, y))
                game->cells[piece->y + y][piece->x + x] = piece->kind + 1;
        }
    }

    for (uint8_t row = 0; row < BLOCKS_ROWS; row++) {
        if (!rowFull(game, row))
            continue;
        memmove(game->cells[1], game->cells[0], row * BLOCKS_COLUMNS);
        memset(game->cells[0], 0, BLOCKS_COLUMNS);
        rows++;
    }

    game->lines += rows;
    game->cleared += rows;
    game->score += 1 + (LINE_POINTS * rows * rows);
    game->level = game->start + (game->lines / LEVEL_LINES);

    const bool lost = (game->coming > 0) && pushUp(game);
    newPiece(game);
    game->over = game->over || lost;
}

static void fall(struct blocks *game)
{
    struct blocksPiece piece = game->piece;
    piece.y++;

    if (tryPiece(game, &piece))
        game->wait = fallSteps(game);
    else
        land(game);
}

void blocks_drop(struct blocks *game)
{
    struct blocksPiece piece = game->piece;

    if (game->over)
        return;

    do {
        piece.y++;
    } while (tryPiece(game, &piece));
    land(game);
}

void blocks_step(struct blocks *game, const bool fast)
{
    if (game->over)
        return;

    if (fast && (game->wait > FALL_MIN))
        game->wait = FALL_MIN;
    if (game->wait > 0)
        game->wait--;
    if (game->wait == 0)
        fall(game);
}
