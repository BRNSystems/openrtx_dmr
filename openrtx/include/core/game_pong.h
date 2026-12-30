/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_PONG_H
#define GAME_PONG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Pong against the computer, or another radio. Positions are in 1/16 pixel; a step is 25 ms.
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

#define PONG_MESSAGE 7   ///< Bytes of a message to the other radio.

/**
 * Sides of the field.
 */
enum pongSide {
    PONG_PLAYER = 0, ///< Left.
    PONG_COMPUTER,   ///< Right.
    PONG_SIDES,
};

/**
 * Pong between two radios: where the ball is.
 */
enum pongRemote {
    PONG_LOCAL = 0, ///< No other radio: the computer plays.
    PONG_COMING,    ///< The ball is this radio's.
    PONG_GOING,     ///< It flies to the other radio, or waits there.
};

/**
 * State of a game.
 */
struct pong {
    uint32_t random;
    int16_t x;                     ///< Middle of the ball.
    int16_t y;
    int16_t vx;                    ///< Its way in a step.
    int16_t vy;
    int16_t paddle[PONG_SIDES];    ///< Upper ends of the paddles.
    uint8_t points[PONG_SIDES];
    uint8_t wait;                  ///< Steps until the ball flies.
    uint8_t level;
    uint8_t remote;                ///< enum pongRemote.
    bool send;                     ///< message is due; to be cleared.
    uint8_t message[PONG_MESSAGE]; ///< For the other radio.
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
 * Start a game with another radio. Each radio shows its own player on the
 * left. The ball is played by the radio it flies to, which says how it sent
 * the ball back, or that it missed it and serves: one message for each time
 * the ball crosses the field, and time for it while the ball flies.
 *
 * @param game: its state.
 * @param serves: this radio serves first.
 * @param seed: for the directions of the ball.
 */
void pong_initRemote(struct pong *game, const bool serves, const uint32_t seed);

/**
 * The other radio played the ball.
 *
 * @param game: the game.
 * @param data: its message.
 * @param len: its length.
 * @return false if it is not valid.
 */
bool pong_receive(struct pong *game, const uint8_t *data, const size_t len);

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
