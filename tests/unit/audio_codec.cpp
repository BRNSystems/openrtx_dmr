/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <SDL2/SDL.h>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cstring>
#include <thread>
#include "core/audio_codec.h"
#include "core/dmr_codec.h"
#include "core/memory_profiling.h"

static thread_local bool codecThread;
static std::atomic<unsigned int> codecFinishes;

extern "C" {
unsigned int getStackSize()
{
    return 0;
}
unsigned int getAbsoluteFreeStack()
{
    return 0;
}
unsigned int getCurrentFreeStack()
{
    return 0;
}
unsigned int getHeapSize()
{
    return 0;
}
unsigned int getAbsoluteFreeHeap()
{
    return 0;
}
unsigned int getCurrentFreeHeap()
{
    return 0;
}
void memprof_registerThread(const char *name)
{
    codecThread = (std::strcmp(name, "c2 dec") == 0)
               || (std::strcmp(name, "c2 enc") == 0)
               || (std::strcmp(name, "ambe dec") == 0)
               || (std::strcmp(name, "ambe enc") == 0);
}
void memprof_finishThread()
{
    if (codecThread)
        ++codecFinishes;
}
size_t memprof_threadStacks(struct threadStack *, size_t)
{
    return 0;
}
}

static int vocoderInit()
{
    return 0;
}

static void vocoderReset()
{
}

static void vocoderTerminate()
{
}

static void vocoderEncode(int16_t *pcm, uint8_t *frame)
{
    std::memset(frame, pcm[0], DMR_VOICE_FRAME_BYTES);
}

static void vocoderDecode(const uint8_t *frame, int16_t *pcm)
{
    for (int i = 0; i < VOCODER_FRAME_SAMPLES; i++)
        pcm[i] = frame[0];
}

static const struct vocoder_ops vocoder = {
    vocoderInit, vocoderReset, vocoderTerminate, vocoderEncode, vocoderDecode,
};

/**
 * Wait for the codec queue of a path to empty.
 *
 * @param path: audio path of the decoding operation.
 * @return true if the queue emptied within one second.
 */
static bool waitQueueEmpty(const pathId path)
{
    for (int i = 0; i < 1000; i++) {
        if (codec_queueEmpty(path))
            return true;

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    return false;
}

TEST_CASE("Codec queue empties as the decoded frames play", "[codec]")
{
    const unsigned int finishes = codecFinishes.load();
    // The speaker is an SDL stream: the dummy driver plays it in real time
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    REQUIRE(SDL_InitSubSystem(SDL_INIT_AUDIO) == 0);

    codec_init();
    pathId path = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
    REQUIRE(path > 0);
    REQUIRE(codec_queueEmpty(path));
    REQUIRE(codec_startDecode(path));

    // Push past the queue size, so the decoder is paced by playback
    const uint8_t frame[8] = { 0 };
    for (int i = 0; i < 8; i++)
        REQUIRE(codec_pushFrame(frame, true) == 0);

    REQUIRE_FALSE(codec_queueEmpty(path));
    REQUIRE(codec_queueEmpty(path + 1));
    REQUIRE(waitQueueEmpty(path));

    // Frames left behind by a stop are not queued for that path anymore
    for (int i = 0; i < 4; i++)
        REQUIRE(codec_pushFrame(frame, false) == 0);

    codec_stop(path);
    REQUIRE(codecFinishes.load() == finishes + 1);
    REQUIRE(codec_queueEmpty(path));

    audioPath_release(path);
    codec_terminate();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

TEST_CASE("Codec snapshots its stack if stream startup fails", "[codec]")
{
    const unsigned int finishes = codecFinishes.load();
    codec_init();
    const pathId path = audioPath_request(SOURCE_MCU, SINK_MCU, PRIO_RX);
    REQUIRE(path > 0);

    // Neither MCU endpoint has a stream driver.
    SECTION("decoder")
    {
        codec_startDecode(path);
    }
    SECTION("encoder")
    {
        codec_startEncode(path);
    }
    for (int i = 0; (i < 1000) && (codecFinishes.load() == finishes); i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    REQUIRE(codecFinishes.load() == finishes + 1);

    audioPath_release(path);
    codec_terminate();
}

TEST_CASE("DMR codec snapshots its stack if stream startup fails", "[codec]")
{
    const unsigned int finishes = codecFinishes.load();
    REQUIRE(dmrCodec_init(&vocoder) == 0);
    const pathId path = audioPath_request(SOURCE_MCU, SINK_MCU, PRIO_RX);
    REQUIRE(path > 0);

    SECTION("decoder")
    {
        REQUIRE(dmrCodec_startDecode(path) == 0);
    }
    SECTION("encoder")
    {
        REQUIRE(dmrCodec_startEncode(path) == 0);
    }
    dmrCodec_stop();
    REQUIRE(codecFinishes.load() == finishes + 1);

    audioPath_release(path);
    dmrCodec_terminate();
}

static std::atomic<int> pipeIn;
static std::atomic<int> pipeOut;
static std::atomic<bool> pipeRoom;
static std::atomic<bool> pipeOrdered;
static constexpr int PIPE_FRAMES = 20;

static int pipeReadPcm(void *in)
{
    if (pipeIn == PIPE_FRAMES)
        return -ENODATA;
    // Now and then nothing is ready
    static bool again;
    again = !again;
    if (again)
        return -EAGAIN;
    static_cast<int16_t *>(in)[0] = ++pipeIn;
    return 0;
}

static int pipeReadFrame(void *in)
{
    if (pipeIn == PIPE_FRAMES)
        return -ENODATA;
    static_cast<uint8_t *>(in)[0] = ++pipeIn;
    return 0;
}

static bool pipeWriteFrame(const void *out)
{
    if (!pipeRoom)
        return false;
    const auto *frame = static_cast<const uint8_t *>(out);
    if (frame[DMR_VOICE_FRAME_BYTES - 1] != ++pipeOut)
        pipeOrdered = false;
    return true;
}

static bool pipeWritePcm(const void *out)
{
    const auto *pcm = static_cast<const int16_t *>(out);
    if (pcm[VOCODER_FRAME_SAMPLES - 1] != ++pipeOut)
        pipeOrdered = false;
    return true;
}

static void pipeReset(const bool room)
{
    pipeIn = 0;
    pipeOut = 0;
    pipeRoom = room;
    pipeOrdered = true;
}

static bool pipeEnds()
{
    for (int i = 0; (i < 2000) && (pipeOut < PIPE_FRAMES); i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return pipeOut == PIPE_FRAMES;
}

TEST_CASE("DMR codec pipes frames in order", "[codec][pipe]")
{
    const struct codecPipe enc = { pipeReadPcm, pipeWriteFrame, false };
    const struct codecPipe dec = { pipeReadFrame, pipeWritePcm, true };

    REQUIRE(dmrCodec_startPipe(&enc) == -EPERM);
    REQUIRE(dmrCodec_init(&vocoder) == 0);

    pipeReset(true);
    REQUIRE(dmrCodec_startPipe(&enc) == 0);
    REQUIRE(pipeEnds());
    REQUIRE(pipeOrdered);
    dmrCodec_stopPipe();
    REQUIRE_FALSE(dmrCodec_running());

    pipeReset(true);
    REQUIRE(dmrCodec_startPipe(&dec) == 0);
    REQUIRE(pipeEnds());
    REQUIRE(pipeOrdered);

    // Stopped with no room for its output
    pipeReset(false);
    REQUIRE(dmrCodec_startPipe(&enc) == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    REQUIRE(pipeOut == 0);
    dmrCodec_terminate();
    REQUIRE_FALSE(dmrCodec_running());
}

TEST_CASE("Codec2 pipe keeps the codec until stopped", "[codec][pipe]")
{
    const struct codecPipe enc = { pipeReadPcm, pipeWriteFrame, false };
    uint8_t frame[8] = { 0 };

    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    REQUIRE(SDL_InitSubSystem(SDL_INIT_AUDIO) == 0);
    codec_init();
    const pathId path = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
    REQUIRE(path > 0);

    // Takes over from a decoder, then nobody takes over from it
    pipeReset(false);
    REQUIRE(codec_startDecode(path));
    REQUIRE(codec_startPipe(&enc));
    REQUIRE_FALSE(codec_startDecode(path));
    REQUIRE(codec_popFrame(frame, true) == -EPERM);
    REQUIRE(codec_pushFrame(frame, true) == -EPERM);
    codec_stop(path);
    REQUIRE(codec_running());
    codec_stopPipe();
    REQUIRE_FALSE(codec_running());

    // Then the path has it again, and stopPipe() leaves that alone
    REQUIRE(codec_startDecode(path));
    codec_stopPipe();
    REQUIRE(codec_running());
    codec_stop(path);

    audioPath_release(path);
    codec_terminate();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
