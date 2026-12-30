/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_PONG_H
#define GAME_PONG_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Pong against the computer. Positions are in 1/16 pixel; a step is 25 ms.
 */

#define PONG_WIDTH 160
#define PONG_HEIGHT 112
#define PONG_ONE 16 ///< Units of a pixel.
#define PONG_PADDLE_HEIGHT 24
#define PONG_PADDLE_WIDTH 4
#define PONG_LEFT_X 4    ///< Left edge of the player's paddle.
#define PONG_RIGHT_X 152 ///< ... and of the computer's.
#define PONG_BALL 2      ///< Half the side of the ball.
#define PONG_POINTS 9    ///< Points that win.

/**
 * Sides of the field.
 */
enum pongSide {
    PONG_PLAYER = 0, ///< Left.
    PONG_COMPUTER,   ///< Right.
    PONG_SIDES,
};

/**
 * State of a game.
 */
struct pong {
    uint32_t random;
    int16_t x;                  ///< Middle of the ball.
    int16_t y;
    int16_t vx;                 ///< Its way in a step.
    int16_t vy;
    int16_t paddle[PONG_SIDES]; ///< Upper ends of the paddles.
    uint8_t points[PONG_SIDES];
    uint8_t wait;               ///< Steps until the ball flies.
    uint8_t level;
    bool over;
};

/**
 * Start a game.
 *
 * @param game: its state.
 * @param level: 0 to 2, how fast the computer is.
 * @param seed: for the directions of the ball.
 */
void pong_init(struct pong *game, const uint8_t level, const uint32_t seed);

/**
 * One step.
 *
 * @param game: the game.
 * @param direction: of the player's paddle: -1 up, 1 down, 0.
 */
void pong_step(struct pong *game, const int8_t direction);

#ifdef __cplusplus
}
#endif

#endif // GAME_PONG_H
