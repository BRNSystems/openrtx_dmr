/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_GAMES_H
#define UI_GAMES_H

#include "core/chess.h"
#include "core/game_2048.h"
#include "core/game_blocks.h"
#include "core/game_breakout.h"
#include "core/game_duel.h"
#include "core/game_four.h"
#include "core/game_link.h"
#include "core/game_mines.h"
#include "core/game_pong.h"
#include "core/game_snake.h"
#include <stdbool.h>
#include <stdint.h>

/**
 * Between ui_games.c, the menus and the course of a game, and
 * ui_games_draw.c, which draws the fields.
 */

/**
 * The games, in the order of the menu. Radios send these numbers: append
 * only.
 */
enum gameKind {
    GAME_BREAKOUT = 0,
    GAME_PONG,
    GAME_BLOCKS,
    GAME_SNAKE,
    GAME_2048,
    GAME_MINES,
    GAME_CHESS,
    GAME_FOUR,
    GAME_KINDS,
};

/**
 * Who else plays.
 */
enum gameOpponent {
    GAME_ALONE = 0, ///< Nobody, or the computer.
    GAME_TWO_HERE,  ///< Two players at this radio.
    GAME_BY_RADIO,
};

/**
 * The game being played.
 */
struct gamePlay {
    union {
        struct breakout breakout;
        struct pong pong;
        struct blocks blocks;
        struct snake snake;
        struct duel duel; ///< Snake with another radio.
        struct game2048 g2048;
        struct mines mines;
        struct chessGame chess;
        struct four four;
    } u;
    uint32_t steps;        ///< Steps played, 25 ms each.
    uint32_t score;        ///< Own result of a race between radios.
    uint32_t theirs;       ///< Result of the other radio.
    uint8_t kind;          ///< enum gameKind.
    uint8_t level;         ///< 0 to 2.
    uint8_t opponent;      ///< enum gameOpponent.
    uint8_t column;        ///< Cursor.
    uint8_t row;
    uint8_t from;          ///< Chess: square picked, or CHESS_OFF_BOARD.
    uint8_t status;        ///< Chess: enum chessStatus.
    struct chessMove last; ///< Chess: move before.
    bool second;           ///< This radio's player is black, or second.
    bool haveTheirs;
    bool over;
};

/**
 * @return the game that is on or just over, NULL if none.
 */
const struct gamePlay *_ui_gamePlay(void);

/**
 * Whether this radio's player, not the computer or the other radio, is to
 * move in a board game.
 *
 * @param play: the game.
 * @return true if so.
 */
bool _ui_gameOwnTurn(const struct gamePlay *play);

/**
 * Draw the field and the score of a game.
 *
 * @param play: the game.
 */
void _ui_gameDraw(const struct gamePlay *play);

#endif // UI_GAMES_H
