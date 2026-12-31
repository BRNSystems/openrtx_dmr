/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <set>
#include <string>

#include "core/morse_trainer.h"
#include "protocols/data/cw.h"

static std::string letters(const uint8_t lesson)
{
    size_t count = 0;
    const char *text = morseTrainer_letters(lesson, &count);

    return std::string(text, count);
}

TEST_CASE("Lessons of the Morse trainer", "[morse]")
{
    REQUIRE(letters(1) == "KM");
    REQUIRE(letters(4) == "KMRSU");

    // The last one has every letter and digit once
    const std::string all = letters(MORSE_LESSONS);
    REQUIRE(all.size() == 36);
    REQUIRE(std::set<char>(all.begin(), all.end()).size() == 36);
}

TEST_CASE("Every element is a whole number of ticks", "[morse]")
{
    static constexpr uint32_t TICK_US = 25000;
    struct ook_pulse pulse[12];
    size_t count = 0;

    for (uint8_t speed = 0; speed < MORSE_SPEED_NUM; speed++) {
        for (const char letter : letters(MORSE_LESSONS)) {
            REQUIRE(cw_encode(&letter, 1, morseTrainer_wpm(speed), pulse, 12,
                              &count));
            for (size_t i = 0; i < count; i++)
                REQUIRE(pulse[i].duration_us % TICK_US == 0);
        }
    }
}

TEST_CASE("Characters asked", "[morse]")
{
    struct morseTrainer trainer;
    std::set<char> asked;

    morseTrainer_begin(&trainer, 5, 12345);
    for (int i = 0; i < 500; i++) {
        asked.insert(trainer.letter);
        morseTrainer_next(&trainer);
    }
    const std::string lesson = letters(5);
    REQUIRE(asked == std::set<char>(lesson.begin(), lesson.end()));

    // Lessons that do not exist, a seed that would stop the generator
    morseTrainer_begin(&trainer, 0, 0);
    REQUIRE(trainer.lesson == 1);
    morseTrainer_begin(&trainer, 99, 0);
    REQUIRE(trainer.lesson == MORSE_LESSONS);
    REQUIRE(trainer.random != 0);
}

TEST_CASE("Answers of the keypad", "[morse]")
{
    struct morseTrainer trainer;
    const auto type = [&](const uint8_t digit) {
        morseTrainer_key(&trainer, digit);
        return trainer.typed;
    };

    // K M R S U: only these are on the keys
    morseTrainer_begin(&trainer, 4, 7);
    REQUIRE(type(1) == '\0');
    REQUIRE(type(7) == 'R');
    REQUIRE(type(7) == 'S');
    REQUIRE(type(7) == 'R');
    REQUIRE(type(8) == 'U');
    REQUIRE(type(2) == 'U');

    trainer.letter = 'R';
    REQUIRE_FALSE(morseTrainer_answer(&trainer));
    REQUIRE(trainer.missed == 'R');
    trainer.typed = 'R';
    REQUIRE(morseTrainer_answer(&trainer));
    REQUIRE(trainer.asked == 2);
    REQUIRE(trainer.right == 1);

    // The one got wrong comes again
    bool again = false;
    for (int i = 0; (i < 100) && !again; i++) {
        morseTrainer_next(&trainer);
        again = trainer.missed == '\0';
    }
    REQUIRE(again);
    REQUIRE(trainer.letter == 'R');

    morseTrainer_begin(&trainer, MORSE_LESSONS, 7);
    REQUIRE(type(2) == 'A');
    REQUIRE(type(2) == 'B');
    REQUIRE(type(2) == 'C');
    REQUIRE(type(2) == '2');
    REQUIRE(type(0) == '0');
}
