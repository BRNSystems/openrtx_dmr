/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include <SDL2/SDL.h>

#include "core/fs.h"
#include "core/ima_adpcm.h"
#include "core/rec_file.h"
#include "core/recorder.h"
#include "core/state.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"

class RecorderFixture
{
public:
    void start()
    {
        REQUIRE(mkdir("OpenRTX", 0700) == 0);
        ownsDir = true;
        REQUIRE(setenv("XDG_STATE_HOME", ".", 1) == 0);
        REQUIRE(setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
        REQUIRE(SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS) == 0);
        sdl = true;
        nvm_init();
        nvm = true;
        REQUIRE(fs_format() == 0);
        state.settings = default_settings;
        state.settings.recAuto = REC_DIR_OFF;
        state.settings.recManualDir = REC_DIR_TX;
        state.settings.recFmFormat = REC_CHOICE_WAV;
        state.settings.recWavFormat = REC_WAV_ADPCM;
        startRecorder();
    }

    void startRecorder()
    {
        REQUIRE(recorder_init() == 0);
        running = true;
        recorder_modeChange(OPMODE_FM);
    }

    void stopRecorder()
    {
        recorder_terminate();
        running = false;
    }

    ~RecorderFixture()
    {
        if (running)
            recorder_terminate();
        if (fs_isMounted())
            fs_unmount();
        if (nvm)
            nvm_terminate();
        if (sdl)
            SDL_Quit();
        if (ownsDir) {
            unlink("OpenRTX/state.bin");
            unlink("OpenRTX/flash.bin");
            rmdir("OpenRTX");
        }
    }

private:
    bool ownsDir = false;
    bool nvm = false;
    bool sdl = false;
    bool running = false;
};

static std::vector<std::string> recordingPaths()
{
    struct fsDir *dir;
    struct fsInfo info;
    std::vector<std::string> paths;
    const int ret = fs_dirOpen(&dir, REC_DIR);
    if (ret == -ENOENT)
        return paths;
    REQUIRE(ret == 0);
    while (fs_dirRead(dir, &info) == 1) {
        if (info.type == FS_TYPE_FILE)
            paths.push_back(std::string(REC_DIR "/") + info.name);
    }
    REQUIRE(fs_dirClose(dir) == 0);
    return paths;
}

static std::vector<uint8_t> readRecording(const char *path)
{
    struct fsFile *file;
    std::vector<uint8_t> bytes;
    uint8_t buf[256];
    int count;

    REQUIRE(fs_open(&file, path, FS_O_READ) == 0);
    while ((count = fs_read(file, buf, sizeof(buf))) > 0)
        bytes.insert(bytes.end(), buf, buf + count);
    REQUIRE(count == 0);
    REQUIRE(fs_close(file) == 0);
    return bytes;
}

TEST_CASE("Recorder preserves and sends an interrupted ADPCM tail",
          "[recorder][adpcm]")
{
    const size_t frames = GENERATE(1, 2);
    const bool stopFirst = GENERATE(false, true);
    RecorderFixture f;
    f.start();
    int16_t input[REC_FRAME_SAMPLES];
    for (size_t i = 0; i < REC_FRAME_SAMPLES; i++)
        input[i] = (int16_t)(i * 100 - 5000);

    REQUIRE(recorder_record(RECORDER_SOURCE_RADIO) == 0);
    for (size_t i = 0; i < frames; i++)
        recorder_fmTxBlock(input, REC_FRAME_SAMPLES);
    if (stopFirst)
        recorder_stop();
    f.stopRecorder();

    const auto paths = recordingPaths();
    REQUIRE(paths.size() == 1);
    const auto bytes = readRecording(paths[0].c_str());
    struct recHeader hdr;
    REQUIRE(recFile_parseHeader(bytes.data(), bytes.size(), &hdr) == 0);
    REQUIRE(hdr.hasSamples);
    REQUIRE(hdr.samples == frames * REC_FRAME_SAMPLES);
    REQUIRE(hdr.dataBytes == frames * IMA_ADPCM_BLOCK_BYTES);

    struct imaAdpcm decoder;
    std::vector<int16_t> expected(hdr.samples);
    int16_t actual[REC_FRAME_SAMPLES];
    imaAdpcm_decodeReset(&decoder);
    size_t decoded = 0;
    for (size_t i = 0; i < frames; i++) {
        imaAdpcm_load(&decoder, bytes.data() + hdr.headerSize
                                   + i * IMA_ADPCM_BLOCK_BYTES);
        decoded += imaAdpcm_decode(&decoder, expected.data() + decoded,
                                   expected.size() - decoded);
    }
    REQUIRE(decoded == expected.size());

    f.startRecorder();
    REQUIRE(recorder_send(paths[0].c_str()) == 0);
    for (unsigned i = 0; (i < 3000) && !recorder_sending(); i++)
        SDL_Delay(1);
    REQUIRE(recorder_sending());
    for (size_t i = 0; i < frames; i++) {
        REQUIRE(recorder_fmTxSamples(actual, REC_FRAME_SAMPLES));
        REQUIRE(memcmp(actual, expected.data() + i * REC_FRAME_SAMPLES,
                       sizeof(actual)) == 0);
    }
    REQUIRE_FALSE(recorder_fmTxSamples(actual, REC_FRAME_SAMPLES));
}

TEST_CASE("Empty ADPCM recording creates no file", "[recorder][adpcm]")
{
    RecorderFixture f;
    f.start();
    REQUIRE(recorder_record(RECORDER_SOURCE_RADIO) == 0);
    recorder_stop();
    f.stopRecorder();
    REQUIRE(recordingPaths().empty());
}

TEST_CASE("Recorder splits partial ADPCM at pause", "[recorder][adpcm]")
{
    RecorderFixture f;
    f.start();
    int16_t input[REC_FRAME_SAMPLES] = {};
    REQUIRE(recorder_record(RECORDER_SOURCE_RADIO) == 0);
    recorder_fmTxBlock(input, REC_FRAME_SAMPLES);
    REQUIRE(recorder_pause() == 0);
    recorder_fmTxBlock(input, REC_FRAME_SAMPLES);
    REQUIRE(recorder_pause() == 0);
    recorder_fmTxBlock(input, REC_FRAME_SAMPLES);
    recorder_fmTxEnd();
    recorder_stop();
    f.stopRecorder();

    const auto paths = recordingPaths();
    REQUIRE(paths.size() == 2);
    for (const auto &path : paths) {
        const auto bytes = readRecording(path.c_str());
        struct recHeader hdr;
        REQUIRE(recFile_parseHeader(bytes.data(), bytes.size(), &hdr) == 0);
        REQUIRE(hdr.samples == REC_FRAME_SAMPLES);
        REQUIRE(hdr.dataBytes == IMA_ADPCM_BLOCK_BYTES);
    }
}

TEST_CASE("ADPCM playback and send stop at WAV fact", "[recorder][adpcm]")
{
    RecorderFixture f;
    f.start();
    struct recHeader hdr = {};
    hdr.format = REC_FORMAT_ADPCM;
    hdr.rate = REC_RATE_8K;
    hdr.dataBytes = 500 * IMA_ADPCM_BLOCK_BYTES;
    hdr.samples = 1;
    uint8_t header[REC_HEADER_MAX];
    const size_t size = recFile_writeHeader(&hdr, header);
    struct imaAdpcm encoder;
    const int16_t sample = 1234;
    imaAdpcm_encodeReset(&encoder);
    REQUIRE(imaAdpcm_encode(&encoder, &sample, 1) == 1);
    REQUIRE(imaAdpcm_finish(&encoder) == 1);

    REQUIRE(fs_mkdir(REC_DIR) == 0);
    struct fsFile *file;
    REQUIRE(fs_open(&file, REC_DIR "/fact.wav",
                    FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(file, header, size) == (int)size);
    for (size_t i = 0; i < 500; i++)
        REQUIRE(fs_write(file, encoder.block, IMA_ADPCM_BLOCK_BYTES)
                == IMA_ADPCM_BLOCK_BYTES);
    REQUIRE(fs_close(file) == 0);

    REQUIRE(recorder_play(REC_DIR "/fact.wav") == 0);
    bool playing = false;
    bool finished = false;
    for (unsigned i = 0; i < 3000; i++) {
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
    REQUIRE(playing);
    REQUIRE(finished);

    REQUIRE(recorder_send(REC_DIR "/fact.wav") == 0);
    for (unsigned i = 0; (i < 3000) && !recorder_sending(); i++)
        SDL_Delay(1);
    REQUIRE(recorder_sending());
    int16_t output[REC_FRAME_SAMPLES];
    REQUIRE(recorder_fmTxSamples(output, REC_FRAME_SAMPLES));
    REQUIRE(output[0] == sample);
    for (size_t i = 1; i < REC_FRAME_SAMPLES; i++)
        REQUIRE(output[i] == 0);
    REQUIRE_FALSE(recorder_fmTxSamples(output, REC_FRAME_SAMPLES));
}
