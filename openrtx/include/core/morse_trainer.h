/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MORSE_TRAINER_H
#define MORSE_TRAINER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Exercises to copy Morse code by ear, docs/specs/morse-trainer.md: which
 * character comes next, what the keypad types, and the score. The sound and
 * the screen are in ui_morse.c.
 */

#define MORSE_LESSONS 35U ///< Lesson n has the first n + 1 characters.

/**
 * An exercise.
 */
struct morseTrainer {
    uint32_t random; ///< State of the random numbers, never 0.
    uint16_t asked;  ///< Characters answered.
    uint16_t right;  ///< Of these, the right ones.
    uint8_t lesson;  ///< 1 to MORSE_LESSONS.
    char letter;     ///< To be copied.
    char typed;      ///< Typed so far, 0 for nothing.
    char missed;     ///< Got wrong last, asked again soon, 0 for none.
};

/**
 * Speeds of the exercises, setting cw_train_speed: a dot is a whole number
 * of 25 ms ticks of the UI thread.
 */
enum morseSpeed {
    MORSE_SPEED_8 = 0, ///< 8 words per minute.
    MORSE_SPEED_12,    ///< 12 words per minute.
    MORSE_SPEED_16,    ///< 16 words per minute.
    MORSE_SPEED_24,    ///< 24 words per minute.
    MORSE_SPEED_NUM,   ///< Number of speeds, not a speed.
};

/**
 * @param speed: enum morseSpeed.
 * @return words per minute.
 */
uint8_t morseTrainer_wpm(const uint8_t speed);

/**
 * The characters of a lesson, in the order they are learned.
 *
 * @param lesson: 1 to MORSE_LESSONS.
 * @param count: set to their number.
 * @return the characters, not terminated after count.
 */
const char *morseTrainer_letters(const uint8_t lesson, size_t *count);

/**
 * Start an exercise with its first character.
 *
 * @param mt: the exercise.
 * @param lesson: 1 to MORSE_LESSONS, others are limited to that.
 * @param seed: anything that differs, as the tick.
 */
void morseTrainer_begin(struct morseTrainer *mt, const uint8_t lesson,
                        const uint32_t seed);

/**
 * Take the next character.
 *
 * @param mt: the exercise.
 */
void morseTrainer_next(struct morseTrainer *mt);

/**
 * A digit key: it types the characters of the lesson written on it, the
 * next one at each press.
 *
 * @param mt: the exercise.
 * @param digit: 0 to 9.
 */
void morseTrainer_key(struct morseTrainer *mt, const uint8_t digit);

/**
 * Compare what was typed and count it. Nothing typed is wrong.
 *
 * @param mt: the exercise.
 * @return true if it was right.
 */
bool morseTrainer_answer(struct morseTrainer *mt);

#ifdef __cplusplus
}
#endif

#endif // MORSE_TRAINER_H
