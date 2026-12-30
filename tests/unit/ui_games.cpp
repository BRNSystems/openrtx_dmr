/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <csignal>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "core/game_link.h"
#include "core/state.h"
#include "core/voicePrompts.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"

extern "C" {
#include "ui/ui_default.h"
#include "ui/ui_games.h"
}

static constexpr int LATENCY_MS = 300;
static constexpr size_t RECORD = 64; ///< Bytes of a packet in the pipe.

/**
 * A radio: the Games screen of this process, and the channel to the one of
 * the other process.
 */
struct Player {
    int in;
    int out;
    const char *call;
    int lossPercent;
    long long dueAt = 0;
    std::string due;
    int packets = 0;

    Player(int in, int out, const char *call, int lossPercent)
        : in(in), out(out), call(call), lossPercent(lossPercent)
    {
        state.channel.mode = OPMODE_M17;
        state.channel.rx_only = false;
        state.txDisable = false;
        state.settings.gamesRadio = 1;
        state.settings.sqlDbm = 10; // The level is 0 without a radio
        strcpy(state.settings.callsign, call);
        state.settings.vpLevel = vpNone;
        srand(call[0]); // The same losses each time
        _ui_gamesEnter();
    }

    void press(uint32_t key)
    {
        kbd_msg_t msg = {};
        msg.keys = key;
        _ui_gamesKey(msg);
        msg.keys = 0;
        _ui_gamesKey(msg);
        run(30);
    }

    void run(int ms)
    {
        for (int i = 0; i < ms; i += 10) {
            char destination[GAME_PEER_SIZE], text[GAME_LINK_TEXT_SIZE];
            _ui_gamesTick(false);
            if (due.empty() && gameLink_takeText(destination, text)) {
                due = std::string(call) + " " + text;
                dueAt = getTick() + LATENCY_MS;
                packets++;
            }
            if (!due.empty() && (getTick() >= dueAt)) {
                if ((rand() % 100) >= lossPercent) {
                    due.resize(RECORD);
                    (void)!write(out, due.data(), RECORD);
                }
                due.clear();
            }
            char heard[RECORD];
            if (read(in, heard, RECORD) > 0) {
                char *space = strchr(heard, ' ');
                *space = 0;
                gameLink_rxText(heard, space + 1);
            }
            usleep(10000);
        }
    }

    bool until(const std::function<bool()> &done, int ms = 40000)
    {
        for (int i = 0; (i < ms) && !done(); i += 20)
            run(20);
        return done();
    }

    static uint8_t link()
    {
        struct gameLinkStatus st;
        gameLink_status(&st);
        return st.state;
    }
};

/**
 * Play a game on both: each returns 0, or the number of what failed.
 */
static void playTwo(uint8_t kind, int loss,
                    const std::function<int(Player &)> &play)
{
    int there[2], back[2];
    REQUIRE(pipe2(there, O_NONBLOCK) == 0);
    REQUIRE(pipe2(back, O_NONBLOCK) == 0);
    signal(SIGPIPE, SIG_IGN);

    const pid_t child = fork();
    REQUIRE(child >= 0);
    const bool host = (child != 0);
    Player player(host ? back[0] : there[0], host ? there[1] : back[1],
                  host ? "HOST" : "GUEST", loss);
    int ret = 0;

    if (host) {
        for (int i = 0; i < kind; i++)
            player.press(KEY_DOWN);
        player.press(KEY_ENTER);
        player.press(KEY_DOWN);
        player.press(KEY_DOWN);
        player.press(KEY_ENTER);
    } else {
        player.press(KEY_UP);
        player.press(KEY_UP);
        player.press(KEY_ENTER);
        if (!player.until(
                [] { return Player::link() == GAME_SESSION_OFFERED; }))
            ret = 100;
        player.press(KEY_ENTER);
    }

    if ((ret == 0) && !player.until([] { return _ui_gamePlay() != nullptr; }))
        ret = 101;
    if (ret == 0)
        ret = (_ui_gamePlay()->kind == kind) ? play(player) : 102;
    player.run(1500);

    if (host == false)
        _exit(ret);
    int status = 0;
    waitpid(child, &status, 0);
    for (int fd : { there[0], there[1], back[0], back[1] })
        close(fd);
    _ui_gamesExit();
    // The goodbye goes nowhere, but out of the way of the next game
    char destination[GAME_PEER_SIZE], text[GAME_LINK_TEXT_SIZE];
    for (int i = 0; i < 100; i++) {
        _ui_gamesTick(false);
        gameLink_takeText(destination, text);
        usleep(10000);
    }
    REQUIRE(ret == 0);
    REQUIRE(WIFEXITED(status));
    REQUIRE(WEXITSTATUS(status) == 0);
}

/**
 * Put the cursor on a square of the board and press 5.
 */
static void pick(Player &player, const char *square)
{
    const bool black = _ui_gamePlay()->second;
    const int file = square[0] - 'a', rank = square[1] - '1';
    const int column = black ? 7 - file : file;
    const int row = black ? rank : 7 - rank;
    while (_ui_gamePlay()->column != column)
        player.press(KEY_6);
    while (_ui_gamePlay()->row != row)
        player.press(KEY_8);
    player.press(KEY_5);
}

static int chessGame(Player &player)
{
    static const char *const moves[][2] = {
        { "f2", "f3" }, { "e7", "e5" }, { "g2", "g4" }, { "d8", "h4" }
    };
    for (int i = 0; i < 4; i++) {
        if (((i & 1) != 0) == _ui_gamePlay()->second) {
            // Not before the turn
            if (!player.until([] { return _ui_gameOwnTurn(_ui_gamePlay()); }))
                return 1;
            pick(player, moves[i][0]);
            pick(player, moves[i][1]);
        } else if (!player.until(
                       [=] { return _ui_gamePlay()->u.chess.moves > i; })) {
            return 2;
        }
    }
    return (_ui_gamePlay()->over && (_ui_gamePlay()->status == CHESS_MATE)) ?
               0 :
               3;
}

TEST_CASE("Two radios play chess", "[games][ui]")
{
    playTwo(GAME_CHESS, 0, chessGame);
}

TEST_CASE("Two radios play chess over a bad channel", "[games][ui]")
{
    playTwo(GAME_CHESS, 20, chessGame);
}

TEST_CASE("Two radios play four in a row", "[games][ui]")
{
    playTwo(GAME_FOUR, 0, [](Player &player) {
        const struct gamePlay *play = _ui_gamePlay();
        // The first side piles up, the second beside it
        while (!play->over) {
            if (!player.until(
                    [=] { return play->over || _ui_gameOwnTurn(play); }))
                return 1;
            if (play->over)
                break;
            const int column = play->second ? 5 : 2;
            while (play->column != column)
                player.press(KEY_6);
            player.press(KEY_5);
        }
        return (play->u.four.winner == 1) ? 0 : 2;
    });
}

TEST_CASE("Two radios race and compare the scores", "[games][ui]")
{
    playTwo(GAME_MINES, 0, [](Player &player) {
        const struct gamePlay *play = _ui_gamePlay();
        // The same field on both: open all cells until a mine
        while (!play->over) {
            player.press(KEY_5);
            player.press(KEY_6);
            if (play->column == 0)
                player.press(KEY_8);
        }
        if (!player.until([=] { return play->haveTheirs; }))
            return 2;
        return (play->score == play->theirs) ? 0 : 3;
    });
}

static int snakeDuel(Player &player)
{
    const struct gamePlay *play = _ui_gamePlay();
    // Into the wall, one of them by another way
    if (play->second)
        player.press(KEY_2);
    if (!player.until([=] { return play->over; }, 60000))
        return 1;
    return play->u.duel.over ? 0 : 2;
}

TEST_CASE("Two radios play snake on one field", "[games][ui]")
{
    playTwo(GAME_SNAKE, 0, snakeDuel);
}

TEST_CASE("Two radios play snake over a bad channel", "[games][ui]")
{
    playTwo(GAME_SNAKE, 20, snakeDuel);
}

TEST_CASE("Rows cleared in blocks go to the other radio", "[games][ui]")
{
    playTwo(GAME_BLOCKS, 0, [](Player &player) {
        struct blocks *blocks =
            const_cast<struct blocks *>(&_ui_gamePlay()->u.blocks);
        const struct gamePlay *play = _ui_gamePlay();
        if (play->second) {
            // Two full rows, seen when the next piece lands
            memset(blocks->cells[BLOCKS_ROWS - 2], 1, 2 * BLOCKS_COLUMNS);
            player.press(KEY_0);
            if (blocks->lines != 2)
                return 1;
            if (!player.until([=] { return blocks->cleared == 0; }))
                return 2;
            // The other fills up its field and says so
            if (!player.until([=] { return play->over; }))
                return 3;
            return play->haveTheirs ? 0 : 4;
        }
        if (!player.until([=] { return blocks->coming == 2; }))
            return 5;
        player.press(KEY_0);
        if (blocks->cells[BLOCKS_ROWS - 1][0]
                + blocks->cells[BLOCKS_ROWS - 1][1]
            < BLOCKS_RAISED)
            return 6;
        while (!play->over)
            player.press(KEY_0);
        return 0;
    });
}

TEST_CASE("Two radios play pong", "[games][ui]")
{
    playTwo(GAME_PONG, 0, [](Player &player) {
        const struct gamePlay *play = _ui_gamePlay();
        // Both paddles stay at the top
        kbd_msg_t held = {};
        held.keys = KEY_2;
        _ui_gamesKey(held);
        return player.until([=] {
            return (play->u.pong.points[0] + play->u.pong.points[1]) >= 2;
        }) ?
                   0 :
                   1;
    });
}

TEST_CASE("The other radio leaves", "[games][ui]")
{
    playTwo(GAME_CHESS, 0, [](Player &player) {
        const struct gamePlay *play = _ui_gamePlay();
        if (std::string(player.call) == "GUEST") {
            player.press(KEY_ESC);
            player.press(KEY_ESC);
            return (_ui_gamePlay() == nullptr) ? 0 : 1;
        }
        return player.until([=] { return play->over; }) ? 0 : 2;
    });
}

TEST_CASE("No radio game without the setting", "[games][ui]")
{
    state.channel.mode = OPMODE_M17;
    strcpy(state.settings.callsign, "AB1CDE");
    state.settings.gamesRadio = 0;
    REQUIRE(_ui_gamesEnter() == 0);
    kbd_msg_t msg = {};
    for (uint32_t key : { KEY_ENTER, KEY_DOWN, KEY_DOWN, KEY_ENTER }) {
        msg.keys = key;
        _ui_gamesKey(msg);
        msg.keys = 0;
        _ui_gamesKey(msg);
    }
    REQUIRE(Player::link() == GAME_SESSION_CLOSED);
    for (int i = 0; i < 50; i++) {
        _ui_gamesTick(false);
        usleep(10000);
    }
    REQUIRE_FALSE(gameLink_textPending());
    _ui_gamesExit();
    REQUIRE_FALSE(_ui_gamesOpen());
}
