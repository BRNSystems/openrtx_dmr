/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_breakout.h"
#include "core/game_random.h"
#include <string.h>

#define PADDLE_STEP 4 ///< Pixels in a step.
#define LIVES 3
#define SPEED_MIN 24  ///< Units in a step at level 0.
#define SPEED_LEVEL 10
#define SPEED_WALL 4  ///< Faster with each wall.
#define SPEED_MAX 72  ///< Less than a brick in a step.
#define ZONES 7       ///< Parts of the paddle, each its direction.
#define RADIUS (BREAKOUT_BALL * BREAKOUT_ONE)
#define ROW_FULL ((1U << BREAKOUT_COLUMNS) - 1U)

static void newWall(struct breakout *game)
{
    for (uint8_t row = 0; row < BREAKOUT_ROWS; row++)
        game->bricks[row] = ROW_FULL;
}

static bool wallGone(const struct breakout *game)
{
    for (uint8_t row = 0; row < BREAKOUT_ROWS; row++) {
        if (game->bricks[row] != 0)
            return false;
    }

    return true;
}

/*
 * The ball on the middle of the paddle.
 */
static void holdBall(struct breakout *game)
{
    game->served = false;
    game->x = (game->paddle + (BREAKOUT_PADDLE_WIDTH / 2)) * BREAKOUT_ONE;
    game->y = (BREAKOUT_PADDLE_Y * BREAKOUT_ONE) - RADIUS;
}

void breakout_init(struct breakout *game, const uint8_t level,
                   const uint32_t seed)
{
    memset(game, 0, sizeof(*game));
    game->random = seed;
    game->paddle = (BREAKOUT_WIDTH - BREAKOUT_PADDLE_WIDTH) / 2;
    game->speed = SPEED_MIN + (level * SPEED_LEVEL);
    game->lives = LIVES;
    newWall(game);
    holdBall(game);
}

void breakout_serve(struct breakout *game)
{
    if (game->served || game->over)
        return;

    game->served = true;
    game->vy = -game->speed;
    game->vx = (int16_t)game_random(&game->random, game->speed + 1U)
             - (game->speed / 2);
}

/*
 * Take the brick at a point, if there is one.
 */
static bool hitBrick(struct breakout *game, const int16_t x, const int16_t y)
{
    const int16_t top = (y / BREAKOUT_ONE) - BREAKOUT_BRICKS_TOP;
    const int16_t row = top / BREAKOUT_BRICK_HEIGHT;
    const int16_t column = x / (BREAKOUT_BRICK_WIDTH * BREAKOUT_ONE);

    if ((top < 0) || (row >= BREAKOUT_ROWS) || (x < 0)
        || (column >= BREAKOUT_COLUMNS))
        return false;

    const uint16_t brick = 1U << column;
    if ((game->bricks[row] & brick) == 0)
        return false;

    game->bricks[row] &= ~brick;
    game->score += BREAKOUT_ROWS - row;
    return true;
}

static void moveAcross(struct breakout *game)
{
    const int16_t right = (BREAKOUT_WIDTH * BREAKOUT_ONE) - RADIUS;
    const int16_t ahead = (game->vx < 0) ? -RADIUS : RADIUS;

    game->x += game->vx;
    if (game->x < RADIUS) {
        game->x = RADIUS;
        game->vx = -game->vx;
    } else if (game->x > right) {
        game->x = right;
        game->vx = -game->vx;
    } else if (hitBrick(game, game->x + ahead, game->y)) {
        game->x -= game->vx;
        game->vx = -game->vx;
    }
}

/*
 * Off the paddle: the further from its middle, the flatter.
 */
static void hitPaddle(struct breakout *game)
{
    const int16_t left = (game->paddle * BREAKOUT_ONE) - RADIUS;
    const int16_t width = (BREAKOUT_PADDLE_WIDTH * BREAKOUT_ONE) + (2 * RADIUS);
    const int16_t at = game->x - left;

    if ((at < 0) || (at >= width))
        return;

    const int16_t zone = ((at * ZONES) / width) - (ZONES / 2);
    game->y = (BREAKOUT_PADDLE_Y * BREAKOUT_ONE) - RADIUS;
    game->vy = -game->speed;
    // Straight up it could stay in one column for ever
    game->vx = (zone == 0) ? (game->vx / 2) + 2 :
                             (zone * game->speed) / (ZONES / 2);
}

static void moveUpDown(struct breakout *game)
{
    const int16_t paddle = (BREAKOUT_PADDLE_Y * BREAKOUT_ONE) - RADIUS;
    const int16_t ahead = (game->vy < 0) ? -RADIUS : RADIUS;
    const bool above = game->y <= paddle;

    game->y += game->vy;
    if (game->y < RADIUS) {
        game->y = RADIUS;
        game->vy = -game->vy;
    } else if (hitBrick(game, game->x, game->y + ahead)) {
        game->y -= game->vy;
        game->vy = -game->vy;
    } else if (above && (game->y > paddle)) {
        hitPaddle(game);
    }
}

void breakout_step(struct breakout *game, const int8_t direction)
{
    if (game->over)
        return;

    const int16_t right = BREAKOUT_WIDTH - BREAKOUT_PADDLE_WIDTH;
    game->paddle += direction * PADDLE_STEP;
    if (game->paddle < 0)
        game->paddle = 0;
    if (game->paddle > right)
        game->paddle = right;

    if (game->served == false) {
        holdBall(game);
        return;
    }

    moveAcross(game);
    moveUpDown(game);

    if (game->y > ((BREAKOUT_HEIGHT * BREAKOUT_ONE) + RADIUS)) {
        game->lives--;
        game->over = (game->lives == 0);
        holdBall(game);
    } else if (wallGone(game)) {
        if (game->speed < SPEED_MAX)
            game->speed += SPEED_WALL;
        newWall(game);
        holdBall(game);
    }
}
