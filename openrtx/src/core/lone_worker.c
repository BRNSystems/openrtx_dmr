/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/lone_worker.h"

#define MS_PER_S 1000U

static const uint16_t times[LONE_TIME_NUM] = {
    [LONE_TIME_OFF] = 0,       [LONE_TIME_5M] = 5 * 60,
    [LONE_TIME_10M] = 10 * 60, [LONE_TIME_15M] = 15 * 60,
    [LONE_TIME_30M] = 30 * 60, [LONE_TIME_45M] = 45 * 60,
    [LONE_TIME_1H] = 60 * 60,  [LONE_TIME_2H] = 120 * 60,
};

static const uint16_t answers[LONE_ANSWER_NUM] = {
    [LONE_ANSWER_30S] = 30,
    [LONE_ANSWER_1M] = 60,
    [LONE_ANSWER_2M] = 120,
    [LONE_ANSWER_5M] = 300,
};

/*
 * When a phase ends, ms after the last sign of life.
 */
static uint32_t endOf(const uint8_t phase, const uint8_t time,
                      const uint8_t answer)
{
    uint32_t end = times[time % LONE_TIME_NUM];

    if (phase >= LONE_ASK)
        end += answers[answer % LONE_ANSWER_NUM];
    if (phase >= LONE_COUNT)
        end += LONE_COUNTDOWN_S;

    return end * MS_PER_S;
}

uint8_t loneWorker_update(struct loneWorker *w, const uint8_t time,
                          const uint8_t answer, const uint32_t now)
{
    if ((time == LONE_TIME_OFF) || (time >= LONE_TIME_NUM)) {
        w->phase = LONE_OFF;
        return w->phase;
    }

    if (w->phase == LONE_OFF)
        loneWorker_alive(w, now);

    // One phase after the other, also when the time was made shorter
    if ((w->phase < LONE_ALARM)
        && ((now - w->aliveAt) >= endOf(w->phase, time, answer))) {
        w->phase++;
        w->aliveAt = now - endOf(w->phase - 1U, time, answer);
    }

    return w->phase;
}

void loneWorker_alive(struct loneWorker *w, const uint32_t now)
{
    w->aliveAt = now;
    w->phase = LONE_WAIT;
}

uint32_t loneWorker_left(const struct loneWorker *w, const uint8_t time,
                         const uint8_t answer, const uint32_t now)
{
    if ((w->phase == LONE_OFF) || (w->phase >= LONE_ALARM))
        return 0;

    const uint32_t end = endOf(w->phase, time, answer);
    const uint32_t gone = now - w->aliveAt;

    return (gone >= end) ? 0 : ((end - gone + MS_PER_S - 1U) / MS_PER_S);
}
