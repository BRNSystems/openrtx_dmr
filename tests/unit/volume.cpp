/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <set>

#include "core/volume.h"

/*
 * Gain in half dB, both parts together.
 */
static int total(const struct volumeGain &gain)
{
    return (gain.dac * 3) + (gain.line * 4);
}

static settings_t with(const uint8_t range, const uint8_t fine)
{
    settings_t s = default_settings;

    s.volumeRange = range;
    s.volumeFine = fine;
    return s;
}

TEST_CASE("As delivered the gains are those of before", "[volume]")
{
    for (int v = 0; v <= 255; v++) {
        const struct volumeGain gain = volume_gain(&default_settings, v);

        REQUIRE(gain.dac == (v / 4) - 32 + ((v < 4) ? 1 : 0));
        REQUIRE(gain.line == 0);
    }
}

TEST_CASE("A louder volume is never quieter", "[volume]")
{
    for (int range = 0; range < VOLUME_RANGES; range++) {
        for (int fine = 0; fine <= 1; fine++) {
            const settings_t s = with(range, fine);
            int last = -1000;

            for (int v = VOLUME_OFF_BELOW; v <= 255; v++) {
                const struct volumeGain gain = volume_gain(&s, v);

                REQUIRE(gain.line <= 2);
                REQUIRE(gain.dac > VOLUME_DAC_OFF);
                REQUIRE(gain.dac <= VOLUME_DAC_MAX);
                REQUIRE(total(gain) >= last);
                last = total(gain);
            }
            REQUIRE(last == VOLUME_DAC_MAX * 3);
        }
    }
}

TEST_CASE("The fine steps are half a dB", "[volume]")
{
    static const int levels[VOLUME_RANGES] = { 181, 121, 91, 61 };

    for (int range = 0; range < VOLUME_RANGES; range++) {
        const settings_t s = with(range, 1);
        std::set<int> made;

        for (int v = VOLUME_OFF_BELOW; v <= 255; v++)
            made.insert(total(volume_gain(&s, v)));

        REQUIRE((int)made.size() == levels[range]);

        // Near the lowest gain of the DAC three steps cannot be made
        const int missing = (range == VOLUME_RANGE_FULL) ? 3 : 0;
        REQUIRE(*made.rbegin() - *made.begin() == levels[range] - 1 + missing);
    }
}

TEST_CASE("The range is what the setting says", "[volume]")
{
    static const int db[VOLUME_RANGES] = { 91, 60, 45, 30 };

    for (int range = VOLUME_RANGE_60; range < VOLUME_RANGES; range++) {
        const settings_t s = with(range, 0);
        const int low = total(volume_gain(&s, VOLUME_OFF_BELOW));

        REQUIRE(total(volume_gain(&s, 255)) - low == 2 * db[range]);
        REQUIRE(volume_gain(&s, VOLUME_OFF_BELOW - 1).dac == VOLUME_DAC_OFF);
    }
}

TEST_CASE("The noise of the knob changes nothing", "[volume]")
{
    REQUIRE_FALSE(volume_moved(100, 100));
    REQUIRE_FALSE(volume_moved(100, 101));
    REQUIRE_FALSE(volume_moved(100, 99));
    REQUIRE(volume_moved(100, 102));
    REQUIRE(volume_moved(100, 98));
    REQUIRE(volume_moved(1, 0));
    REQUIRE(volume_moved(254, 255));
}
