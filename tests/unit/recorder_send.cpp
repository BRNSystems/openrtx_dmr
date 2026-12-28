/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <vector>

#include <SDL2/SDL.h>
#include <codec2/codec2.h>

#include "core/audio_codec.h"
#include "core/fs.h"
#include "core/ima_adpcm.h"
#include "core/rec_file.h"
#include "core/recorder.h"
#include "core/state.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"

static constexpr size_t FRAMES = 50; // One second
static constexpr size_t C2_BYTES = 8;
static constexpr int TIMEOUT_MS = 3000;
static constexpr const char *WAV_PATH = REC_DIR "/send.wav";
static constexpr const char *C2_PATH = REC_DIR "/send.c2";

using Frame = std::array<uint8_t, C2_BYTES>;

class SendFixture
{
public:
    explicit SendFixture(const uint8_t opMode)
    {
        char dir[] = "/tmp/rec_send_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        const std::string home = std::string(dir) + "/OpenRTX";
        REQUIRE(mkdir(home.c_str(), 0700) == 0);
        REQUIRE(setenv("XDG_STATE_HOME", dir, 1) == 0);
        REQUIRE(setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
        REQUIRE(SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS) == 0);
        nvm_init();
        REQUIRE(fs_format() == 0);
        REQUIRE(fs_mkdir(REC_DIR) == 0);
        state.settings = default_settings;
        state.settings.recAuto = REC_DIR_OFF;
        REQUIRE(recorder_init() == 0);
        recorder_modeChange(opMode);
    }

    ~SendFixture()
    {
        recorder_terminate();
        fs_unmount();
        nvm_terminate();
        SDL_Quit();
    }
};

static std::vector<int16_t> tone(const uint32_t rate)
{
    std::vector<int16_t> samples(rate);

    for (size_t i = 0; i < samples.size(); i++) {
        const double t = (double)i / rate;
        samples[i] = (int16_t)(6000 * std::sin(2 * M_PI * 200 * t)
                               + 3000 * std::sin(2 * M_PI * 800 * t));
    }
    return samples;
}

static void writeFile(const char *path, struct recHeader hdr,
                      const std::vector<uint8_t> &data)
{
    uint8_t header[REC_HEADER_MAX];
    struct fsFile *file;

    hdr.dataBytes = data.size();
    const size_t size = recFile_writeHeader(&hdr, header);
    REQUIRE(fs_open(&file, path, FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(file, header, size) == (int)size);
    REQUIRE(fs_write(file, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(file) == 0);
}

static void writePcm(const std::vector<int16_t> &samples, const uint32_t rate)
{
    struct recHeader hdr = {};
    std::vector<uint8_t> data(samples.size() * 2);

    memcpy(data.data(), samples.data(), data.size());
    hdr.format = REC_FORMAT_PCM;
    hdr.rate = rate;
    writeFile(WAV_PATH, hdr, data);
}

static void writeAdpcm(const std::vector<int16_t> &samples)
{
    struct recHeader hdr = {};
    std::vector<uint8_t> data;
    struct imaAdpcm enc;
    size_t done = 0;

    imaAdpcm_encodeReset(&enc);
    while (done < samples.size()) {
        done += imaAdpcm_encode(&enc, samples.data() + done,
                                samples.size() - done);
        if ((done == samples.size()) || imaAdpcm_blockEnd(&enc)) {
            imaAdpcm_finish(&enc);
            data.insert(data.end(), enc.block,
                        enc.block + IMA_ADPCM_BLOCK_BYTES);
        }
    }
    hdr.format = REC_FORMAT_ADPCM;
    hdr.rate = REC_RATE_8K;
    hdr.samples = samples.size();
    hdr.hasSamples = true;
    writeFile(WAV_PATH, hdr, data);
}

static std::vector<Frame> encode(std::vector<int16_t> samples)
{
    std::vector<Frame> frames(samples.size() / REC_FRAME_SAMPLES);
    struct CODEC2 *codec2 = codec2_create(CODEC2_MODE_3200);

    for (size_t i = 0; i < frames.size(); i++)
        codec2_encode(codec2, frames[i].data(),
                      samples.data() + (i * REC_FRAME_SAMPLES));
    codec2_destroy(codec2);
    return frames;
}

static void startSending(const char *path)
{
    REQUIRE(recorder_send(path) == 0);
    for (int i = 0; (i < TIMEOUT_MS) && !recorder_sending(); i++)
        SDL_Delay(1);
    REQUIRE(recorder_sending());
}

// Take the frames as the M17 OpMode does, until the end
static std::vector<Frame> takeFrames()
{
    std::vector<Frame> frames;
    Frame frame;

    for (int waited = 0; waited < TIMEOUT_MS;) {
        const int ret = recorder_txPeek(frame.data(), frame.size());
        if (ret == -ENODATA)
            return frames;
        if (ret == -EAGAIN) {
            SDL_Delay(1);
            waited++;
            continue;
        }
        REQUIRE(ret == 0);
        recorder_txDrop();
        frames.push_back(frame);
    }
    FAIL("the send does not end");
    return frames;
}

static void waitIdle()
{
    struct recorderStatus status;

    for (int i = 0; i < TIMEOUT_MS; i++) {
        recorder_getStatus(&status);
        if (status.state == RECORDER_IDLE)
            return;
        SDL_Delay(1);
    }
    FAIL("the recorder does not go idle");
}

TEST_CASE("A PCM WAV is encoded for M17", "[recorder][send]")
{
    SendFixture f(OPMODE_M17);
    const auto samples = tone(REC_RATE_8K);

    writePcm(samples, REC_RATE_8K);
    // Twice: the second send starts afresh
    for (int i = 0; i < 2; i++) {
        startSending(WAV_PATH);
        REQUIRE(takeFrames() == encode(samples));
        REQUIRE_FALSE(recorder_sending());
        waitIdle();
        REQUIRE_FALSE(codec_running());
    }
}

TEST_CASE("Wide band and ADPCM WAV files are encoded whole", "[recorder][send]")
{
    SendFixture f(OPMODE_M17);

    SECTION("16 kHz")
    {
        writePcm(tone(REC_RATE_16K), REC_RATE_16K);
    }
    SECTION("ADPCM")
    {
        writeAdpcm(tone(REC_RATE_8K));
    }
    startSending(WAV_PATH);
    REQUIRE(takeFrames().size() == FRAMES);
    waitIdle();
}

TEST_CASE("A Codec2 recording is decoded for FM", "[recorder][send]")
{
    SendFixture f(OPMODE_FM);
    struct recHeader hdr = {};
    std::vector<uint8_t> data;
    int16_t block[REC_FRAME_SAMPLES];
    size_t loud = 0;
    int calls = 0;

    for (const auto &frame : encode(tone(REC_RATE_8K)))
        data.insert(data.end(), frame.begin(), frame.end());
    hdr.format = REC_FORMAT_CODEC2;
    hdr.rate = REC_RATE_8K;
    writeFile(C2_PATH, hdr, data);

    startSending(C2_PATH);
    while (recorder_fmTxSamples(block, REC_FRAME_SAMPLES)) {
        double power = 0;
        for (const int16_t s : block)
            power += (double)s * s;
        if (std::sqrt(power / REC_FRAME_SAMPLES) > 1000)
            loud++;
        REQUIRE(++calls < TIMEOUT_MS);
        SDL_Delay(5);
    }
    REQUIRE(loud >= FRAMES - 3); // the decoder ramps up
    REQUIRE(loud <= FRAMES);
    waitIdle();
    REQUIRE_FALSE(codec_running());
}

TEST_CASE("A converted send can be cut short", "[recorder][send]")
{
    SendFixture f(OPMODE_M17);
    const int how = GENERATE(0, 1, 2);
    const int after = GENERATE(0, 1, 10);
    Frame frame;

    writePcm(tone(REC_RATE_8K), REC_RATE_8K);
    startSending(WAV_PATH);
    for (int i = 0; i < after; i++) {
        while (recorder_txPeek(frame.data(), frame.size()) == -EAGAIN)
            SDL_Delay(1);
        recorder_txDrop();
    }

    if (how == 0)
        recorder_stop();
    else if (how == 1)
        recorder_modeChange(OPMODE_FM);
    // else nobody takes the frames any more
    waitIdle();
    REQUIRE_FALSE(recorder_sending());
    REQUIRE(recorder_txPeek(frame.data(), frame.size()) == -ENODATA);
    REQUIRE_FALSE(codec_running());
}

TEST_CASE("A recording of another codec is refused", "[recorder][send]")
{
    SendFixture f(OPMODE_DMR);
    struct recHeader hdr = {};

    hdr.format = REC_FORMAT_CODEC2;
    hdr.rate = REC_RATE_8K;
    writeFile(C2_PATH, hdr, std::vector<uint8_t>(C2_BYTES));
    REQUIRE(recorder_send(C2_PATH) == -ENOTSUP);
}
