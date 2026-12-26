/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/cps.h"
#include "core/dcs.h"
#include "core/tone_search.h"

static constexpr uint32_t TICK_MS = 30;

/*
 * Run the search with a carrier carrying the tone of index tone, or no
 * tone with tone negative, until it finds one or the time runs out.
 */
static uint32_t run(struct toneSearch *ts, const int tone, uint32_t now,
                    const uint32_t untilMs)
{
    for (; now < untilMs; now += TICK_MS) {
        const bool detected = (tone >= 0) && (ts->index == tone);
        toneSearch_update(ts, true, detected, now);
        if (ts->state != TONE_SEARCH_RUNNING)
            break;
    }

    return now;
}

TEST_CASE("CTCSS tone search", "[tone_search]")
{
    struct toneSearch ts;
    toneSearch_start(&ts, 0, TONE_SEARCH_CTCSS);

    SECTION("Steps through the table and stops on the tone")
    {
        const uint32_t sweep = CTCSS_FREQ_NUM
                             * (TONE_SEARCH_DWELL_MS + TICK_MS);
        run(&ts, CTCSS_123_0, 0, sweep);
        REQUIRE(ts.state == TONE_SEARCH_FOUND);
        REQUIRE(ts.index == CTCSS_123_0);
    }

    SECTION("Wraps around without a tone")
    {
        const uint32_t sweep = CTCSS_FREQ_NUM
                             * (TONE_SEARCH_DWELL_MS + TICK_MS);
        uint32_t now = run(&ts, -1, 0, sweep);
        REQUIRE(ts.state == TONE_SEARCH_RUNNING);
        run(&ts, 2, now, 2 * sweep);
        REQUIRE(ts.state == TONE_SEARCH_FOUND);
        REQUIRE(ts.index == 2);
    }

    SECTION("Tells when to arm a new tone")
    {
        REQUIRE_FALSE(toneSearch_update(&ts, true, false, 0));
        REQUIRE(toneSearch_update(&ts, true, false, TONE_SEARCH_DWELL_MS));
        REQUIRE(ts.index == 1);
    }

    SECTION("Detections while the detector settles do not count")
    {
        for (uint32_t t = 0; t < TONE_SEARCH_SETTLE_MS; t += 10)
            toneSearch_update(&ts, true, true, t);
        REQUIRE(ts.state == TONE_SEARCH_RUNNING);
    }

    SECTION("Waits on its tone without a carrier")
    {
        for (uint32_t t = 0; t < 10 * TONE_SEARCH_DWELL_MS; t += TICK_MS)
            REQUIRE_FALSE(toneSearch_update(&ts, false, false, t));
        REQUIRE(ts.index == 0);
    }

    SECTION("Stopped, it does nothing")
    {
        toneSearch_stop(&ts);
        REQUIRE_FALSE(toneSearch_update(&ts, true, false, 100000));
        REQUIRE(ts.state == TONE_SEARCH_IDLE);
    }
}

TEST_CASE("DCS code search", "[tone_search]")
{
    struct toneSearch ts;
    uint8_t type, tone;

    SECTION("Probe index: CTCSS tones, then each code normal and inverted")
    {
        toneSearch_probe(CTCSS_123_0, &type, &tone);
        REQUIRE(type == TONE_CTCSS);
        REQUIRE(tone == CTCSS_123_0);
        toneSearch_probe(CTCSS_FREQ_NUM, &type, &tone);
        REQUIRE(type == TONE_DCS);
        REQUIRE(tone == 0);
        toneSearch_probe(CTCSS_FREQ_NUM + 2 * 5 + 1, &type, &tone);
        REQUIRE(type == TONE_DCS_INV);
        REQUIRE(tone == 5);
    }

    SECTION("DCS only starts at the first code and finds an inverted one")
    {
        toneSearch_start(&ts, 0, TONE_SEARCH_DCS);
        REQUIRE(ts.index == CTCSS_FREQ_NUM);
        const int probe = CTCSS_FREQ_NUM + 2 * 7 + 1;
        const uint32_t sweep = 2 * DCS_CODE_NUM
                             * (TONE_SEARCH_DCS_DWELL_MS + TICK_MS);
        run(&ts, probe, 0, sweep);
        REQUIRE(ts.state == TONE_SEARCH_FOUND);
        REQUIRE(ts.index == probe);
    }

    SECTION("A DCS code gets the longer dwell")
    {
        toneSearch_start(&ts, 0, TONE_SEARCH_DCS);
        REQUIRE_FALSE(
            toneSearch_update(&ts, true, false, TONE_SEARCH_DWELL_MS));
        REQUIRE(toneSearch_update(&ts, true, false, TONE_SEARCH_DCS_DWELL_MS));
    }

    SECTION("Everything: CTCSS first, then DCS, then round again")
    {
        toneSearch_start(&ts, 0, TONE_SEARCH_ALL);
        REQUIRE(ts.index == 0);
        const uint32_t ctcss = CTCSS_FREQ_NUM
                             * (TONE_SEARCH_DWELL_MS + TICK_MS);
        const uint32_t dcs = 2 * DCS_CODE_NUM
                           * (TONE_SEARCH_DCS_DWELL_MS + TICK_MS);
        const uint32_t sweep = ctcss + dcs;
        uint32_t now = run(&ts, -1, 0, sweep);
        REQUIRE(ts.state == TONE_SEARCH_RUNNING);
        run(&ts, 3, now, 2 * sweep);
        REQUIRE(ts.state == TONE_SEARCH_FOUND);
        REQUIRE(ts.index == 3);
    }

    SECTION("CTCSS only wraps before the codes")
    {
        toneSearch_start(&ts, 0, TONE_SEARCH_CTCSS);
        ts.index = CTCSS_FREQ_NUM - 1;
        REQUIRE(toneSearch_update(&ts, true, false, TONE_SEARCH_DWELL_MS));
        REQUIRE(ts.index == 0);
    }
}
