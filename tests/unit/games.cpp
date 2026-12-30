/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <set>
#include <unistd.h>

#include "core/game_2048.h"
#include "core/game_blocks.h"
#include "core/game_breakout.h"
#include "core/game_duel.h"
#include "core/game_four.h"
#include "core/game_mines.h"
#include "core/game_player.h"
#include "core/game_pong.h"
#include "core/game_random.h"
#include "core/game_snake.h"

TEST_CASE("Game random numbers stay in range and vary", "[games]")
{
    uint32_t state = 0;
    std::set<uint32_t> seen;
    for (int i = 0; i < 1000; i++) {
        const uint32_t n = game_random(&state, 7);
        REQUIRE(n < 7);
        seen.insert(n);
    }
    REQUIRE(seen.size() == 7);
}

TEST_CASE("Breakout is played by following the ball", "[games]")
{
    for (uint8_t level = 0; level < 3; level++) {
        struct breakout game;
        breakout_init(&game, level, 5 + level);
        const int16_t speed = game.speed;
        uint32_t step = 0;
        for (; (step < 400000) && (game.speed == speed) && !game.over; step++) {
            breakout_serve(&game);
            // Not always with the middle, else the ball comes back the same
            const int16_t aim = game.paddle + 4 + ((step / 500) % 20);
            const int16_t ball = game.x / BREAKOUT_ONE;
            breakout_step(&game, (ball < aim - 2) ? -1 : (ball > aim + 2));
            REQUIRE(game.paddle >= 0);
            REQUIRE(game.paddle <= BREAKOUT_WIDTH - BREAKOUT_PADDLE_WIDTH);
            REQUIRE(game.x >= 0);
            REQUIRE(game.x <= BREAKOUT_WIDTH * BREAKOUT_ONE);
            REQUIRE(game.y >= 0);
        }
        // The wall came down and the next is faster
        REQUIRE(game.speed > speed);
        REQUIRE(game.score == 10 * (1 + 2 + 3 + 4 + 5));
    }
}

TEST_CASE("Breakout ends after three lost balls", "[games]")
{
    struct breakout game;
    breakout_init(&game, 0, 1);
    breakout_step(&game, 1);
    REQUIRE_FALSE(game.served);
    for (int i = 0; (i < 100000) && !game.over; i++) {
        breakout_serve(&game);
        // Away from the ball
        breakout_step(&game, (game.x > 80 * BREAKOUT_ONE) ? -1 : 1);
    }
    REQUIRE(game.over);
    REQUIRE(game.lives == 0);
}

TEST_CASE("Pong goes to nine points", "[games]")
{
    struct pong game;

    // Nobody at the paddle: the computer wins
    pong_init(&game, 0, 3);
    for (int i = 0; (i < 200000) && !game.over; i++)
        pong_step(&game, -1);
    REQUIRE(game.over);
    REQUIRE(game.points[PONG_COMPUTER] == PONG_POINTS);

    // Hits with the end of the paddle beat the slow computer
    pong_init(&game, 0, 3);
    for (int i = 0; (i < 400000) && !game.over; i++) {
        const int16_t aim = game.paddle[PONG_PLAYER] + (4 * PONG_ONE);
        pong_step(&game, (game.y < aim - 40) ? -1 : (game.y > aim + 40));
        REQUIRE(game.paddle[PONG_PLAYER] >= 0);
        REQUIRE(game.paddle[PONG_COMPUTER]
                <= (PONG_HEIGHT - PONG_PADDLE_HEIGHT) * PONG_ONE);
        REQUIRE(game.y >= 0);
        REQUIRE(game.y <= PONG_HEIGHT * PONG_ONE);
    }
    REQUIRE(game.over);
    REQUIRE(game.points[PONG_PLAYER] == PONG_POINTS);
}

TEST_CASE("Blocks pieces have four cells in each rotation", "[games]")
{
    for (uint8_t kind = 0; kind < BLOCKS_PIECES; kind++) {
        for (uint8_t rotation = 0; rotation < 4; rotation++) {
            int cells = 0;
            for (int i = 0; i < 16; i++)
                cells += blocks_covers(kind, rotation, i % 4, i / 4);
            REQUIRE(cells == 4);
        }
    }
}

TEST_CASE("Blocks rows vanish and what is above falls", "[games]")
{
    struct blocks game;
    blocks_init(&game, 0, 1);
    // A bar upright falls into the hole of four rows
    for (int row = BLOCKS_ROWS - 4; row < BLOCKS_ROWS; row++)
        for (int column = 0; column < BLOCKS_COLUMNS - 1; column++)
            game.cells[row][column] = 3;
    game.cells[BLOCKS_ROWS - 5][0] = 5;
    game.piece = { 3, 0, 0, 0 };
    blocks_turn(&game);
    for (int i = 0; i < BLOCKS_COLUMNS; i++)
        blocks_move(&game, 1);
    blocks_drop(&game);
    REQUIRE(game.lines == 4);
    REQUIRE(game.score == 161);
    int left = 0;
    for (auto &row : game.cells)
        for (uint8_t cell : row)
            left += cell != 0;
    REQUIRE(left == 1);
    REQUIRE(game.cells[BLOCKS_ROWS - 1][0] == 5);
}

TEST_CASE("Blocks fall by themselves until the field is full", "[games]")
{
    struct blocks game;
    blocks_init(&game, 2, 9);
    int steps = 0;
    while (!game.over && (steps < 100000)) {
        blocks_step(&game, (steps & 64) != 0);
        steps++;
    }
    REQUIRE(game.over);
    const uint16_t score = game.score;
    blocks_drop(&game);
    blocks_step(&game, true);
    REQUIRE(game.score == score);
}

TEST_CASE("Snake eats, grows and dies", "[games]")
{
    struct snake game;
    snake_init(&game, 0, 4);

    SECTION("at the wall")
    {
        game.food = 0;
        for (int i = 0; (i < 1000) && !game.over; i++)
            snake_step(&game);
        REQUIRE(game.over);
        REQUIRE(snake_cell(&game, game.length - 1) % SNAKE_COLUMNS
                == SNAKE_COLUMNS - 1);
    }
    SECTION("in itself, after meals")
    {
        for (int meal = 0; meal < 3; meal++) {
            game.food = snake_cell(&game, game.length - 1) + 1;
            const uint16_t length = game.length;
            while (game.length == length)
                snake_step(&game);
            REQUIRE(game.score == meal + 1);
        }
        game.food = 0;
        // Straight back is no turn
        snake_turn(&game, -1, 0);
        REQUIRE(game.nextDx == 1);
        const int8_t way[][2] = { { 0, 1 }, { -1, 0 }, { 0, -1 } };
        for (auto &w : way) {
            const uint16_t head = snake_cell(&game, game.length - 1);
            snake_turn(&game, w[0], w[1]);
            while (!game.over && (snake_cell(&game, game.length - 1) == head))
                snake_step(&game);
        }
        REQUIRE(game.over);
    }
    SECTION("food is never on the snake")
    {
        for (uint32_t seed = 1; seed < 300; seed++) {
            snake_init(&game, 0, seed);
            for (int i = 0; i < game.length; i++)
                REQUIRE(snake_cell(&game, i) != game.food);
        }
    }
}

TEST_CASE("2048 slides and joins", "[games]")
{
    struct game2048 game;
    game2048_init(&game, 7);
    int cells = 0;
    for (auto &row : game.cells)
        for (uint8_t cell : row)
            cells += cell != 0;
    REQUIRE(cells == 2);

    const uint8_t field[4][4] = {
        { 1, 1, 1, 1 }, { 2, 0, 2, 3 }, { 0, 0, 0, 5 }, { 1, 2, 3, 4 }
    };
    std::copy(&field[0][0], &field[0][0] + 16, &game.cells[0][0]);
    REQUIRE(game2048_slide(&game, -1, 0));
    REQUIRE(game.cells[0][0] == 2);
    REQUIRE(game.cells[0][1] == 2);
    REQUIRE(game.cells[1][0] == 3);
    REQUIRE(game.cells[1][1] == 3);
    REQUIRE(game.cells[2][0] == 5);
    REQUIRE(game.cells[3][3] == 4);
    REQUIRE(game.score == 4 + 4 + 8);

    // Full, with one pair
    const uint8_t full[4][4] = {
        { 1, 2, 3, 4 }, { 5, 6, 7, 8 }, { 1, 2, 3, 4 }, { 5, 6, 8, 8 }
    };
    std::copy(&full[0][0], &full[0][0] + 16, &game.cells[0][0]);
    REQUIRE_FALSE(game.over);
    REQUIRE(game2048_slide(&game, 1, 0));
    REQUIRE(game.cells[3][3] == 9);

    // Played to the end
    game2048_init(&game, 11);
    for (int i = 0; (i < 100000) && !game.over; i++)
        game2048_slide(&game, (i & 1) ? ((i & 2) ? 1 : -1) : 0,
                       (i & 1) ? 0 : ((i & 2) ? 1 : -1));
    REQUIRE(game.over);
    for (auto &row : game.cells)
        for (uint8_t cell : row)
            REQUIRE(cell != 0);
}

TEST_CASE("Mines open and flag", "[games]")
{
    for (uint32_t seed = 1; seed < 60; seed++) {
        struct mines game;
        const uint8_t level = seed % 3;
        mines_init(&game, level, seed);
        const uint8_t column = seed % MINES_COLUMNS, row = seed % MINES_ROWS;

        // A flag keeps a cell closed
        mines_flag(&game, column, row);
        REQUIRE(game.flags == 1);
        mines_open(&game, column, row);
        REQUIRE_FALSE(game.laid);
        mines_flag(&game, column, row);
        mines_open(&game, column, row);
        REQUIRE_FALSE((game.over && !game.won));
        REQUIRE((game.cells[row][column] & MINES_AROUND) == 0);
        REQUIRE(game.open >= 4);

        int mines = 0;
        for (auto &line : game.cells)
            for (uint8_t cell : line)
                mines += (cell & MINES_MINE) != 0;
        REQUIRE(mines == 10 + (level * 5));

        // All others open: won; a mine: lost
        struct mines lost = game;
        for (int i = 0; i < MINES_COLUMNS * MINES_ROWS; i++) {
            const uint8_t x = i % MINES_COLUMNS, y = i / MINES_COLUMNS;
            if ((game.cells[y][x] & MINES_MINE) == 0) {
                mines_open(&game, x, y);
            } else if (!lost.over) {
                mines_open(&lost, x, y);
            }
        }
        REQUIRE(game.won);
        REQUIRE((lost.over && (lost.won == game.won || !lost.won)));
    }
}

TEST_CASE("Pong between two radios", "[games]")
{
    for (uint32_t seed = 1; seed < 8; seed++) {
        // Messages arrive after a while; the second radio plays badly
        struct pong radio[2];
        uint8_t data[PONG_MESSAGE];
        int due = 0;
        int messages = 0;
        pong_initRemote(&radio[0], true, seed);
        pong_initRemote(&radio[1], false, seed);

        for (int step = 0; step < 200000; step++) {
            for (int i = 0; i < 2; i++) {
                struct pong *p = &radio[i];
                const int16_t aim = p->paddle[PONG_PLAYER]
                                  + ((i == 0) ? 192 : 60);
                const int8_t way = (p->y < aim - 40) ? -1 : (p->y > aim + 40);
                pong_step(p, ((i == 1) && ((messages % 6) > 3)) ? -1 : way);
            }
            // Never both
            REQUIRE_FALSE((radio[0].send && radio[1].send));
            const int from = radio[1].send ? 1 : 0;
            if (radio[from].send && (++due > (step % 120))) {
                due = 0;
                messages++;
                radio[from].send = false;
                memcpy(data, radio[from].message, sizeof(data));
                REQUIRE(pong_receive(&radio[1 - from], data, sizeof(data)));
                REQUIRE(radio[0].points[0] == radio[1].points[1]);
                REQUIRE(radio[0].points[1] == radio[1].points[0]);
            }
            if (radio[0].over && radio[1].over)
                break;
        }
        REQUIRE(radio[0].over);
        REQUIRE(radio[1].over);
        REQUIRE(messages > 9);
    }

    struct pong game;
    pong_initRemote(&game, true, 1);
    const uint8_t bad[][PONG_MESSAGE] = { { 0, 0, 0, 0, 0, 0, 0 },
                                          { 0, 0, 0, 0, 255, 0, 0 },
                                          { 99, 0, 0, 0, 40, 0, 0 },
                                          { 0, 0, 255, 127, 40, 0, 0 } };
    for (auto &b : bad)
        REQUIRE_FALSE(pong_receive(&game, b, PONG_MESSAGE));
    REQUIRE_FALSE(pong_receive(&game, bad[0], 3));
}

TEST_CASE("Four in a row", "[games]")
{
    struct four game;
    volatile bool stop = false;

    four_init(&game);
    for (uint8_t column : { 0, 1, 1, 2, 2, 3, 2, 3, 3, 6 })
        REQUIRE(four_play(&game, column));
    REQUIRE_FALSE(four_over(&game));
    REQUIRE(four_play(&game, 3)); // Slanting
    REQUIRE(game.winner == 1);
    REQUIRE_FALSE(four_play(&game, 5));
    REQUIRE_FALSE(four_play(&game, 9));

    for (uint32_t seed = 1; seed < 20; seed++) {
        // Wins, and keeps the other from winning
        four_init(&game);
        for (uint8_t column : { 0, 6, 0, 6, 0, 6 })
            four_play(&game, column);
        REQUIRE(four_think(&game, 2, seed, &stop) == 0);
        four_init(&game);
        for (uint8_t column : { 0, 6, 0, 5, 0 })
            four_play(&game, column);
        REQUIRE(four_think(&game, 2, seed, &stop) == 0);

        // Six stones ahead beats two
        four_init(&game);
        while (!four_over(&game)) {
            const uint8_t depth = (four_side(&game) == 1) ? 6 : 1;
            const int column = four_think(&game, depth, seed + game.stones,
                                          &stop);
            REQUIRE(four_play(&game, column));
        }
        REQUIRE(game.winner != -1);
        REQUIRE(four_think(&game, 2, seed, &stop) == -ENOENT);
    }
}

static uint8_t waitPlayer()
{
    for (int i = 0; (i < 1000) && (gamePlayer_state() == GAME_PLAYER_THINKING);
         i++)
        usleep(10000);
    return gamePlayer_state();
}

TEST_CASE("Computer player thinks on its thread", "[games]")
{
    static struct chessGame chess;
    struct four four;
    chess_init(&chess);
    four_init(&four);

    REQUIRE(gamePlayer_chess(&chess.position, 1, 3) == 0);
    REQUIRE(waitPlayer() == GAME_PLAYER_DONE);
    const struct chessMove move = gamePlayer_takeChess();
    REQUIRE(chess_play(&chess, &move));
    REQUIRE(gamePlayer_state() == GAME_PLAYER_IDLE);

    REQUIRE(gamePlayer_four(&four, 2, 3) == 0);
    REQUIRE(waitPlayer() == GAME_PLAYER_DONE);
    REQUIRE(four_play(&four, gamePlayer_takeFour()));

    // Stopped, and at once at work again
    for (int i = 0; i < 20; i++) {
        REQUIRE(gamePlayer_chess(&chess.position, 2, i) == 0);
        gamePlayer_stop();
        REQUIRE(gamePlayer_state() == GAME_PLAYER_IDLE);
    }
    REQUIRE(gamePlayer_four(&four, 0, 3) == 0);
    REQUIRE(waitPlayer() == GAME_PLAYER_DONE);
    REQUIRE(four_play(&four, gamePlayer_takeFour()));
}

/**
 * Two radios with a duel, and messages that arrive at once.
 */
struct Duel {
    struct duel games[2];

    explicit Duel(uint32_t seed)
    {
        duel_init(&games[0], 0, seed);
        duel_init(&games[1], 1, seed);
    }

    void step()
    {
        for (int i = 0; i < 2; i++) {
            duel_step(&games[i]);
            if (games[i].send) {
                games[i].send = false;
                REQUIRE(duel_receive(&games[1 - i], games[i].message,
                                     DUEL_MESSAGE));
            }
        }
    }

    /// Until the snakes stand again, or the end.
    void round()
    {
        const uint8_t now = games[0].round;
        for (int i = 0; (i < 1000) && !(games[0].over && games[1].over)
                        && ((games[0].round == now) || (games[1].round == now));
             i++)
            step();
    }
};

TEST_CASE("Both radios see the same duel of snakes", "[games]")
{
    int wins[3] = {};
    unsigned eaten = 0;

    for (uint32_t seed = 1; seed <= 300; seed++) {
        Duel duel(seed);
        uint32_t random = seed * 77;
        for (int i = 0; (i < 20000) && !duel.games[0].over; i++) {
            // Now and then a turn, more often towards the food
            for (struct duel &game : duel.games) {
                const struct snake &own = game.snakes[game.own];
                const int head = snake_cell(&own, own.length - 1);
                const int dx = (game.food % SNAKE_COLUMNS)
                             - (head % SNAKE_COLUMNS);
                const int dy = (game.food / SNAKE_COLUMNS)
                             - (head / SNAKE_COLUMNS);
                if (game_random(&random, 12) == 0)
                    duel_turn(&game, (dx > 0) - (dx < 0), 0);
                else if (game_random(&random, 12) == 0)
                    duel_turn(&game, 0, (dy < 0) ? -1 : 1);
            }
            duel.step();
        }
        duel.round();

        CAPTURE(seed);
        const struct duel &a = duel.games[0], &b = duel.games[1];
        REQUIRE(a.over);
        REQUIRE(b.over);
        REQUIRE(a.winner == b.winner);
        REQUIRE(a.food == b.food);
        for (int i = 0; i < 2; i++) {
            REQUIRE(a.snakes[i].length == b.snakes[i].length);
            REQUIRE(a.snakes[i].score == b.snakes[i].score);
            REQUIRE(a.snakes[i].length == (4 + a.snakes[i].score));
            for (int k = 0; k < a.snakes[i].length; k++)
                REQUIRE(snake_cell(&a.snakes[i], k)
                        == snake_cell(&b.snakes[i], k));
            eaten += a.snakes[i].score;
        }
        wins[a.winner]++;
    }
    // Neither side is better off
    REQUIRE(wins[0] > 75);
    REQUIRE(wins[1] > 75);
    REQUIRE(eaten > 100);
}

/**
 * Put a snake on cells, the head last.
 */
static void place(struct snake &snake, std::initializer_list<uint16_t> cells)
{
    snake.tail = 0;
    snake.length = 0;
    for (uint16_t cell : cells)
        snake.body[snake.length++] = cell;
}

TEST_CASE("A duel paused at one radio goes on", "[games]")
{
    // The snakes start in rows of their own, and run to the edge
    struct duel games[2];
    bool waiting[2] = { false, false };
    int paused = 0;

    duel_init(&games[0], 0, 5);
    duel_init(&games[1], 1, 5);
    for (int i = 0; (i < 3000) && !games[0].over && !games[1].over; i++) {
        // The second one stops while the snakes run, longer than a round
        if ((games[1].phase == DUEL_RUNNING) && (games[1].cell == 2)
            && (games[1].round == 0) && (paused < 1000))
            paused++;
        else
            duel_step(&games[1]);
        duel_step(&games[0]);

        for (int side = 0; side < 2; side++) {
            struct duel &from = games[side];
            struct duel &to = games[1 - side];
            waiting[side] = waiting[side] || from.send;
            from.send = false;
            if (!waiting[side] || !duel_ready(&to))
                continue;
            REQUIRE(duel_receive(&to, from.message, DUEL_MESSAGE));
            waiting[side] = false;
        }
    }

    REQUIRE(paused == 1000);
    REQUIRE(games[0].round > 0);
    REQUIRE(games[1].round == games[0].round);
}

TEST_CASE("Snakes collide", "[games]")
{
    Duel duel(5);
    const auto at = [](int column, int row) {
        return (uint16_t)((row * SNAKE_COLUMNS) + column);
    };
    const auto set = [&](std::initializer_list<uint16_t> first,
                         std::initializer_list<uint16_t> second,
                         uint16_t food) {
        for (struct duel &game : duel.games) {
            place(game.snakes[0], first);
            place(game.snakes[1], second);
            game.food = food;
        }
        duel.round();
        REQUIRE(duel.games[0].over);
        REQUIRE(duel.games[1].winner == duel.games[0].winner);
        return duel.games[0].winner;
    };

    SECTION("head on, with a cell between them")
    REQUIRE(set({ at(3, 5), at(4, 5), at(5, 5) },
                { at(9, 5), at(8, 5), at(7, 5) }, 0)
            == DUEL_DRAW);
    SECTION("head on, side by side")
    REQUIRE(set({ at(3, 5), at(4, 5), at(5, 5) },
                { at(8, 5), at(7, 5), at(6, 5) }, 0)
            == DUEL_DRAW);
    SECTION("into the side of the other")
    REQUIRE(set({ at(3, 5), at(4, 5), at(5, 5) },
                { at(6, 7), at(6, 6), at(6, 5), at(6, 4) }, 0)
            == 1);
    SECTION("the food between them decides")
    {
        // The second eats at once, then both meet
        REQUIRE(set({ at(3, 5), at(4, 5), at(5, 5) },
                    { at(11, 5), at(10, 5), at(9, 5) }, at(8, 5))
                == 1);
        REQUIRE(duel.games[0].snakes[1].score == 1);
    }
    SECTION("the wall")
    REQUIRE(set({ at(15, 5), at(16, 5), at(17, 5) },
                { at(16, 9), at(15, 9), at(14, 9) }, 0)
            == 1);
}

TEST_CASE("Messages that do not fit a duel", "[games]")
{
    struct duel game;
    duel_init(&game, 0, 1);
    const uint8_t back[] = { 0, 0x00, 0x00 }; // The other goes left: right
    const uint8_t late[] = { 1, 0xAA, 0xAA };
    const uint8_t good[] = { 0, 0xAA, 0xAA };
    REQUIRE_FALSE(duel_receive(&game, back, sizeof(back)));
    REQUIRE_FALSE(duel_receive(&game, late, sizeof(late)));
    REQUIRE_FALSE(duel_receive(&game, good, 2));
    REQUIRE(duel_receive(&game, good, sizeof(good)));
    REQUIRE_FALSE(duel_receive(&game, good, sizeof(good)));

    // Straight back is no turn, two keys in a cell keep the last
    duel_turn(&game, -1, 0);
    REQUIRE(game.next == 0);
    duel_turn(&game, 0, 1);
    duel_turn(&game, 0, -1);
    REQUIRE(game.next == 3);
}

TEST_CASE("Rows of the other player push the field up", "[games]")
{
    struct blocks game;
    blocks_init(&game, 0, 3);
    game.cells[BLOCKS_ROWS - 1][2] = 1;

    blocks_raise(&game, 2, 4);
    blocks_raise(&game, 1, 7);
    REQUIRE(game.coming == 3);
    // Not under the piece that falls
    REQUIRE(game.cells[BLOCKS_ROWS - 1][0] == 0);
    blocks_drop(&game);
    REQUIRE(game.coming == 0);
    REQUIRE_FALSE(game.over);
    for (int row = BLOCKS_ROWS - 3; row < BLOCKS_ROWS; row++) {
        for (int i = 0; i < BLOCKS_COLUMNS; i++)
            REQUIRE(game.cells[row][i] == ((i == 7) ? 0 : BLOCKS_RAISED));
    }
    REQUIRE(game.cells[BLOCKS_ROWS - 4][2] == 1);

    // A full row counts for the other
    REQUIRE(game.cleared == 0);
    memset(game.cells[BLOCKS_ROWS - 1], 1, BLOCKS_COLUMNS);
    blocks_drop(&game);
    REQUIRE(game.cleared == 1);
    REQUIRE(game.lines == 1);

    // Too many
    blocks_raise(&game, 200, 0);
    REQUIRE(game.coming == BLOCKS_ROWS);
    blocks_drop(&game);
    REQUIRE(game.over);
}
