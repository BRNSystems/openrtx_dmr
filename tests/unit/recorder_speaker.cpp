/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include <SDL2/SDL.h>

#include "core/audio_rate.h"
#include "core/fs.h"
#include "core/rec_file.h"
#include "core/recorder.h"
#include "core/state.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"

/*
 * Built with CONFIG_SPEAKER_RATE_MAX=8000, as on radios whose speaker is
 * the HR_C6000 DAC: a 16 kHz WAV must play in its own time, decimated, not
 * at half speed.
 */

static constexpr size_t SECONDS = 2;
static constexpr size_t SAMPLES = SECONDS * REC_RATE_16K;

static void writeWav16k(const char *path)
{
    struct recHeader hdr = {};
    hdr.format = REC_FORMAT_PCM;
    hdr.rate = REC_RATE_16K;
    hdr.dataBytes = SAMPLES * 2;
    uint8_t header[REC_HEADER_MAX];
    const size_t size = recFile_writeHeader(&hdr, header);
    const std::vector<uint8_t> data(SAMPLES * 2, 0);

    struct fsFile *file;
    REQUIRE(fs_open(&file, path, FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(file, header, size) == (int)size);
    REQUIRE(fs_write(file, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(file) == 0);
}

TEST_CASE("Recordings stay at 8 kHz where the speaker plays 8 kHz",
          "[recorder][wav]")
{
    REQUIRE(AUDIO_RATES_OFFERED == 1);
    REQUIRE(audioRate_hzOf(AUDIO_RATE_8K) == AUDIO_RATE_HZ_8K);
    REQUIRE(audioRate_hzOf(AUDIO_RATE_16K) == AUDIO_RATE_HZ_8K);
}

TEST_CASE("A 16 kHz WAV plays in its own time on an 8 kHz speaker",
          "[recorder][wav]")
{
    // Its own state directory: the other recorder tests run alongside
    char dir[] = "/tmp/rec_speaker_XXXXXX";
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
    REQUIRE(recorder_init() == 0);
    recorder_modeChange(OPMODE_FM);

    REQUIRE(fs_mkdir(REC_DIR) == 0);
    writeWav16k(REC_DIR "/wide.wav");
    REQUIRE(recorder_play(REC_DIR "/wide.wav") == 0);

    using clock = std::chrono::steady_clock;
    const auto begin = clock::now();
    bool playing = false;
    bool finished = false;
    for (unsigned i = 0; i < 10000; i++) {
        struct recorderStatus status;
        recorder_getStatus(&status);
        if (status.state == RECORDER_PLAYING)
            playing = true;
        if (playing && (status.state == RECORDER_IDLE)) {
            finished = true;
            break;
        }
        SDL_Delay(1);
    }
    const double took =
        std::chrono::duration<double>(clock::now() - begin).count();

    recorder_terminate();
    fs_unmount();
    nvm_terminate();
    SDL_Quit();
    unlink((home + "/state.bin").c_str());
    unlink((home + "/flash.bin").c_str());
    rmdir(home.c_str());
    rmdir(dir);

    REQUIRE(playing);
    REQUIRE(finished);
    // At half speed it would take twice the length
    REQUIRE(took > SECONDS * 0.7);
    REQUIRE(took < SECONDS * 1.5);
}
