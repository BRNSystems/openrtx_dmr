/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_DUEL_H
#define GAME_DUEL_H

#include "core/game_snake.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Two snakes on one field, each steered on its own radio, after the same
 * food. The link takes a second or more, so the game goes in rounds: each
 * player steers the next cells of the own snake, the radios exchange them,
 * then both snakes run at the same time. Both radios work out the same.
 * A step is 25 ms.
 */

#define DUEL_ROUND 8   ///< Cells in a round.
#define DUEL_MESSAGE 3 ///< Bytes of a message.
#define DUEL_NOWHERE UINT16_MAX
#define DUEL_DRAW 2    ///< As winner: nobody.

/**
 * What goes on in a round.
 */
enum duelPhase {
    DUEL_STEERING = 0, ///< The own snake is steered, both stand.
    DUEL_WAITING,      ///< For the way of the other.
    DUEL_RUNNING,      ///< Both snakes run.
};

/**
 * State of a duel, except for the own side the same on both radios while
 * nobody runs.
 */
struct duel {
    struct snake snakes[2];
    uint32_t random;
    uint16_t food;
    uint16_t trail[DUEL_ROUND];    ///< Own cells steered, or DUEL_NOWHERE.
    uint8_t path[2][DUEL_ROUND];   ///< Directions in this round, or the last.
    uint8_t message[DUEL_MESSAGE]; ///< To the other, when send is set.
    uint8_t own;                   ///< Index of the own snake.
    uint8_t phase;                 ///< enum duelPhase.
    uint8_t round;
    uint8_t cell;                  ///< Cells steered, or run.
    uint8_t wait;                  ///< Steps until the next.
    uint8_t next;                  ///< Direction steered to.
    uint8_t winner;                ///< At the end: a snake, or DUEL_DRAW.
    bool haveTheirs;
    bool sent;
    bool send; ///< The caller sends message, clears this.
    bool over;
};

/**
 * Start a duel.
 *
 * @param game: its state.
 * @param own: snake of this radio, 0 or 1.
 * @param seed: for the food, the same on both radios.
 */
void duel_init(struct duel *game, const uint8_t own, const uint32_t seed);

/**
 * Steer the own snake. Straight back is no turn.
 *
 * @param game: the game.
 * @param dx: -1 left, 1 right, else 0.
 * @param dy: -1 up, 1 down, else 0.
 */
void duel_turn(struct duel *game, const int8_t dx, const int8_t dy);

/**
 * @param game: the game.
 * @return true if a message can be taken now. The other radio is a round
 * ahead when the game is paused here while the snakes run: its message has
 * to wait for the end of that.
 */
bool duel_ready(const struct duel *game);

/**
 * A message of the other radio, when duel_ready().
 *
 * @param game: the game.
 * @param data: the message.
 * @param len: its length.
 * @return false if it does not fit the game.
 */
bool duel_receive(struct duel *game, const uint8_t *data, const size_t len);

/**
 * One step.
 *
 * @param game: the game.
 */
void duel_step(struct duel *game);

#ifdef __cplusplus
}
#endif

#endif // GAME_DUEL_H
