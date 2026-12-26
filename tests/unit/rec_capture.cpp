/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

#include "core/audio_loop.h"
#include "core/rec_capture.h"
#include "core/rec_file.h"

static audioLoopTap tap;
static std::vector<int16_t> finalSamples;
static std::vector<int16_t> received;
static bool running;

int audioLoop_start(enum audioLoopUser, pathId, pathId, uint32_t,
                    audioLoopTap callback)
{
    tap = callback;
    running = true;
    return 0;
}

void audioLoop_stop(enum audioLoopUser)
{
    if (running && !finalSamples.empty())
        tap(finalSamples.data(), finalSamples.size());
    running = false;
}

bool audioLoop_running(enum audioLoopUser)
{
    return running;
}

bool audioLoop_busy()
{
    return running;
}

uint16_t audioLoop_peak()
{
    return 0;
}

static void capture(const uint8_t *frame, const size_t len)
{
    const int16_t *samples = reinterpret_cast<const int16_t *>(frame);
    received.insert(received.end(), samples, samples + len / sizeof(*samples));
}

TEST_CASE("ADPCM capture hands over in-flight samples before stop returns",
          "[recorder][capture]")
{
    received.clear();
    finalSamples = { 4, 5, 6 };
    const int16_t first[] = { 1, 2, 3 };
    REQUIRE(recCapture_start(1, REC_FORMAT_ADPCM, REC_RATE_8K, capture) == 0);
    tap(first, 3);
    recCapture_stop();
    REQUIRE(received == std::vector<int16_t>{ 1, 2, 3, 4, 5, 6 });
    recCapture_stop();
    REQUIRE(received.size() == 6);
}

TEST_CASE("Empty ADPCM capture has no callback", "[recorder][capture]")
{
    received.clear();
    finalSamples.clear();
    REQUIRE(recCapture_start(1, REC_FORMAT_ADPCM, REC_RATE_8K, capture) == 0);
    recCapture_stop();
    REQUIRE(received.empty());
}
