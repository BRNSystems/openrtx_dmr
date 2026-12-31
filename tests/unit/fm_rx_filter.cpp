/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <vector>

#include "core/audio_loop.h"
#include "core/fm_rx_filter.h"
#include "core/fm_rxid.h"
#include "core/rx_filter.h"
#include "core/state.h"

/* Audio loop, paths and the filter, simulated */

static constexpr pathId SPEAKER = 3;
static constexpr pathId RECEIVED = 4;

static audioLoopTap tap;
static audioLoopSource source;
static bool running;
static bool otherUser;
static bool prompt; // It has the speaker
static bool wanted;
static int openPaths;
static int filters;
static int idPauses;
static pathId output;

state_t state;

bool rxFilter_wanted(const settings_t *)
{
    return wanted;
}
struct rxFilter *rxFilter_create(const pathId path, const bool)
{
    REQUIRE(path == SPEAKER);
    filters++;
    return reinterpret_cast<struct rxFilter *>(&filters);
}
void rxFilter_process(struct rxFilter *, int16_t *samples, const size_t count)
{
    for (size_t i = 0; i < count; i++)
        samples[i] *= 2;
}
void rxFilter_destroy(struct rxFilter *filter)
{
    if (filter != NULL)
        filters--;
}
void fmRxId_pause(void)
{
    idPauses++;
}
int audioLoop_startDuplex(const enum audioLoopUser user, const pathId in,
                          const uint32_t rate, audioLoopTap onInput,
                          audioLoopSource onOutput)
{
    REQUIRE(user == AUDIO_LOOP_FM_FILTER);
    REQUIRE(in == RECEIVED);
    REQUIRE(rate == 8000);
    if (otherUser)
        return -EBUSY;
    tap = onInput;
    source = onOutput;
    running = true;
    return 0;
}
void audioLoop_setOutput(const enum audioLoopUser, const pathId out)
{
    output = out;
}
void audioLoop_stop(const enum audioLoopUser user)
{
    REQUIRE(user == AUDIO_LOOP_FM_FILTER);
    running = false;
}
bool audioLoop_running(const enum audioLoopUser)
{
    return running;
}
bool audioLoop_busy(void)
{
    return otherUser;
}
pathId audioPath_request(enum AudioSource from, enum AudioSink,
                         enum AudioPriority)
{
    if ((from == SOURCE_MCU) && prompt)
        return -1;
    openPaths++;
    return (from == SOURCE_MCU) ? SPEAKER : RECEIVED;
}
void audioPath_release(const pathId id)
{
    if (id >= 0)
        openPaths--;
}

static void restart()
{
    fmRxFilter_stop();
    otherUser = false;
    prompt = false;
    wanted = true;
    openPaths = 0;
    filters = 0;
    idPauses = 0;
    output = -1;
}

static int16_t play(const int16_t value)
{
    const std::vector<int16_t> in(AUDIO_LOOP_SAMPLES, value);
    std::vector<int16_t> out(AUDIO_LOOP_SAMPLES, -1);
    tap(in.data(), in.size());
    REQUIRE(source(out.data(), out.size()));
    return out.back();
}

static void requireClosed()
{
    REQUIRE_FALSE(fmRxFilter_running());
    REQUIRE(openPaths == 0);
    REQUIRE(filters == 0);
}

TEST_CASE("FM voice is filtered on its way to the speaker", "[fm_rx_filter]")
{
    restart();
    REQUIRE(fmRxFilter_start());
    REQUIRE(fmRxFilter_running());
    REQUIRE(output == SPEAKER);
    REQUIRE(idPauses == 1);
    REQUIRE(play(100) == 200);

    fmRxFilter_stop();
    requireClosed();
}

TEST_CASE("The direct path stays when the filters cannot run", "[fm_rx_filter]")
{
    restart();

    SECTION("No filter is on")
    {
        wanted = false;
    }
    SECTION("The recorder has the audio")
    {
        otherUser = true;
    }
    SECTION("A prompt has the speaker")
    {
        prompt = true;
    }

    REQUIRE_FALSE(fmRxFilter_start());
    REQUIRE(idPauses == 0);
    requireClosed();
}

TEST_CASE("The filters end by themselves", "[fm_rx_filter]")
{
    restart();
    REQUIRE(fmRxFilter_start());

    SECTION("The recorder takes the audio")
    {
        running = false;
        REQUIRE_FALSE(fmRxFilter_running());
    }
    SECTION("They are switched off")
    {
        wanted = false;
        REQUIRE_FALSE(fmRxFilter_running());
    }
    SECTION("The chip sends nothing")
    {
        for (int i = 0; i < 9; i++)
            play(0);
        REQUIRE(fmRxFilter_running());
        play(0);
        REQUIRE_FALSE(fmRxFilter_running());
    }
    SECTION("But not in a pause of the voice")
    {
        play(5);
        for (int i = 0; i < 100; i++)
            play(0);
        REQUIRE(fmRxFilter_running());
    }

    fmRxFilter_stop();
    requireClosed();
}
