/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/morse_trainer.h"
#include <string.h>

/*
 * The order of the Koch method as commonly published, without the
 * punctuation, which the keypad does not have.
 */
static const char LETTERS[] = "KMRSUAPTLOWINJEF0YVG5Q9ZH38B427C1D6X";

/// One in so many characters is the one got wrong last.
#define REPEAT_ONE_IN 3U
#define SEED_DEFAULT 1U ///< The generator must not start with 0.

uint8_t morseTrainer_wpm(const uint8_t speed)
{
    static const uint8_t WPM[MORSE_SPEED_NUM] = { 8, 12, 16, 24 };

    return WPM[(speed < MORSE_SPEED_NUM) ? speed : MORSE_SPEED_12];
}

const char *morseTrainer_letters(const uint8_t lesson, size_t *count)
{
    *count = lesson + 1U;
    return LETTERS;
}

/*
 * A random number below a limit: xorshift32 (G. Marsaglia, 2003).
 */
static uint32_t randomBelow(struct morseTrainer *mt, const uint32_t limit)
{
    mt->random ^= mt->random << 13;
    mt->random ^= mt->random >> 17;
    mt->random ^= mt->random << 5;
    return mt->random % limit;
}

void morseTrainer_begin(struct morseTrainer *mt, const uint8_t lesson,
                        const uint32_t seed)
{
    memset(mt, 0, sizeof(*mt));
    mt->random = (seed == 0) ? SEED_DEFAULT : seed;
    mt->lesson = lesson;
    if (lesson < 1U)
        mt->lesson = 1U;
    if (lesson > MORSE_LESSONS)
        mt->lesson = MORSE_LESSONS;
    morseTrainer_next(mt);
}

void morseTrainer_next(struct morseTrainer *mt)
{
    size_t count;
    const char *letters = morseTrainer_letters(mt->lesson, &count);

    mt->typed = '\0';
    if ((mt->missed != '\0') && (randomBelow(mt, REPEAT_ONE_IN) == 0)) {
        mt->letter = mt->missed;
        mt->missed = '\0';
        return;
    }

    mt->letter = letters[randomBelow(mt, (uint32_t)count)];
}

void morseTrainer_key(struct morseTrainer *mt, const uint8_t digit)
{
    static const char *const KEYS[] = {
        "0",    "1",    "ABC2",  "DEF3", "GHI4",
        "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9",
    };
    const char *key = KEYS[digit];
    const size_t onKey = strlen(key);
    size_t count;
    const char *letters = morseTrainer_letters(mt->lesson, &count);
    const char *now = (mt->typed == '\0') ? NULL : strchr(key, mt->typed);
    size_t pos = (now == NULL) ? (onKey - 1U) : (size_t)(now - key);

    for (size_t i = 0; i < onKey; i++) {
        pos = (pos + 1U) % onKey;
        if (memchr(letters, key[pos], count) != NULL) {
            mt->typed = key[pos];
            return;
        }
    }
}

bool morseTrainer_answer(struct morseTrainer *mt)
{
    const bool right = mt->typed == mt->letter;

    mt->asked++;
    if (right)
        mt->right++;
    else
        mt->missed = mt->letter;

    return right;
}
