/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_pong.h"
#include "core/game_random.h"
#include "core/utils.h"
#include <string.h>

#define PLAYER_STEP 56   ///< Units a step.
#define COMPUTER_STEP 20 ///< ... of the computer at level 0.
#define COMPUTER_LEVEL 10
#define SPEED_START 32
#define SPEED_MORE 2        ///< Faster with each hit.
#define SPEED_MAX 80
#define SPEED_ACROSS_MAX 56 ///< Up or down, at the end of a paddle.
#define SERVE_STEPS 40
#define RADIUS (PONG_BALL * PONG_ONE)
#define PADDLE (PONG_PADDLE_HEIGHT * PONG_ONE)
#define BOTTOM (PONG_HEIGHT * PONG_ONE)

/*
 * The ball in the middle, to fly to a side.
 */
static void serve(struct pong *game, const uint8_t side)
{
    game->x = (PONG_WIDTH / 2) * PONG_ONE;
    game->y = BOTTOM / 2;
    game->vx = (side == PONG_PLAYER) ? -SPEED_START : SPEED_START;
    game->vy = (int16_t)game_random(&game->random, SPEED_START)
             - (SPEED_START / 2);
    game->wait = SERVE_STEPS;
}

void pong_init(struct pong *game, const uint8_t level, const uint32_t seed)
{
    memset(game, 0, sizeof(*game));
    game->random = seed;
    game->level = level;
    game->paddle[PONG_PLAYER] = (BOTTOM - PADDLE) / 2;
    game->paddle[PONG_COMPUTER] = (BOTTOM - PADDLE) / 2;
    serve(game, PONG_PLAYER);
}

static void movePaddle(struct pong *game, const uint8_t side, const int16_t way)
{
    int16_t y = game->paddle[side] + way;

    if (y < 0)
        y = 0;
    if (y > (BOTTOM - PADDLE))
        y = BOTTOM - PADDLE;
    game->paddle[side] = y;
}

/*
 * The computer follows a ball that comes.
 */
static void moveComputer(struct pong *game)
{
    const int16_t step = COMPUTER_STEP + (game->level * COMPUTER_LEVEL);
    int16_t way = game->y - game->paddle[PONG_COMPUTER] - (PADDLE / 2);

    if (game->vx < 0)
        return;
    if (way > step)
        way = step;
    if (way < -step)
        way = -step;
    movePaddle(game, PONG_COMPUTER, way);
}

/*
 * The ball goes to the other radio. Message: points of the sender, of the
 * receiver, then the ball as it leaves the sender: its height in two bytes,
 * speed across and up or down, and whether it is served from the middle.
 */
static void sendBall(struct pong *game)
{
    uint8_t *data = game->message;

    data[0] = game->points[PONG_PLAYER];
    data[1] = game->points[PONG_COMPUTER];
    putLe16(data + 2, game->y);
    data[4] = game->vx;
    data[5] = game->vy;
    data[6] = game->wait > 0;
    game->remote = PONG_GOING;
    game->send = true;
}

/*
 * Send the ball back if the paddle of a side is there.
 */
static void hitPaddle(struct pong *game, const uint8_t side)
{
    const int16_t middle = game->paddle[side] + (PADDLE / 2);
    const int16_t off = game->y - middle;
    const int16_t reach = (PADDLE / 2) + RADIUS;

    if ((off < -reach) || (off > reach))
        return;

    int16_t speed = (game->vx < 0) ? -game->vx : game->vx;
    if (speed < SPEED_MAX)
        speed += SPEED_MORE;
    game->vx = (side == PONG_PLAYER) ? speed : -speed;
    game->vy = (off * SPEED_ACROSS_MAX) / reach;
    if (game->remote != PONG_LOCAL)
        sendBall(game);
}

static void moveBall(struct pong *game)
{
    const int16_t left = ((PONG_LEFT_X + PONG_PADDLE_WIDTH) * PONG_ONE)
                       + RADIUS;
    const int16_t right = (PONG_RIGHT_X * PONG_ONE) - RADIUS;
    const int16_t before = game->x;

    game->x += game->vx;
    game->y += game->vy;

    if (game->y < RADIUS) {
        game->y = RADIUS;
        game->vy = -game->vy;
    }
    if (game->y > (BOTTOM - RADIUS)) {
        game->y = BOTTOM - RADIUS;
        game->vy = -game->vy;
    }

    // The other radio tells what becomes of the ball there
    if ((game->remote == PONG_GOING) && (game->x > right)) {
        game->x = right;
        game->y -= game->vy;
        return;
    }

    if ((before >= left) && (game->x < left))
        hitPaddle(game, PONG_PLAYER);
    else if ((before <= right) && (game->x > right))
        hitPaddle(game, PONG_COMPUTER);
}

void pong_initRemote(struct pong *game, const bool serves, const uint32_t seed)
{
    pong_init(game, 0, seed);
    game->remote = serves ? PONG_GOING : PONG_COMING;
    if (serves) {
        serve(game, PONG_COMPUTER);
        sendBall(game);
    } else {
        // Until the first message
        game->vx = 0;
        game->vy = 0;
    }
}

bool pong_receive(struct pong *game, const uint8_t *data, const size_t len)
{
    if ((len < PONG_MESSAGE) || (game->remote != PONG_GOING && game->vx != 0))
        return false;

    const int16_t y = getLe16(data + 2);
    if ((data[0] > PONG_POINTS) || (data[1] > PONG_POINTS) || (y < 0)
        || (y > BOTTOM) || (data[4] < SPEED_MORE)
        || (data[4] > (SPEED_MAX + SPEED_MORE)))
        return false;

    // Mirrored: the sender is on the right here
    game->points[PONG_COMPUTER] = data[0];
    game->points[PONG_PLAYER] = data[1];
    game->over = (data[0] >= PONG_POINTS) || (data[1] >= PONG_POINTS);
    game->y = y;
    game->vx = -(int16_t)data[4];
    game->vy = (int8_t)data[5];
    game->wait = (data[6] != 0) ? SERVE_STEPS : 0;
    game->x = (data[6] != 0) ? ((PONG_WIDTH / 2) * PONG_ONE) :
                               ((PONG_RIGHT_X * PONG_ONE) - RADIUS);
    game->paddle[PONG_COMPUTER] = 0;
    movePaddle(game, PONG_COMPUTER, y - (PADDLE / 2));
    game->remote = PONG_COMING;
    return true;
}

void pong_step(struct pong *game, const int8_t direction)
{
    if (game->over)
        return;

    movePaddle(game, PONG_PLAYER, direction * PLAYER_STEP);
    if (game->remote == PONG_LOCAL)
        moveComputer(game);

    if (game->wait > 0) {
        game->wait--;
        return;
    }

    moveBall(game);
    if ((game->x >= 0) && (game->x <= (PONG_WIDTH * PONG_ONE)))
        return;

    const uint8_t winner = (game->x < 0) ? PONG_COMPUTER : PONG_PLAYER;
    game->points[winner]++;
    game->over = (game->points[winner] >= PONG_POINTS);
    if (game->remote == PONG_LOCAL) {
        serve(game, 1 - winner);
        return;
    }

    // Only missed here: served to the other, who gets the point with it
    serve(game, PONG_COMPUTER);
    sendBall(game);
}
