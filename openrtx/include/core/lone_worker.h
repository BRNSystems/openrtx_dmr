/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LONE_WORKER_H
#define LONE_WORKER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Timer for somebody who works alone (docs/specs/lone-worker.md): without a
 * key press for a time it asks for one, then counts down, then raises the
 * alarm. When, without the radio: what each phase does is up to the caller.
 */

#define LONE_COUNTDOWN_S 30 ///< Of the last phase before the alarm.

/**
 * Setting lone_time: from the last key press to the question.
 */
enum loneTime {
    LONE_TIME_OFF = 0, ///< No timer.
    LONE_TIME_5M,      ///< 5 minutes.
    LONE_TIME_10M,     ///< 10 minutes.
    LONE_TIME_15M,     ///< 15 minutes.
    LONE_TIME_30M,     ///< 30 minutes.
    LONE_TIME_45M,     ///< 45 minutes.
    LONE_TIME_1H,      ///< An hour.
    LONE_TIME_2H,      ///< Two hours.
    LONE_TIME_NUM,     ///< Number of choices, not a choice.
};

/**
 * Setting lone_answer: from the question to the countdown.
 */
enum loneAnswer {
    LONE_ANSWER_30S = 0, ///< Half a minute.
    LONE_ANSWER_1M,      ///< A minute.
    LONE_ANSWER_2M,      ///< Two minutes.
    LONE_ANSWER_5M,      ///< Five minutes.
    LONE_ANSWER_NUM,     ///< Number of choices, not a choice.
};

/**
 * Setting lone_alarm: what the alarm sends.
 */
enum loneAlarm {
    LONE_ALARM_SOUND = 0, ///< Nothing, only the siren.
    LONE_ALARM_DMR,       ///< The DMR emergency alarm.
    LONE_ALARM_APRS,      ///< The SOS beacon of APRS.
    LONE_ALARM_NUM,       ///< Number of choices, not a choice.
};

/**
 * Phases, in their order.
 */
enum lonePhase {
    LONE_OFF = 0, ///< The timer is off.
    LONE_WAIT,    ///< A key was pressed not long ago.
    LONE_ASK,     ///< A key press is asked for.
    LONE_COUNT,   ///< The countdown to the alarm.
    LONE_ALARM,   ///< The alarm, until loneWorker_alive().
};

/**
 * State, all zero at first.
 */
struct loneWorker {
    uint32_t aliveAt; ///< Tick of the last sign of life, ms.
    uint8_t phase;    ///< enum lonePhase.
};

/**
 * Follow the time.
 *
 * @param w: the state.
 * @param time: enum loneTime; one that is no choice is off.
 * @param answer: enum loneAnswer.
 * @param now: tick, ms.
 * @return enum lonePhase.
 */
uint8_t loneWorker_update(struct loneWorker *w, const uint8_t time,
                          const uint8_t answer, const uint32_t now);

/**
 * A sign of life: the time begins again.
 *
 * @param w: the state.
 * @param now: tick, ms.
 */
void loneWorker_alive(struct loneWorker *w, const uint32_t now);

/**
 * @param w: the state.
 * @param time: enum loneTime.
 * @param answer: enum loneAnswer.
 * @param now: tick, ms.
 * @return the seconds until the next phase, begun ones whole; 0 where there
 * is none.
 */
uint32_t loneWorker_left(const struct loneWorker *w, const uint8_t time,
                         const uint8_t answer, const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // LONE_WORKER_H
