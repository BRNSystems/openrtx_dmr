/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_PLAYER_H
#define GAME_PLAYER_H

#include <stdbool.h>
#include <stdint.h>
#include "core/chess.h"
#include "core/game_four.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The computer's moves in the board games: thought out on a thread of its
 * own, of low priority, so that the radio goes on. The thread and its
 * memory exist while it thinks, one at a time.
 */

/**
 * What the computer thinks about.
 */
enum gamePlayerState {
    GAME_PLAYER_IDLE = 0,
    GAME_PLAYER_THINKING,
    GAME_PLAYER_DONE,   ///< The move waits.
    GAME_PLAYER_FAILED, ///< No memory.
};

/**
 * Think about a move in chess.
 *
 * @param position: the position.
 * @param level: 0 to 2.
 * @param seed: chooses among moves that are as good.
 * @return 0, -EBUSY while it thinks, or -ENOMEM.
 */
int gamePlayer_chess(const struct chessPosition *position, const uint8_t level,
                     const uint32_t seed);

/**
 * Think about a move in four in a row. As gamePlayer_chess().
 */
int gamePlayer_four(const struct four *game, const uint8_t level,
                    const uint32_t seed);

/**
 * @return enum gamePlayerState.
 */
uint8_t gamePlayer_state(void);

/**
 * Take the move of chess that waits; the state goes back to idle.
 */
struct chessMove gamePlayer_takeChess(void);

/**
 * Take the column of four in a row that waits; the state goes back to idle.
 */
uint8_t gamePlayer_takeFour(void);

/**
 * Stop thinking, and forget the move. The thread ends within some ms.
 */
void gamePlayer_stop(void);

#ifdef __cplusplus
}
#endif

#endif // GAME_PLAYER_H
