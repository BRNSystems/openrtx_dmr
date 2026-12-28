/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>

#include "core/scope.h"

static constexpr freq_t CENTER = 145500000;
static constexpr uint32_t STEP = 12500;

static hwInfo_t radioBands()
{
    hwInfo_t hw;
    memset(&hw, 0, sizeof(hw));
    hw.vhf_band = 1;
    hw.uhf_band = 1;
    hw.vhf_minFreq = 136;
    hw.vhf_maxFreq = 174;
    hw.uhf_minFreq = 400;
    hw.uhf_maxFreq = 480;
    return hw;
}

TEST_CASE("Scope steps and bin counts from settings indices", "[scope]")
{
    REQUIRE(scope_stepCount() == 7);
    REQUIRE(scope_stepHz(0) == 5000);
    REQUIRE(scope_stepHz(SCOPE_STEP_DEFAULT) == 12500);
    REQUIRE(scope_stepHz(6) == 100000);
    // An erased settings field reads all ones
    REQUIRE(scope_stepHz(7) == 12500);
    REQUIRE(scope_stepHz(0xFF) == 12500);

    REQUIRE(scope_binCountCount() == 3);
    REQUIRE(scope_binCount(0) == 32);
    REQUIRE(scope_binCount(SCOPE_BINS_DEFAULT) == 64);
    REQUIRE(scope_binCount(2) == SCOPE_BINS_MAX);
    REQUIRE(scope_binCount(3) == 64);
}

TEST_CASE("Scope bin frequencies are centred on the VFO", "[scope]")
{
    struct scopeSweep sweep;
    sweep.bins = 64;
    sweep.step = STEP;
    sweep.first = scope_firstFreq(CENTER, STEP, 64);

    REQUIRE(sweep.first == CENTER - 32 * STEP);
    REQUIRE(scope_binFreq(&sweep, 32) == CENTER);
    REQUIRE(scope_binFreq(&sweep, 0) == 145100000);
    REQUIRE(scope_binFreq(&sweep, 63) == CENTER + 31 * STEP);

    // An odd count is centred too
    REQUIRE(scope_firstFreq(CENTER, STEP, 33) == CENTER - 16 * STEP);

    // No wrap below 0 Hz
    REQUIRE(scope_firstFreq(100000, 100000, 128) == 0);
}

TEST_CASE("Scope bins outside the bands", "[scope]")
{
    const hwInfo_t hw = radioBands();

    REQUIRE(scope_inBand(CENTER, &hw));
    REQUIRE(scope_inBand(136000000, &hw));
    REQUIRE_FALSE(scope_inBand(135999999, &hw));
    REQUIRE(scope_inBand(173999999, &hw));
    REQUIRE_FALSE(scope_inBand(174000000, &hw));
    REQUIRE_FALSE(scope_inBand(300000000, &hw));
    REQUIRE(scope_inBand(433500000, &hw));

    // A span crossing the lower VHF edge: bins below it are blank
    const freq_t first = scope_firstFreq(136100000, 25000, 32);
    size_t outside = 0;
    for (uint8_t i = 0; i < 32; i++) {
        if (!scope_inBand(first + i * 25000, &hw))
            outside++;
    }
    REQUIRE(outside == 12);

    hwInfo_t vhfOnly = hw;
    vhfOnly.uhf_band = 0;
    REQUIRE_FALSE(scope_inBand(433500000, &vhfOnly));
}

TEST_CASE("Scope peak hold decays slowly", "[scope]")
{
    int8_t peak[4] = { SCOPE_NO_LEVEL, SCOPE_NO_LEVEL, SCOPE_NO_LEVEL,
                       SCOPE_NO_LEVEL };
    const int8_t strong[4] = { -60, -100, SCOPE_NO_LEVEL, -120 };
    const int8_t weak[4] = { -120, -100, SCOPE_NO_LEVEL, -110 };

    scope_updatePeaks(peak, strong, 4, 1);
    REQUIRE(peak[0] == -60);
    REQUIRE(peak[1] == -100);
    REQUIRE(peak[2] == SCOPE_NO_LEVEL);
    REQUIRE(peak[3] == -120);

    scope_updatePeaks(peak, weak, 4, 1);
    REQUIRE(peak[0] == -61);
    REQUIRE(peak[1] == -100);
    REQUIRE(peak[2] == SCOPE_NO_LEVEL);
    REQUIRE(peak[3] == -110);

    // Down to the level of the sweep, not below it
    for (int i = 0; i < 100; i++)
        scope_updatePeaks(peak, weak, 4, 1);
    REQUIRE(peak[0] == -120);
    REQUIRE(peak[3] == -110);
}

TEST_CASE("Scope marker on the strongest bin", "[scope]")
{
    const int8_t level[6] = { -110, -90, SCOPE_NO_LEVEL, -80, -80, -127 };
    const int8_t blank[3] = { SCOPE_NO_LEVEL, SCOPE_NO_LEVEL, SCOPE_NO_LEVEL };
    const int8_t edge[3] = { SCOPE_NO_LEVEL, -127, SCOPE_NO_LEVEL };

    REQUIRE(scope_strongest(level, 6) == 3);
    REQUIRE(scope_strongest(blank, 3) == -ENOENT);
    REQUIRE(scope_strongest(edge, 3) == 1);
    REQUIRE(scope_strongest(level, 0) == -ENOENT);
}

TEST_CASE("Scope re-centre rounds to the step", "[scope]")
{
    REQUIRE(scope_roundToStep(145506000, 12500) == 145500000);
    REQUIRE(scope_roundToStep(145506250, 12500) == 145512500);
    REQUIRE(scope_roundToStep(145512500, 12500) == 145512500);
    REQUIRE(scope_roundToStep(433003124, 6250) == 433000000);
    REQUIRE(scope_roundToStep(433003125, 6250) == 433006250);
    REQUIRE(scope_roundToStep(145449999, 100000) == 145400000);
}

TEST_CASE("Scope bar height", "[scope]")
{
    REQUIRE(scope_barHeight(SCOPE_NO_LEVEL, -47, 60) == 0);
    REQUIRE(scope_barHeight(SCOPE_FLOOR_DBM, -47, 60) == 0);
    REQUIRE(scope_barHeight(-47, -47, 60) == 60);
    REQUIRE(scope_barHeight(0, -47, 60) == 60);
    REQUIRE(scope_barHeight(-87, -47, 60) == 30);
    REQUIRE(scope_barHeight(-126, -47, 80) == 1);
    REQUIRE(scope_barHeight(-97, -67, 60) == 30);
}

TEST_CASE("Scope peak hold with other decays", "[scope]")
{
    int8_t peak[1] = { -60 };
    const int8_t weak[1] = { -120 };

    scope_updatePeaks(peak, weak, 1, 4);
    REQUIRE(peak[0] == -64);
    scope_updatePeaks(peak, weak, 1, 0);
    REQUIRE(peak[0] == -64);
}

TEST_CASE("Scope variant tables", "[scope]")
{
    REQUIRE(scope_settleCount() == 4);
    REQUIRE(scope_settleUs(SCOPE_SETTLE_DEFAULT) == 500);
    REQUIRE(scope_settleUs(1) == 250);
    REQUIRE(scope_settleUs(3) == 2000);
    REQUIRE(scope_settleUs(99) == 500);
    REQUIRE(scope_decayCount() == 4);
    REQUIRE(scope_decayDb(SCOPE_DECAY_DEFAULT) == 1);
    REQUIRE(scope_decayDb(3) == 0);
    REQUIRE(scope_rangeCount() == 4);
    REQUIRE(scope_topDbm(SCOPE_RANGE_DEFAULT) == -47);
    REQUIRE(scope_topDbm(3) == -67);
}

static struct scopeSweep sweepAt(const freq_t center, const uint32_t step,
                                 const uint8_t bins)
{
    struct scopeSweep sweep = {};

    sweep.step = step;
    sweep.bins = bins;
    sweep.first = scope_firstFreq(center, step, bins);
    return sweep;
}

TEST_CASE("Scope wraps between the bands", "[scope]")
{
    hwInfo_t hw = {};
    hw.vhf_band = 1;
    hw.vhf_minFreq = 136;
    hw.vhf_maxFreq = 174;
    hw.uhf_band = 1;
    hw.uhf_minFreq = 400;
    hw.uhf_maxFreq = 480;

    SECTION("inside a band, no wrap")
    {
        struct scopeSweep sweep = sweepAt(145500000, 12500, 64);
        scope_setWrap(&sweep, &hw);
        REQUIRE(sweep.wrapHz == 0);
        REQUIRE(scope_binFreq(&sweep, 63) == 145500000 + 31 * 12500);
    }

    SECTION("past the top of VHF on to the bottom of UHF")
    {
        struct scopeSweep sweep = sweepAt(173900000, 12500, 32);
        scope_setWrap(&sweep, &hw);
        // Bins 0-23 are 173.7-173.9875, bin 24 would be 174.0
        REQUIRE(sweep.wrapBin == 24);
        REQUIRE(sweep.wrapBelow == 0);
        REQUIRE(scope_binFreq(&sweep, 23) == 173987500);
        REQUIRE(scope_binFreq(&sweep, 24) == 400000000);
        REQUIRE(scope_binFreq(&sweep, 31) == 400087500);
        REQUIRE(scope_inBand(scope_binFreq(&sweep, 24), &hw));
    }

    SECTION("below the bottom of VHF on to the top of UHF")
    {
        struct scopeSweep sweep = sweepAt(136100000, 12500, 32);
        scope_setWrap(&sweep, &hw);
        // Bins 0-7 are below 136.0
        REQUIRE(sweep.wrapBin == 8);
        REQUIRE(sweep.wrapBelow == 1);
        REQUIRE(scope_binFreq(&sweep, 7) == 479987500);
        REQUIRE(scope_binFreq(&sweep, 0) == 479900000);
        REQUIRE(scope_binFreq(&sweep, 8) == 136000000);
        REQUIRE(scope_inBand(scope_binFreq(&sweep, 0), &hw));
    }

    SECTION("past the top of UHF on to the bottom of VHF")
    {
        struct scopeSweep sweep = sweepAt(479950000, 25000, 32);
        scope_setWrap(&sweep, &hw);
        REQUIRE(sweep.wrapBin == 18);
        REQUIRE(scope_binFreq(&sweep, 17) == 479975000);
        REQUIRE(scope_binFreq(&sweep, 18) == 136000000);
    }

    SECTION("below the bottom of UHF on to the top of VHF")
    {
        struct scopeSweep sweep = sweepAt(400000000, 100000, 32);
        scope_setWrap(&sweep, &hw);
        REQUIRE(sweep.wrapBin == 16);
        REQUIRE(sweep.wrapBelow == 1);
        REQUIRE(scope_binFreq(&sweep, 15) == 173900000);
        REQUIRE(scope_binFreq(&sweep, 16) == 400000000);
    }

    SECTION("one band wraps on to its other edge")
    {
        hw.uhf_band = 0;
        struct scopeSweep sweep = sweepAt(173900000, 12500, 32);
        scope_setWrap(&sweep, &hw);
        REQUIRE(scope_binFreq(&sweep, 24) == 136000000);
    }

    SECTION("centre outside the bands, no wrap")
    {
        struct scopeSweep sweep = sweepAt(300000000, 12500, 32);
        scope_setWrap(&sweep, &hw);
        REQUIRE(sweep.wrapHz == 0);
    }
}

TEST_CASE("Scope noise level", "[scope]")
{
    const int8_t level[] = { -110, -50, -112, SCOPE_NO_LEVEL, -111, -109 };
    REQUIRE(scope_noise(level, 6) == -110);

    const int8_t none[] = { SCOPE_NO_LEVEL, SCOPE_NO_LEVEL };
    REQUIRE(scope_noise(none, 2) == SCOPE_NO_LEVEL);
}

TEST_CASE("Scope capture", "[scope]")
{
    struct scopeIgnore ignore;
    memset(&ignore, 0, sizeof(ignore));
    // Two signals, the second one two bins wide, and a bin off band
    int8_t level[] = { -110, -80, -110, -110, -70, -75, SCOPE_NO_LEVEL };
    static constexpr size_t BINS = 7;
    static constexpr int16_t THRESHOLD = -95;

    REQUIRE(scope_captureDb(0) == 0);
    REQUIRE(scope_captureDb(1) == 10);
    REQUIRE(scope_captureDb(SCOPE_CAPTURE_MAX) == 20);
    REQUIRE(scope_captureDb(SCOPE_CAPTURE_MAX + 1) == 0);

    REQUIRE(scope_capture(&ignore, level, BINS, THRESHOLD) == 4);

    // An ignored signal is ignored in all its bins
    scope_ignore(&ignore, 4);
    REQUIRE(scope_capture(&ignore, level, BINS, THRESHOLD) == 1);
    scope_ignore(&ignore, 1);
    REQUIRE(scope_capture(&ignore, level, BINS, THRESHOLD) == -ENOENT);

    // Still there after a fade above the hysteresis
    level[1] = -98;
    REQUIRE(scope_capture(&ignore, level, BINS, THRESHOLD) == -ENOENT);
    level[1] = -80;
    REQUIRE(scope_capture(&ignore, level, BINS, THRESHOLD) == -ENOENT);

    // Gone, then back: a new signal
    level[1] = -110;
    REQUIRE(scope_capture(&ignore, level, BINS, THRESHOLD) == -ENOENT);
    level[1] = -80;
    REQUIRE(scope_capture(&ignore, level, BINS, THRESHOLD) == 1);
}

TEST_CASE("Scope span presets", "[scope]")
{
    uint8_t step = SCOPE_STEP_DEFAULT;
    uint8_t bins = SCOPE_BINS_DEFAULT;

    REQUIRE(scope_presetCount() == 4);

    SECTION("the default geometry steps to the next preset")
    {
        REQUIRE(scope_presetNext(&step, &bins) == 2);
        REQUIRE(scope_stepHz(step) == 25000);
        REQUIRE(scope_binCount(bins) == 128);
    }

    SECTION("the presets go round")
    {
        for (uint8_t i = 0; i < scope_presetCount(); i++)
            scope_presetNext(&step, &bins);
        REQUIRE(step == SCOPE_STEP_DEFAULT);
        REQUIRE(bins == SCOPE_BINS_DEFAULT);
    }

    SECTION("a geometry that is no preset goes to the first one")
    {
        step = 0;
        bins = 2;
        REQUIRE(scope_presetNext(&step, &bins) == 0);
        REQUIRE(scope_stepHz(step) == 6250);
        REQUIRE(scope_binCount(bins) == 32);
    }

    SECTION("every preset is a valid geometry")
    {
        for (uint8_t i = 0; i < scope_presetCount(); i++) {
            scope_presetNext(&step, &bins);
            REQUIRE(step < scope_stepCount());
            REQUIRE(bins < scope_binCountCount());
        }
    }
}
