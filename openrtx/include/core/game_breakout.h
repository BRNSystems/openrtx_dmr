/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_BREAKOUT_H
#define GAME_BREAKOUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Breakout: a ball, a paddle and a wall of bricks. Positions are in 1/16
 * pixel; a step is 25 ms.
 */

#define BREAKOUT_WIDTH 160
#define BREAKOUT_HEIGHT 112
#define BREAKOUT_ONE 16 ///< Units of a pixel.
#define BREAKOUT_ROWS 5
#define BREAKOUT_COLUMNS 10
#define BREAKOUT_BRICK_WIDTH 16
#define BREAKOUT_BRICK_HEIGHT 7
#define BREAKOUT_BRICKS_TOP 8
#define BREAKOUT_PADDLE_WIDTH 28
#define BREAKOUT_PADDLE_Y 106 ///< Top of the paddle.
#define BREAKOUT_BALL 2       ///< Half the side of the ball.

/**
 * State of a game.
 */
struct breakout {
    uint32_t random;
    int16_t x;                      ///< Middle of the ball.
    int16_t y;
    int16_t vx;                     ///< Its way in a step.
    int16_t vy;
    int16_t paddle;                 ///< Left end of the paddle, pixels.
    int16_t speed;                  ///< |vy|.
    uint16_t score;
    uint16_t bricks[BREAKOUT_ROWS]; ///< A bit for each brick left.
    uint8_t lives;
    bool served; ///< The ball flies, else it lies on the paddle.
    bool over;
};

/**
 * Start a game.
 *
 * @param game: its state.
 * @param level: 0 to 2, the speed.
 * @param seed: for the direction of the first ball.
 */
void breakout_init(struct breakout *game, const uint8_t level,
                   const uint32_t seed);

/**
 * Let the ball fly.
 *
 * @param game: the game.
 */
void breakout_serve(struct breakout *game);

/**
 * One step.
 *
 * @param game: the game.
 * @param direction: of the paddle: -1 left, 1 right, 0.
 */
void breakout_step(struct breakout *game, const int8_t direction);

#ifdef __cplusplus
}
#endif

#endif // GAME_BREAKOUT_H
