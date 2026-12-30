/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_player.h"
#include "core/memory_profiling.h"
#include "core/threads.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define STACK_SIZE 4096
#define CHESS_DEPTH 1 ///< At level 0, one more with each level.
#define FOUR_DEPTH 2  ///< ... and two more.

/**
 * A task, on the heap: the thread frees it.
 */
struct task {
    volatile bool stop; ///< Set by the UI thread, read while it thinks.
    bool isChess;
    uint8_t depth;
    uint32_t seed;
    union {
        struct chessPosition chess;
        struct four four;
    } game;
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct task *current; ///< Under the mutex: whose move counts.
static uint8_t playerState;  ///< Under the mutex.
static struct chessMove chessMove;
static uint8_t fourColumn;

static void finish(const struct task *task, const int ret,
                   const struct chessMove *move)
{
    pthread_mutex_lock(&mutex);
    if (current == task) {
        current = NULL;
        playerState = (ret < 0) ? GAME_PLAYER_FAILED : GAME_PLAYER_DONE;
        if (task->isChess)
            chessMove = *move;
        else
            fourColumn = ret;
    }
    pthread_mutex_unlock(&mutex);
}

static void *think(void *arg)
{
    struct task *task = arg;
    struct chessMove move = { 0, 0, 0 };
    int ret;

    memprof_registerThread("game");
    if (task->isChess)
        ret = chess_think(&task->game.chess, task->depth, task->seed,
                          &task->stop, &move);
    else
        ret = four_think(&task->game.four, task->depth, task->seed,
                         &task->stop);

    finish(task, ret, &move);
    free(task);
    memprof_finishThread();
    return NULL;
}

static int startThread(struct task *task)
{
    pthread_attr_t attr;
    pthread_t thread;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK_SIZE);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
#ifdef _MIOSIX
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_LOW;
    pthread_attr_setschedparam(&attr, &param);
#endif
    const int ret = pthread_create(&thread, &attr, think, task);
    pthread_attr_destroy(&attr);

    return (ret == 0) ? 0 : -ENOMEM;
}

static int start(struct task *task)
{
    int ret = -EBUSY;

    pthread_mutex_lock(&mutex);
    if (current == NULL) {
        current = task;
        playerState = GAME_PLAYER_THINKING;
        ret = startThread(task);
        if (ret < 0) {
            current = NULL;
            playerState = GAME_PLAYER_FAILED;
        }
    }
    pthread_mutex_unlock(&mutex);

    if (ret < 0)
        free(task);
    return ret;
}

int gamePlayer_chess(const struct chessPosition *position, const uint8_t level,
                     const uint32_t seed)
{
    struct task *task = calloc(1, sizeof(*task));

    if (task == NULL)
        return -ENOMEM;

    task->isChess = true;
    task->depth = CHESS_DEPTH + level;
    task->seed = seed;
    task->game.chess = *position;
    return start(task);
}

int gamePlayer_four(const struct four *game, const uint8_t level,
                    const uint32_t seed)
{
    struct task *task = calloc(1, sizeof(*task));

    if (task == NULL)
        return -ENOMEM;

    task->depth = FOUR_DEPTH + (2 * level);
    task->seed = seed;
    task->game.four = *game;
    return start(task);
}

uint8_t gamePlayer_state(void)
{
    pthread_mutex_lock(&mutex);
    const uint8_t ret = playerState;
    pthread_mutex_unlock(&mutex);

    return ret;
}

struct chessMove gamePlayer_takeChess(void)
{
    pthread_mutex_lock(&mutex);
    const struct chessMove move = chessMove;
    playerState = GAME_PLAYER_IDLE;
    pthread_mutex_unlock(&mutex);

    return move;
}

uint8_t gamePlayer_takeFour(void)
{
    pthread_mutex_lock(&mutex);
    const uint8_t column = fourColumn;
    playerState = GAME_PLAYER_IDLE;
    pthread_mutex_unlock(&mutex);

    return column;
}

void gamePlayer_stop(void)
{
    pthread_mutex_lock(&mutex);
    if (current != NULL)
        current->stop = true; // The thread frees it
    current = NULL;
    playerState = GAME_PLAYER_IDLE;
    pthread_mutex_unlock(&mutex);
}
