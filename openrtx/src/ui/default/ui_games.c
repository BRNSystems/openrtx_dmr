/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_GAMES

#include "ui/ui_games.h"
#include "core/beeps.h"
#include "core/game_player.h"
#include "core/game_random.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/state.h"
#include "core/utils.h"
#include "core/voicePrompts.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STEP_MS 25       ///< A step of a game.
#define STEPS_MAX 4      ///< Steps made up for in one go, then time is lost.
#define REPEAT_AFTER 8   ///< Steps a key is held before it repeats.
#define REPEAT_EVERY 3
#define RESULT_BYTES 4   ///< Of a race between radios: the score.
#define LOST_BYTES 5     ///< Blocks: BLOCKS_LOST and the score.
#define ROWS_BYTES 3     ///< Blocks: BLOCKS_CLEARED, rows, free column.
#define WON_POINTS 10000 ///< Mines, less a second each.
#define STEPS_SECOND 40
#define BOX_HEIGHT 44
#define LEVEL_NORMAL 1
#define THEY_BEEP_HZ 660
#define THEY_BEEP_TICKS 4

// Keys of the four directions
#define KEYS_LEFT (KEY_4 | KEY_LEFT | KNOB_LEFT)
#define KEYS_RIGHT (KEY_6 | KEY_RIGHT | KNOB_RIGHT)
#define KEYS_UP (KEY_2 | KEY_UP)
#define KEYS_DOWN (KEY_8 | KEY_DOWN)
#define KEYS_DO (KEY_5 | KEY_ENTER)

static const char *const gameNames[GAME_KINDS] = {
    "Breakout", "Pong",  "Blocks", "Snake",
    "2048",     "Mines", "Chess",  "Four in a row",
};

/**
 * First byte of the messages of Blocks between radios.
 */
enum blocksMessage {
    BLOCKS_CLEARED = 0, ///< Rows cleared, they go to the other field.
    BLOCKS_LOST,        ///< The sender's field is full.
};

enum gamesView {
    VIEW_MENU = 0, ///< The games.
    VIEW_START,    ///< Level or opponent.
    VIEW_LINK,     ///< Another radio is invited or waited for.
    VIEW_PLAY,
};

/**
 * Rows after the games.
 */
enum menuRow {
    ROW_JOIN = GAME_KINDS, ///< Wait for an invitation.
    ROW_RADIO,             ///< Setting games_radio.
    MENU_ROWS,
};

/**
 * What a row of VIEW_START starts.
 */
struct startRow {
    const char *name;
    uint8_t level;
    uint8_t opponent; ///< enum gameOpponent.
};

static const struct startRow startRows[] = {
    { "Easy", 0, GAME_ALONE },
    { "Normal", LEVEL_NORMAL, GAME_ALONE },
    { "Hard", 2, GAME_ALONE },
    { "With a radio (TX)", LEVEL_NORMAL, GAME_BY_RADIO },
    { "Two players here", LEVEL_NORMAL, GAME_TWO_HERE }, // Board games
};

/**
 * The games, on the heap while the screen is open.
 */
struct games {
    struct gamePlay play;
    long long stepAt;   ///< Time of the last step.
    uint32_t held;      ///< Keys down.
    const char *note;   ///< Why the last thing failed.
    const char *result; ///< First line of the box at the end.
    uint8_t view;       ///< enum gamesView.
    uint8_t menu;       ///< Row of VIEW_MENU.
    uint8_t start;      ///< Row of VIEW_START.
    uint8_t heldSteps;
    uint8_t linkState;  ///< enum gameSessionState drawn.
    uint8_t linkTries;
    bool linkBusy;
    bool paused;
    bool scoreDue; ///< The result has to be sent.
    bool redraw;
};

static struct games *gm;

static bool isBoard(const uint8_t kind)
{
    return (kind == GAME_CHESS) || (kind == GAME_FOUR);
}

/*
 * Games that go on by themselves.
 */
static bool isMoving(const uint8_t kind)
{
    return (kind == GAME_BREAKOUT) || (kind == GAME_PONG)
        || (kind == GAME_BLOCKS) || (kind == GAME_SNAKE);
}

/*
 * Blocks and Snake with another radio act on each other. The rest, but Pong
 * and the board games, are races for the higher score.
 */
static bool isVersus(const struct gamePlay *play, const uint8_t kind)
{
    return (play->opponent == GAME_BY_RADIO) && (play->kind == kind);
}

static bool isRace(const struct gamePlay *play)
{
    return (play->opponent == GAME_BY_RADIO) && !isBoard(play->kind)
        && (play->kind != GAME_PONG) && (play->kind != GAME_BLOCKS)
        && (play->kind != GAME_SNAKE);
}

int _ui_gamesEnter(void)
{
    free(gm);
    gm = calloc(1, sizeof(struct games));
    return (gm == NULL) ? -ENOMEM : 0;
}

void _ui_gamesExit(void)
{
    gamePlayer_stop();
    gameLink_leave();
    free(gm);
    gm = NULL;
}

bool _ui_gamesOpen(void)
{
    return gm != NULL;
}

/*
 * Course of a game
 */

const struct gamePlay *_ui_gamePlay(void)
{
    return ((gm != NULL) && (gm->view == VIEW_PLAY)) ? &gm->play : NULL;
}

bool _ui_gameOwnTurn(const struct gamePlay *play)
{
    if (play->opponent == GAME_TWO_HERE)
        return true;

    const bool secondMoves = (play->kind == GAME_CHESS) ?
                                 play->u.chess.position.black :
                                 (four_side(&play->u.four) < 0);
    return secondMoves == play->second;
}

static void finish(const char *result)
{
    gm->play.over = true;
    gm->paused = false;
    gm->result = result;
    gm->redraw = true;
}

static uint32_t minesScore(const struct gamePlay *play)
{
    const uint32_t seconds = play->steps / STEPS_SECOND;

    if (play->u.mines.won == false)
        return play->u.mines.open;
    return (seconds < WON_POINTS) ? (WON_POINTS - seconds) : 0;
}

static uint32_t scoreOf(const struct gamePlay *play)
{
    switch (play->kind) {
        case GAME_BREAKOUT:
            return play->u.breakout.score;
        case GAME_BLOCKS:
            return play->u.blocks.score;
        case GAME_SNAKE:
            return play->u.snake.score;
        case GAME_2048:
            return play->u.g2048.score;
        default:
            return minesScore(play);
    }
}

/*
 * Both results of a race are there.
 */
static void compareScores(void)
{
    const struct gamePlay *play = &gm->play;

    if (!play->over || !play->haveTheirs)
        return;

    if (play->score == play->theirs)
        finish("A draw");
    else
        finish((play->score > play->theirs) ? "You win" : "You lose");
}

static void checkBoardOver(void)
{
    struct gamePlay *play = &gm->play;
    const bool alone = (play->opponent != GAME_TWO_HERE);

    if (play->kind == GAME_CHESS) {
        play->status = chess_status(&play->u.chess);
        if (play->status == CHESS_MATE) {
            const bool blackWins = !play->u.chess.position.black;
            if (alone)
                finish((blackWins == play->second) ? "You win" : "You lose");
            else
                finish(blackWins ? "Black wins" : "White wins");
        } else if (play->status >= CHESS_STALEMATE) {
            finish("A draw");
        }
        return;
    }

    if (!four_over(&play->u.four))
        return;
    const int8_t winner = play->u.four.winner;
    if (winner == 0)
        finish("A draw");
    else if (alone)
        finish(((winner < 0) == play->second) ? "You win" : "You lose");
    else
        finish((winner > 0) ? "Yellow wins" : "Red wins");
}

static void duelOver(void)
{
    const struct duel *duel = &gm->play.u.duel;

    if (duel->over == false)
        return;
    if (duel->winner == DUEL_DRAW)
        finish("A draw");
    else
        finish((duel->winner == duel->own) ? "You win" : "You lose");
}

/*
 * The end of a game with a score.
 */
static void checkScoreOver(void)
{
    struct gamePlay *play = &gm->play;
    bool over = false;

    switch (play->kind) {
        case GAME_BREAKOUT:
            over = play->u.breakout.over;
            break;
        case GAME_PONG:
            if (play->u.pong.over)
                finish((play->u.pong.points[PONG_PLAYER]
                        > play->u.pong.points[PONG_COMPUTER]) ?
                           "You win" :
                           "You lose");
            return;
        case GAME_BLOCKS:
            over = play->u.blocks.over;
            break;
        case GAME_SNAKE:
            if (play->opponent == GAME_BY_RADIO) {
                duelOver();
                return;
            }
            over = play->u.snake.over;
            break;
        case GAME_2048:
            over = play->u.g2048.over;
            break;
        default:
            over = play->u.mines.over;
            break;
    }

    if (!over || play->over)
        return;

    play->score = scoreOf(play);
    finish("The end");
    if ((play->kind == GAME_MINES) && play->u.mines.won)
        gm->result = "Field cleared";
    if (play->opponent == GAME_BY_RADIO) {
        gm->result = isRace(play) ? "Wait for the other" : "You lose";
        gm->scoreDue = true;
        compareScores();
    }
}

static void checkOver(void)
{
    if (gm->play.over)
        return;
    if (isBoard(gm->play.kind))
        checkBoardOver();
    else
        checkScoreOver();
}

static uint32_t newSeed(void)
{
    uint32_t seed = (uint32_t)getTick();
    return game_random(&seed, UINT32_MAX);
}

/*
 * Start a game. By radio, seed and level are those of the invitation.
 */
static void startGame(const uint8_t kind, const uint8_t level,
                      const uint8_t opponent, const uint32_t seed,
                      const bool host)
{
    struct gamePlay *play = &gm->play;

    gamePlayer_stop();
    memset(play, 0, sizeof(*play));
    play->kind = kind;
    play->level = level;
    play->opponent = opponent;
    play->from = CHESS_OFF_BOARD;
    // Who begins is drawn by lot; alone and at one radio the player does
    if (opponent == GAME_BY_RADIO)
        play->second = (((seed >> 8) & 1) != 0) == host;

    switch (kind) {
        case GAME_BREAKOUT:
            breakout_init(&play->u.breakout, level, seed);
            break;
        case GAME_PONG:
            if (opponent == GAME_BY_RADIO)
                pong_initRemote(&play->u.pong, !play->second, seed);
            else
                pong_init(&play->u.pong, level, seed);
            break;
        case GAME_BLOCKS:
            blocks_init(&play->u.blocks, level, seed);
            break;
        case GAME_SNAKE:
            if (opponent == GAME_BY_RADIO)
                duel_init(&play->u.duel, play->second ? 1 : 0, seed);
            else
                snake_init(&play->u.snake, level, seed);
            break;
        case GAME_2048:
            game2048_init(&play->u.g2048, seed);
            break;
        case GAME_MINES:
            mines_init(&play->u.mines, level, seed);
            play->column = MINES_COLUMNS / 2;
            play->row = MINES_ROWS / 2;
            break;
        case GAME_CHESS:
            chess_init(&play->u.chess);
            play->column = 4;
            play->row = 6;
            break;
        default:
            four_init(&play->u.four);
            play->column = FOUR_COLUMNS / 2;
            break;
    }

    gm->view = VIEW_PLAY;
    gm->stepAt = getTick();
    gm->paused = false;
    gm->scoreDue = false;
    gm->result = NULL;
    gm->redraw = true;
}

/*
 * A move of a board game, of whichever side; false if it is not allowed.
 */
static bool playChess(const struct chessMove *move)
{
    if (!chess_play(&gm->play.u.chess, move))
        return false;

    gm->play.last = *move;
    gm->redraw = true;
    checkOver();
    return true;
}

static bool playFour(const uint8_t column)
{
    if (!four_play(&gm->play.u.four, column))
        return false;

    gm->redraw = true;
    checkOver();
    return true;
}

/*
 * Keys of a game
 */

static uint8_t stepped(const uint8_t at, const uint8_t count,
                       const uint32_t keys, const uint32_t back,
                       const uint32_t on)
{
    if ((keys & back) != 0)
        return (at + count - 1) % count;
    if ((keys & on) != 0)
        return (at + 1) % count;

    return at;
}

/*
 * Pick a piece, or put it on the square of the cursor.
 */
static void chessPick(void)
{
    struct gamePlay *play = &gm->play;
    const struct chessPosition *p = &play->u.chess.position;
    const uint8_t square = play->second ?
                               CHESS_SQUARE(7 - play->column, play->row) :
                               CHESS_SQUARE(play->column, 7 - play->row);
    const int8_t piece = p->board[square];

    if ((piece != CHESS_NONE) && ((piece < 0) == p->black)) {
        play->from = (play->from == square) ? CHESS_OFF_BOARD : square;
        return;
    }
    if (play->from == CHESS_OFF_BOARD)
        return;

    struct chessMove move = { play->from, square, CHESS_NONE };
    if ((abs(p->board[play->from]) == CHESS_PAWN)
        && (((square >> 4) == 0) || ((square >> 4) == 7)))
        move.promotion = CHESS_QUEEN;

    play->from = CHESS_OFF_BOARD;
    if (playChess(&move) && (play->opponent == GAME_BY_RADIO)) {
        const uint8_t message[] = { play->u.chess.moves, move.from, move.to,
                                    move.promotion };
        gameLink_send(message, sizeof(message), (uint32_t)getTick());
    }
}

static void fourDrop(void)
{
    struct gamePlay *play = &gm->play;

    if (!playFour(play->column) || (play->opponent != GAME_BY_RADIO))
        return;

    const uint8_t message[] = { play->u.four.stones, play->column };
    gameLink_send(message, sizeof(message), (uint32_t)getTick());
}

static void boardKeys(const uint32_t keys)
{
    struct gamePlay *play = &gm->play;

    if (play->kind == GAME_FOUR) {
        play->column = stepped(play->column, FOUR_COLUMNS, keys,
                               KEYS_LEFT | KEY_UP, KEYS_RIGHT | KEY_DOWN);
        if (((keys & (KEYS_DO | KEY_8)) != 0) && _ui_gameOwnTurn(play))
            fourDrop();
        return;
    }

    play->column = stepped(play->column, 8, keys, KEYS_LEFT, KEYS_RIGHT);
    play->row = stepped(play->row, 8, keys, KEYS_UP, KEYS_DOWN);
    if (((keys & KEYS_DO) != 0) && _ui_gameOwnTurn(play))
        chessPick();
}

static void mineKeys(const uint32_t keys)
{
    struct gamePlay *play = &gm->play;

    play->column = stepped(play->column, MINES_COLUMNS, keys, KEYS_LEFT,
                           KEYS_RIGHT);
    play->row = stepped(play->row, MINES_ROWS, keys, KEYS_UP, KEYS_DOWN);
    if ((keys & KEYS_DO) != 0)
        mines_open(&play->u.mines, play->column, play->row);
    if ((keys & (KEY_0 | KEY_STAR)) != 0)
        mines_flag(&play->u.mines, play->column, play->row);
}

/*
 * Direction of keys: -1, 0 or 1.
 */
static int8_t way(const uint32_t keys, const uint32_t back, const uint32_t on)
{
    return ((keys & on) != 0) - ((keys & back) != 0);
}

/*
 * Keys just pressed in a game that is on.
 */
static void playKeys(const uint32_t keys)
{
    struct gamePlay *play = &gm->play;
    const int8_t dx = way(keys, KEYS_LEFT, KEYS_RIGHT);
    const int8_t dy = way(keys, KEYS_UP, KEYS_DOWN);

    switch (play->kind) {
        case GAME_BREAKOUT:
            if ((keys & (KEYS_DO | KEY_0)) != 0)
                breakout_serve(&play->u.breakout);
            break;
        case GAME_BLOCKS:
            if (dx != 0)
                blocks_move(&play->u.blocks, dx);
            if ((keys & (KEYS_UP | KEY_5)) != 0)
                blocks_turn(&play->u.blocks);
            if ((keys & (KEY_0 | KEY_ENTER)) != 0)
                blocks_drop(&play->u.blocks);
            break;
        case GAME_SNAKE:
            if ((dx != 0) == (dy != 0))
                break;
            if (play->opponent == GAME_BY_RADIO)
                duel_turn(&play->u.duel, dx, dy);
            else
                snake_turn(&play->u.snake, dx, dy);
            break;
        case GAME_2048:
            if ((dx != 0) != (dy != 0))
                game2048_slide(&play->u.g2048, dx, dy);
            break;
        case GAME_MINES:
            mineKeys(keys);
            break;
        case GAME_PONG:
            break;
        default:
            boardKeys(keys);
            break;
    }

    checkOver();
}

static void leaveGame(void)
{
    gamePlayer_stop();
    if (gm->play.opponent == GAME_BY_RADIO) {
        gameLink_leave();
        gm->view = VIEW_MENU;
        return;
    }
    gm->view = VIEW_START;
}

static void playKey(const uint32_t pressed)
{
    if (gm->play.over || gm->paused) {
        if ((pressed & KEY_ESC) != 0) {
            leaveGame();
        } else if (((pressed & KEY_ENTER) != 0) && gm->paused) {
            gm->paused = false;
            gm->stepAt = getTick();
        } else if (((pressed & KEY_ENTER) != 0)
                   && (gm->play.opponent != GAME_BY_RADIO)) {
            startGame(gm->play.kind, gm->play.level, gm->play.opponent,
                      newSeed(), true);
        }
        return;
    }

    if ((pressed & KEY_ESC) != 0) {
        // A piece picked goes back first
        if (gm->play.from != CHESS_OFF_BOARD)
            gm->play.from = CHESS_OFF_BOARD;
        else
            gm->paused = true;
        return;
    }

    playKeys(pressed);
}

/*
 * Menus
 */

static const char *linkProblem(const int error)
{
    switch (error) {
        case 0:
            return NULL;
        case -ENOTSUP:
            return "Needs APRS, M17 or DMR";
        case -EADDRNOTAVAIL:
            return "Set a callsign or DMR ID";
        case -EPERM:
            return (state.settings.gamesRadio == 0) ? "Radio games are off" :
                                                      "TX is off here";
        default:
            return "No memory";
    }
}

/*
 * Invite to the game chosen, or with GAME_KINDS wait for an invitation.
 */
static void openLink(const uint8_t kind)
{
    const uint32_t now = (uint32_t)getTick();
    const struct gameOffer offer = { newSeed(), kind, LEVEL_NORMAL };
    int ret = gameLink_check();

    if (ret == 0)
        ret = (kind < GAME_KINDS) ? gameLink_host(&offer, now) :
                                    gameLink_listen(now);

    gm->note = linkProblem(ret);
    if (ret == 0)
        gm->view = VIEW_LINK;
}

static uint8_t startCount(void)
{
    return isBoard(gm->menu) ? ARRAY_SIZE(startRows) :
                               (ARRAY_SIZE(startRows) - 1);
}

static bool menuKey(const uint32_t keys)
{
    if ((keys & KEY_ESC) != 0)
        return false;

    gm->menu = stepped(gm->menu, MENU_ROWS, keys, KEY_UP | KNOB_LEFT,
                       KEY_DOWN | KNOB_RIGHT);
    if (keys != 0)
        gm->note = NULL;
    if ((keys & KEY_ENTER) == 0)
        return true;

    if (gm->menu == ROW_JOIN) {
        openLink(GAME_KINDS);
    } else if (gm->menu == ROW_RADIO) {
        state.settings.gamesRadio = !state.settings.gamesRadio;
    } else {
        gm->start = LEVEL_NORMAL;
        gm->view = VIEW_START;
    }

    return true;
}

static void startKey(const uint32_t keys)
{
    if ((keys & KEY_ESC) != 0) {
        gm->view = VIEW_MENU;
        gm->note = NULL;
        return;
    }

    gm->start = stepped(gm->start, startCount(), keys, KEY_UP | KNOB_LEFT,
                        KEY_DOWN | KNOB_RIGHT);
    if (keys != 0)
        gm->note = NULL;
    if ((keys & KEY_ENTER) == 0)
        return;

    const struct startRow *row = &startRows[gm->start];
    if (row->opponent == GAME_BY_RADIO)
        openLink(gm->menu);
    else
        startGame(gm->menu, row->level, row->opponent, newSeed(), true);
}

static void linkKey(const uint32_t keys)
{
    if ((keys & KEY_ESC) != 0) {
        gameLink_leave();
        gm->view = VIEW_MENU;
    } else if ((keys & KEY_ENTER) != 0) {
        gameLink_join((uint32_t)getTick());
    }
}

bool _ui_gamesKey(const kbd_msg_t msg)
{
    // Only keys that were not down before count, each once
    const uint32_t pressed = msg.keys & ~gm->held;

    gm->held = msg.keys;
    gm->heldSteps = 0;
    if (msg.long_press || (pressed == 0))
        return true;

    switch (gm->view) {
        case VIEW_MENU:
            return menuKey(pressed);
        case VIEW_START:
            startKey(pressed);
            break;
        case VIEW_LINK:
            linkKey(pressed);
            break;
        default:
            playKey(pressed);
            break;
    }

    return true;
}

/*
 * Time
 */

/*
 * One step of a game that moves by itself.
 */
static void step(void)
{
    struct gamePlay *play = &gm->play;
    const uint32_t keys = gm->held;

    play->steps++;
    switch (play->kind) {
        case GAME_BREAKOUT:
            breakout_step(&play->u.breakout,
                          way(keys, KEYS_LEFT | KEY_UP, KEYS_RIGHT | KEY_DOWN));
            break;
        case GAME_PONG:
            pong_step(&play->u.pong, way(keys, KEYS_UP, KEYS_DOWN));
            break;
        case GAME_BLOCKS:
            if (gm->heldSteps < UINT8_MAX)
                gm->heldSteps++;
            if ((gm->heldSteps >= REPEAT_AFTER)
                && ((gm->heldSteps % REPEAT_EVERY) == 0))
                blocks_move(&play->u.blocks, way(keys, KEYS_LEFT, KEYS_RIGHT));
            blocks_step(&play->u.blocks, (keys & KEYS_DOWN) != 0);
            break;
        case GAME_SNAKE:
            if (play->opponent == GAME_BY_RADIO)
                duel_step(&play->u.duel);
            else
                snake_step(&play->u.snake);
            break;
        default:
            break;
    }
    checkOver();
}

static void stepGame(const bool hidden)
{
    const long long now = getTick();

    // The other player's field does not wait for this one
    const bool waits = hidden
                    || (gm->paused && !isVersus(&gm->play, GAME_BLOCKS));
    if (waits || gm->play.over) {
        gm->stepAt = now;
        return;
    }

    uint8_t count = 0;
    while (((now - gm->stepAt) >= STEP_MS) && !gm->play.over) {
        gm->stepAt += STEP_MS;
        step();
        if (++count >= STEPS_MAX)
            gm->stepAt = now;
    }
    if ((count > 0) && isMoving(gm->play.kind))
        gm->redraw = true;
}

/*
 * The computer's side of a board game.
 */
static void computerMove(void)
{
    struct gamePlay *play = &gm->play;

    if (!isBoard(play->kind) || (play->opponent != GAME_ALONE) || play->over
        || _ui_gameOwnTurn(play))
        return;

    const uint8_t player = gamePlayer_state();
    if (player == GAME_PLAYER_IDLE) {
        const int ret = (play->kind == GAME_CHESS) ?
                            gamePlayer_chess(&play->u.chess.position,
                                             play->level, newSeed()) :
                            gamePlayer_four(&play->u.four, play->level,
                                            newSeed());
        if (ret < 0)
            finish("No memory");
    } else if (player == GAME_PLAYER_FAILED) {
        finish("No memory");
    } else if (player == GAME_PLAYER_DONE) {
        if (play->kind == GAME_CHESS) {
            const struct chessMove move = gamePlayer_takeChess();
            playChess(&move);
        } else {
            playFour(gamePlayer_takeFour());
        }
    }
}

/*
 * Rows from the other field, or its end.
 */
static bool blocksMessage(const uint8_t *data, const size_t len)
{
    struct gamePlay *play = &gm->play;

    if ((len >= ROWS_BYTES) && (data[0] == BLOCKS_CLEARED)) {
        if ((data[1] > BLOCKS_ROWS) || (data[2] >= BLOCKS_COLUMNS))
            return false;
        blocks_raise(&play->u.blocks, data[1], data[2]);
        return true;
    }

    if ((len < LOST_BYTES) || (data[0] != BLOCKS_LOST))
        return false;
    play->theirs = getLe32(data + 1);
    play->haveTheirs = true;
    if (play->over) {
        compareScores(); // Both were full before they knew
        return true;
    }
    play->score = play->u.blocks.score;
    finish("You win");
    return true;
}

/*
 * A message of the other radio's game; false if it makes no sense.
 */
static bool theirMessage(const uint8_t *data, const size_t len)
{
    struct gamePlay *play = &gm->play;

    if (play->kind == GAME_PONG)
        return pong_receive(&play->u.pong, data, len);
    if (play->kind == GAME_SNAKE)
        return duel_receive(&play->u.duel, data, len);
    if (play->kind == GAME_BLOCKS)
        return blocksMessage(data, len);

    if (play->kind == GAME_CHESS) {
        if ((len < 4) || _ui_gameOwnTurn(play)
            || (data[0] != (uint8_t)(play->u.chess.moves + 1))
            || ((data[1] & CHESS_OFF_BOARD) != 0)
            || ((data[2] & CHESS_OFF_BOARD) != 0))
            return false;
        const struct chessMove move = { data[1], data[2], data[3] };
        return playChess(&move);
    }

    if (play->kind == GAME_FOUR)
        return (len >= 2) && !_ui_gameOwnTurn(play)
            && (data[0] == (play->u.four.stones + 1)) && playFour(data[1]);

    if (len < RESULT_BYTES)
        return false;
    play->theirs = getLe32(data);
    play->haveTheirs = true;
    compareScores();
    return true;
}

static void sendBlocks(const uint32_t now)
{
    struct gamePlay *play = &gm->play;
    struct blocks *blocks = &play->u.blocks;
    uint8_t data[LOST_BYTES];

    if (gm->scoreDue) {
        data[0] = BLOCKS_LOST;
        putLe32(data + 1, play->score);
        if (gameLink_send(data, LOST_BYTES, now) == 0)
            gm->scoreDue = false;
        return;
    }
    if (play->over || (blocks->cleared == 0))
        return;

    // All cleared since the last message, more at once on a slow channel
    data[0] = BLOCKS_CLEARED;
    data[1] = (blocks->cleared > BLOCKS_ROWS) ? BLOCKS_ROWS : blocks->cleared;
    data[2] = play->steps % BLOCKS_COLUMNS;
    if (gameLink_send(data, ROWS_BYTES, now) == 0)
        blocks->cleared -= data[1];
}

static void sendDuel(const uint32_t now)
{
    struct duel *duel = &gm->play.u.duel;

    if (duel->send && (gameLink_send(duel->message, DUEL_MESSAGE, now) == 0))
        duel->send = false;
}

/*
 * What a game still has to say.
 */
static void sendDue(const uint32_t now)
{
    struct pong *pong = &gm->play.u.pong;
    uint8_t data[RESULT_BYTES];

    if ((gm->play.kind == GAME_PONG) && pong->send
        && (gameLink_send(pong->message, PONG_MESSAGE, now) == 0))
        pong->send = false;

    if (gm->play.kind == GAME_SNAKE) {
        sendDuel(now);
        return;
    }
    if (gm->play.kind == GAME_BLOCKS) {
        sendBlocks(now);
        return;
    }

    if (gm->scoreDue == false)
        return;
    putLe32(data, gm->play.score);
    if (gameLink_send(data, sizeof(data), now) == 0)
        gm->scoreDue = false;
}

/*
 * A game with another radio goes on; true if the user should look.
 */
static bool radioGame(const struct gameLinkStatus *link)
{
    uint8_t data[GAME_MESSAGE_MAX];
    size_t len;
    bool wake = false;

    const bool ready = (gm->play.kind != GAME_SNAKE)
                    || duel_ready(&gm->play.u.duel);
    if (ready && gameLink_take(data, &len)) {
        // Not at each turn of the ball or round of the snakes
        wake = (gm->play.kind != GAME_PONG) && (gm->play.kind != GAME_SNAKE);
        if (!theirMessage(data, len) && !gm->play.over) {
            gameLink_leave();
            finish("Not understood");
            return true;
        }
        checkOver();
        gm->redraw = true;
    }

    sendDue((uint32_t)getTick());

    const bool complete = gm->play.over
                       && (!isRace(&gm->play) || gm->play.haveTheirs);
    if ((link->state == GAME_SESSION_ENDED) && !complete) {
        gm->play.haveTheirs = true; // Said once
        finish((link->error == 0) ? "The other left" : "No answer");
        wake = true;
    }

    return wake;
}

/*
 * The other radio, before the game: true if the user should look.
 */
static bool linkChanged(const struct gameLinkStatus *link)
{
    if ((link->state == gm->linkState) && (link->tries == gm->linkTries)
        && (link->busy == gm->linkBusy))
        return false;

    const bool wake = (link->state != gm->linkState);
    gm->linkState = link->state;
    gm->linkTries = link->tries;
    gm->linkBusy = link->busy;
    gm->redraw = true;
    if (link->state != GAME_SESSION_PLAYING)
        return wake;

    if (link->offer.game >= GAME_KINDS) {
        gameLink_leave();
        gm->view = VIEW_MENU;
        gm->note = "Unknown game";
        return true;
    }
    startGame(link->offer.game, LEVEL_NORMAL, GAME_BY_RADIO, link->offer.seed,
              link->host);
    return true;
}

uint8_t _ui_gamesTick(const bool hidden)
{
    struct gameLinkStatus link;
    bool wake = false;

    // Also after the screen was left: the other radio is told
    gameLink_poll((uint32_t)getTick());
    if (gm == NULL)
        return GAMES_NOTHING;

    gameLink_status(&link);
    if (gm->view == VIEW_LINK) {
        wake = linkChanged(&link);
    } else if (gm->view == VIEW_PLAY) {
        stepGame(hidden);
        computerMove();
        if (gm->play.opponent == GAME_BY_RADIO)
            wake = radioGame(&link);
    }

    if (wake) {
        vp_beep(THEY_BEEP_HZ, THEY_BEEP_TICKS);
        return GAMES_WAKE;
    }
    const bool redraw = gm->redraw;
    gm->redraw = false;
    return redraw ? GAMES_REDRAW : GAMES_NOTHING;
}

/*
 * Drawing
 */

static int menuEntry(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= MENU_ROWS)
        return -1;

    if (index == ROW_JOIN)
        sniprintf(buf, max_len, "Join a radio game");
    else if (index == ROW_RADIO)
        sniprintf(buf, max_len, "Radio games: %s",
                  (state.settings.gamesRadio != 0) ? "On" : "Off");
    else
        sniprintf(buf, max_len, "%s", gameNames[index]);
    return 0;
}

int _ui_gamesHelp(void)
{
    if ((gm == NULL) || (gm->view != VIEW_MENU))
        return -ENOENT;
    if (gm->menu == ROW_RADIO)
        return _ui_helpShowSetting(NULL, "Radio games");

    char name[MAX_ENTRY_LEN];
    menuEntry(name, sizeof(name), gm->menu);
    const char *text = _ui_menuHelpText(GAMES, name);

    return (text != NULL) ? _ui_helpShowText(name, text) : -ENOENT;
}

static int startEntry(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= startCount())
        return -1;

    sniprintf(buf, max_len, "%s", startRows[index].name);
    return 0;
}

static void drawTitle(const char *title)
{
    // Why the last choice did nothing, in place of the title
    const bool note = (gm->note != NULL);
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(note ? THEME_WARNING : THEME_TEXT),
                    _ui_lineWidth(), "%s", note ? gm->note : title);
}

static void line(const uint8_t number, const char *text)
{
    const point_t pos = { layout.line1_pos.x,
                          layout.line1_pos.y + (number * layout.menu_h) };
    _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", text);
}

static void drawLink(void)
{
    struct gameLinkStatus link;
    char text[32];

    gameLink_status(&link);
    const char *game = (link.offer.game < GAME_KINDS) ?
                           gameNames[link.offer.game] :
                           "Unknown game";
    drawTitle("Radio game");
    switch (link.state) {
        case GAME_SESSION_INVITING:
            line(0, game);
            line(1, link.busy ? "Channel busy" : "Calling others here");
            sniprintf(text, sizeof(text), "%u of %u", link.tries, GAME_INVITES);
            line(2, text);
            break;
        case GAME_SESSION_LISTENING:
            line(0, "Waiting for a call");
            line(1, "on this channel");
            break;
        case GAME_SESSION_OFFERED:
            line(0, game);
            sniprintf(text, sizeof(text), "from %s", link.peer);
            line(1, text);
            line(3, "Enter: join (TX)");
            break;
        case GAME_SESSION_JOINING:
            line(0, game);
            line(1, link.busy ? "Channel busy" : "Answering");
            line(2, link.peer);
            break;
        default:
            line(1, "No answer");
            break;
    }
}

/*
 * The box over a field at the end or in a pause.
 */
static void drawBox(void)
{
    const struct gamePlay *play = &gm->play;
    const int16_t top = (CONFIG_SCREEN_HEIGHT - BOX_HEIGHT) / 2;
    const point_t start = { 10, top };
    const uint16_t width = CONFIG_SCREEN_WIDTH - 20;
    const color_t color = theme_color(THEME_TEXT);
    const bool race = play->over && play->haveTheirs
                   && (isRace(play) || isVersus(play, GAME_BLOCKS));
    point_t pos = { 0, top + 13 };

    gfx_drawRect(start, width, BOX_HEIGHT, theme_color(THEME_BACKGROUND), true);
    gfx_drawRect(start, width, BOX_HEIGHT, color, false);
    gfx_print(pos, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, theme_color(THEME_ACCENT),
              "%s",
              play->over                  ? gm->result :
              isVersus(play, GAME_BLOCKS) ? "The game goes on" :
                                            "Paused");
    pos.y += 13;
    if (race)
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color,
                  "You %lu, they %lu", (unsigned long)play->score,
                  (unsigned long)play->theirs);
    else if (!play->over || (play->opponent != GAME_BY_RADIO))
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color, "%s",
                  play->over ? "Enter: again" : "Enter: go on");
    pos.y += 12;
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color, "Esc: leave");
}

void _ui_drawGames(void)
{
    gfx_clearScreen();
    if (gm == NULL)
        return;

    switch (gm->view) {
        case VIEW_MENU:
            drawTitle("Games");
            _ui_drawMenuList(gm->menu, menuEntry);
            break;
        case VIEW_START:
            drawTitle(gameNames[gm->menu]);
            _ui_drawMenuList(gm->start, startEntry);
            break;
        case VIEW_LINK:
            drawLink();
            break;
        default:
            _ui_gameDraw(&gm->play);
            if (gm->play.over || gm->paused)
                drawBox();
            break;
    }
}

#endif // CONFIG_GAMES
