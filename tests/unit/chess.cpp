/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <cerrno>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "core/chess.h"

/**
 * Read a position in the Forsyth-Edwards notation.
 */
static struct chessPosition fromFen(const std::string &fen)
{
    static const std::string KINDS = " pnbrqk";
    std::istringstream in(fen);
    std::string board, side, castling, passant;
    in >> board >> side >> castling >> passant;

    struct chessPosition p = {};
    int file = 0, rank = 7;
    for (char c : board) {
        if (c == '/') {
            file = 0;
            rank--;
        } else if (std::isdigit(c)) {
            file += c - '0';
        } else {
            const int kind = KINDS.find(std::tolower(c));
            const uint8_t square = CHESS_SQUARE(file++, rank);
            p.board[square] = std::islower(c) ? -kind : kind;
            if (kind == CHESS_KING)
                p.king[std::islower(c) ? 1 : 0] = square;
        }
    }
    p.black = side == "b";
    for (char c : castling)
        p.castling |= (c == 'K') ? CHESS_WHITE_SHORT :
                      (c == 'Q') ? CHESS_WHITE_LONG :
                      (c == 'k') ? CHESS_BLACK_SHORT :
                      (c == 'q') ? CHESS_BLACK_LONG :
                                   0;
    p.passant = (passant == "-") ?
                    CHESS_OFF_BOARD :
                    CHESS_SQUARE(passant[0] - 'a', passant[1] - '1');
    return p;
}

static struct chessMove move(const char *text, uint8_t promotion = CHESS_NONE)
{
    return { (uint8_t)CHESS_SQUARE(text[0] - 'a', text[1] - '1'),
             (uint8_t)CHESS_SQUARE(text[2] - 'a', text[3] - '1'), promotion };
}

/**
 * Count the positions some moves ahead, through chess_play().
 */
static unsigned long count(const struct chessGame &game, int depth)
{
    std::vector<struct chessMove> moves(CHESS_MOVES_MAX);
    struct chessGame here = game;
    const size_t n = chess_moves(&here.position, moves.data());
    REQUIRE(memcmp(&here.position, &game.position, sizeof(game.position)) == 0);
    if (depth == 1)
        return n;

    unsigned long total = 0;
    for (size_t i = 0; i < n; i++) {
        struct chessGame next = game;
        REQUIRE(chess_play(&next, &moves[i]));
        total += count(next, depth - 1);
    }
    return total;
}

static struct chessGame gameOf(const std::string &fen)
{
    struct chessGame game;
    chess_init(&game);
    game.position = fromFen(fen);
    game.historyLength = 0;
    return game;
}

TEST_CASE("Chess has the moves of known positions", "[chess]")
{
    // Published counts of the usual positions for testing move generators
    struct chessGame start;
    chess_init(&start);
    REQUIRE(count(start, 1) == 20);
    REQUIRE(count(start, 2) == 400);
    REQUIRE(count(start, 3) == 8902);

    const auto castling = gameOf("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/"
                                 "2N2Q1p/PPPBBPPP/R3K2R w KQkq -");
    REQUIRE(count(castling, 1) == 48);
    REQUIRE(count(castling, 2) == 2039);

    const auto passant = gameOf("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - -");
    REQUIRE(count(passant, 1) == 14);
    REQUIRE(count(passant, 2) == 191);
    REQUIRE(count(passant, 3) == 2812);

    const auto promotion = gameOf("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/"
                                  "RNBQK2R w KQ -");
    REQUIRE(count(promotion, 1) == 44);
    REQUIRE(count(promotion, 2) == 1486);
}

TEST_CASE("Chess knows how a game ends", "[chess]")
{
    struct chessGame game;
    chess_init(&game);
    REQUIRE(chess_status(&game) == CHESS_PLAYING);

    SECTION("mate")
    {
        for (const char *text : { "f2f3", "e7e5", "g2g4", "d8h4" }) {
            const struct chessMove m = move(text);
            REQUIRE(chess_play(&game, &m));
        }
        REQUIRE(chess_status(&game) == CHESS_MATE);
        REQUIRE(game.moves == 4);
    }
    SECTION("a position three times")
    {
        for (int i = 0; i < 2; i++) {
            REQUIRE(chess_status(&game) == CHESS_PLAYING);
            for (const char *text : { "g1f3", "g8f6", "f3g1", "f6g8" }) {
                const struct chessMove m = move(text);
                REQUIRE(chess_play(&game, &m));
            }
        }
        REQUIRE(chess_status(&game) == CHESS_DRAW);
    }
    SECTION("a move that is not allowed")
    {
        const struct chessMove m = move("e2e5");
        const struct chessPosition before = game.position;
        REQUIRE_FALSE(chess_play(&game, &m));
        REQUIRE(memcmp(&before, &game.position, sizeof(before)) == 0);
    }

    game = gameOf("7k/5Q2/6K1/8/8/8/8/8 b - -");
    game.historyLength = 1;
    REQUIRE(chess_status(&game) == CHESS_STALEMATE);
    game = gameOf("7k/8/6K1/8/8/8/8/6N1 b - -");
    game.historyLength = 1;
    REQUIRE(chess_status(&game) == CHESS_DRAW);
    game = gameOf("7k/8/8/8/8/8/8/K6R b - -");
    game.historyLength = 1;
    REQUIRE(chess_status(&game) == CHESS_CHECK);
}

static struct chessMove think(const char *fen, uint8_t depth, uint32_t seed)
{
    const struct chessPosition p = fromFen(fen);
    volatile bool stop = false;
    struct chessMove m = {};
    REQUIRE(chess_think(&p, depth, seed, &stop, &m) == 0);
    return m;
}

TEST_CASE("Chess computer sees what is near", "[chess]")
{
    for (uint32_t seed = 1; seed < 6; seed++) {
        // Mate on the last rank
        struct chessMove m = think("6k1/5ppp/8/8/8/8/8/K3R3 w - -", 2, seed);
        REQUIRE(m.to == move("e1e8").to);
        // A queen for nothing
        m = think("4k3/8/8/3q4/8/2N5/8/4K3 w - -", 1, seed);
        REQUIRE(m.to == move("c3d5").to);
        // Not a guarded pawn with the queen
        m = think("4k3/2p5/3p4/8/8/8/3Q4/4K3 w - -", 2, seed);
        REQUIRE(m.to != move("d2d6").to);
        // A new queen
        m = think("8/P6k/8/8/8/8/8/K7 w - -", 2, seed);
        REQUIRE(m.promotion == CHESS_QUEEN);
    }
}

TEST_CASE("Chess computer plays by the rules to an end", "[chess]")
{
    for (uint32_t seed = 1; seed < 5; seed++) {
        struct chessGame game;
        volatile bool stop = false;
        chess_init(&game);
        while ((chess_status(&game) < CHESS_MATE) && (game.moves < 300)) {
            struct chessMove m;
            REQUIRE(chess_think(&game.position, 1 + (game.moves & 1),
                                seed + game.moves, &stop, &m)
                    == 0);
            REQUIRE(chess_play(&game, &m));
        }
    }

    volatile bool stop = true;
    struct chessGame game;
    struct chessMove m;
    chess_init(&game);
    REQUIRE(chess_think(&game.position, 3, 1, &stop, &m) == -EINTR);

    stop = false;
    const struct chessPosition mated = fromFen("R5k1/5ppp/8/8/8/8/8/K7 b - -");
    REQUIRE(chess_think(&mated, 2, 1, &stop, &m) == -ENOENT);
}
