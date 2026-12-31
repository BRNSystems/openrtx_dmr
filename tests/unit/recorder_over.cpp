/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>

#include <SDL2/SDL.h>

#include "core/fs.h"
#include "core/recorder.h"
#include "core/state.h"
#include "interfaces/nvmem.h"
#include "protocols/data/cw.h"
#include "rtx/rtx.h"

static constexpr const char *FIRST = REC_DIR "/parrot1.tmp";
static constexpr const char *SECOND = REC_DIR "/parrot2.tmp";
static constexpr uint32_t FRAME_MS = 20;
static constexpr uint32_t OVER_END_MS = RECORDER_OVER_GAP_MS + 500;

class Recorder
{
public:
    Recorder()
    {
        char dir[] = "/tmp/rec_over_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        const std::string home = std::string(dir) + "/OpenRTX";
        REQUIRE(mkdir(home.c_str(), 0700) == 0);
        REQUIRE(setenv("XDG_STATE_HOME", dir, 1) == 0);
        REQUIRE(setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
        REQUIRE(SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS) == 0);
        nvm_init();
        REQUIRE(fs_format() == 0);
        state.settings = default_settings;
        state.settings.recAuto = REC_DIR_OFF;
        state.channel.rx_only = false;
        state.txDisable = false;
        REQUIRE(recorder_init() == 0);
        recorder_modeChange(OPMODE_M17);
    }

    ~Recorder()
    {
        recorder_terminate();
        fs_unmount();
        nvm_terminate();
        SDL_Quit();
    }

    void hear(const size_t frames, const char *callsign)
    {
        struct recCall call = {};
        const uint8_t frame[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

        call.mode = OPMODE_M17;
        call.flags = REC_FLAG_RX;
        call.format = REC_FORMAT_CODEC2;
        strncpy(call.callsign, callsign, REC_CALLSIGN_SIZE);
        for (size_t i = 0; i < frames; i++) {
            recorder_frame(&call, frame);
            SDL_Delay(FRAME_MS);
        }
    }
};

static bool exists(const char *path)
{
    struct fsInfo st;
    return fs_stat(path, &st) == 0;
}

TEST_CASE("An over is recorded for a relay without auto record", "[recorder]")
{
    Recorder r;
    struct recorderOver over;

    r.hear(20, "OK1ABC");
    SDL_Delay(OVER_END_MS);
    REQUIRE_FALSE(recorder_takeOver(&over));

    recorder_watchOvers(10000);
    r.hear(60, "OK1ABC");
    SDL_Delay(OVER_END_MS);
    REQUIRE(recorder_takeOver(&over));
    REQUIRE(over.ms == 60 * FRAME_MS);
    REQUIRE(over.temporary);
    REQUIRE(std::string(over.path) == FIRST);
    REQUIRE(std::string(over.call.callsign) == "OK1ABC");
    REQUIRE(over.call.mode == OPMODE_M17);
    REQUIRE_FALSE(recorder_takeOver(&over));

    // Held, it is not written over
    recorder_holdOver();
    r.hear(10, "OK1XYZ");
    SDL_Delay(OVER_END_MS);
    REQUIRE(recorder_takeOver(&over));
    REQUIRE(std::string(over.path) == SECOND);
    REQUIRE(exists(FIRST));

    recorder_watchOvers(0);
    SDL_Delay(500);
    REQUIRE_FALSE(exists(FIRST));
    REQUIRE_FALSE(exists(SECOND));
}

TEST_CASE("An over for a relay is cut at the longest one", "[recorder]")
{
    Recorder r;
    struct recorderOver over;

    recorder_watchOvers(1000);
    r.hear(100, "OK1ABC");
    SDL_Delay(OVER_END_MS);
    REQUIRE(recorder_takeOver(&over));
    REQUIRE(over.ms <= 1000);
    REQUIRE(over.ms > 500);
}

TEST_CASE("With auto record the recording stays", "[recorder]")
{
    Recorder r;
    struct recorderOver over;

    state.settings.recAuto = REC_DIR_RX;
    state.settings.recM17 = 1;
    recorder_watchOvers(10000);
    r.hear(20, "OK1ABC");
    SDL_Delay(OVER_END_MS);
    REQUIRE(recorder_takeOver(&over));
    REQUIRE_FALSE(over.temporary);
    recorder_watchOvers(0);
    SDL_Delay(500);
    REQUIRE(exists(over.path));
}

TEST_CASE("The callsign in Morse is readable", "[recorder]")
{
    Recorder r;
    struct cw_decoder decoder;
    int16_t samples[REC_FRAME_SAMPLES];
    char text[32] = "";
    size_t len = 0;

    REQUIRE(recorder_sendMorse("OK1ABC") == -ENOTSUP);
    recorder_modeChange(OPMODE_FM);
    REQUIRE(recorder_sendMorse("%") == -EINVAL);
    state.txDisable = true;
    REQUIRE(recorder_sendMorse("OK1ABC") == -EPERM);
    REQUIRE_FALSE(recorder_sending());
    state.txDisable = false;

    REQUIRE(recorder_sendMorse("OK1ABC") == 0);
    REQUIRE(recorder_sending());
    REQUIRE(recorder_sendMorse("OK1ABC") == -EBUSY);
    REQUIRE(cw_decoder_init(&decoder, 8000, 20, 700));
    while (recorder_fmTxSamples(samples, REC_FRAME_SAMPLES))
        len += cw_decoder_process(&decoder, samples, REC_FRAME_SAMPLES,
                                  text + len, sizeof(text) - 1 - len);
    memset(samples, 0, sizeof(samples));
    for (int i = 0; i < 20; i++)
        len += cw_decoder_process(&decoder, samples, REC_FRAME_SAMPLES,
                                  text + len, sizeof(text) - 1 - len);
    std::string read(text);
    while (!read.empty() && (read.back() == ' '))
        read.pop_back();
    REQUIRE(read == "OK1ABC");
    REQUIRE_FALSE(recorder_sending());
}
