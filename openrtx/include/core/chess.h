/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CHESS_H
#define CHESS_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Chess: the rules, and a small computer player.
 *
 * A square is rank * 16 + file, 0 for a1, 0x77 for h8: a number with a bit of
 * CHESS_OFF_BOARD is no square.
 */

#define CHESS_OFF_BOARD 0x88
#define CHESS_SQUARE(file, rank) (((rank) * 16) + (file))
#define CHESS_MOVES_MAX 218 ///< No position has more moves.
#define CHESS_HISTORY 101   ///< Positions kept to see one come back.

/**
 * Pieces: white ones as they are, black ones negative, 0 an empty square.
 */
enum chessPiece {
    CHESS_NONE = 0,
    CHESS_PAWN,
    CHESS_KNIGHT,
    CHESS_BISHOP,
    CHESS_ROOK,
    CHESS_QUEEN,
    CHESS_KING,
};

/**
 * Castling still possible.
 */
enum chessCastling {
    CHESS_WHITE_SHORT = 0x01,
    CHESS_WHITE_LONG = 0x02,
    CHESS_BLACK_SHORT = 0x04,
    CHESS_BLACK_LONG = 0x08,
};

/**
 * How a game stands.
 */
enum chessStatus {
    CHESS_PLAYING = 0,
    CHESS_CHECK,     ///< The side to move is in check.
    CHESS_MATE,      ///< ... and has no move: it lost.
    CHESS_STALEMATE, ///< No move, no check: a draw.
    CHESS_DRAW,      ///< 50 moves, a position three times, too few pieces.
};

/**
 * A position.
 */
struct chessPosition {
    int8_t board[128];
    uint8_t king[2];   ///< Squares of the white and the black king.
    uint8_t castling;  ///< enum chessCastling.
    uint8_t passant;   ///< Square a pawn just jumped, or CHESS_OFF_BOARD.
    uint8_t halfmoves; ///< Since a pawn moved or a piece was taken.
    bool black;        ///< Black is to move.
};

/**
 * A move.
 */
struct chessMove {
    uint8_t from;
    uint8_t to;
    uint8_t promotion; ///< enum chessPiece a pawn becomes, or CHESS_NONE.
};

/**
 * A game: the position and those before it that may come back.
 */
struct chessGame {
    struct chessPosition position;
    uint32_t history[CHESS_HISTORY]; ///< Hashes, the present one last.
    uint8_t historyLength;
    uint16_t moves;                  ///< Moves made, of both sides.
};

/**
 * Start a game.
 *
 * @param game: its state.
 */
void chess_init(struct chessGame *game);

/**
 * List the moves of the side to move.
 *
 * @param position: the position.
 * @param moves: receives them, room for CHESS_MOVES_MAX.
 * @return their number.
 */
size_t chess_moves(struct chessPosition *position, struct chessMove *moves);

/**
 * Make a move.
 *
 * @param game: the game.
 * @param move: the move.
 * @return false if the rules do not allow it; nothing changed then.
 */
bool chess_play(struct chessGame *game, const struct chessMove *move);

/**
 * @param game: the game.
 * @return enum chessStatus.
 */
uint8_t chess_status(struct chessGame *game);

/**
 * Find a move for the side to move. Takes up to seconds, about 5 KB of heap
 * and 1.5 KB of stack: for a thread of its own.
 *
 * @param position: the position.
 * @param depth: moves of both sides looked ahead, 1 to 4; captures further.
 * @param seed: chooses among moves that are as good.
 * @param stop: set to true from elsewhere to give up.
 * @param move: receives the move.
 * @return 0, -ENOMEM, -ENOENT without a move, -EINTR when stopped.
 */
int chess_think(const struct chessPosition *position, const uint8_t depth,
                const uint32_t seed, const volatile bool *stop,
                struct chessMove *move);

#ifdef __cplusplus
}
#endif

#endif // CHESS_H
