/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <vector>
#ifdef VP_USE_FILESYSTEM
#include <cstdio>
#include <unistd.h>
#endif

extern "C" {
#include "interfaces/keyboard.h"
}

#include "core/audio_codec.h"
#include "core/audio_path.h"
#include "core/fs.h"
#include "core/state.h"
#include "core/voicePrompts.h"
#include "core/voice_words.h"

#ifndef VP_USE_FILESYSTEM
static constexpr size_t TOC_SIZE = 350;
static constexpr size_t DATA_START = 8 + TOC_SIZE * sizeof(uint32_t) + 7;
static constexpr size_t BLOB_SIZE = DATA_START + 16;
static_assert(BLOB_SIZE == 1431, "Update the assembler end symbol");

extern "C" {
uint8_t testVpBlob[BLOB_SIZE];
extern unsigned char *vpData;
}

asm(".global _vpdata_start\n"
    ".set _vpdata_start, testVpBlob\n"
    ".global _vpdata_end\n"
    ".set _vpdata_end, testVpBlob + 1431\n");
#endif

extern "C" {
state_t state;
}

static long long tick;
static bool pathOpen;
static unsigned int frames;
static uint8_t lastFrame[8];
static std::vector<uint8_t> played; ///< First byte of each frame.

extern "C" keyboard_t kbd_getKeys()
{
    return 0;
}
extern "C" bool platform_getPttStatus()
{
    return false;
}
extern "C" void platform_beepStart(uint16_t)
{
}
extern "C" void platform_beepStop()
{
}
extern "C" long long getTick()
{
    return tick;
}
extern "C" void codec_init()
{
}
extern "C" void codec_terminate()
{
}
extern "C" bool codec_startDecode(pathId)
{
    return true;
}
extern "C" void codec_stop(pathId)
{
}
extern "C" int codec_pushFrame(const uint8_t *frame, bool)
{
    memcpy(lastFrame, frame, sizeof(lastFrame));
    frames++;
    played.push_back(frame[0]);
    return 0;
}
extern "C" pathId audioPath_request(AudioSource, AudioSink, AudioPriority)
{
    pathOpen = true;
    return 1;
}
extern "C" PathStatus audioPath_getStatus(pathId)
{
    return pathOpen ? PATH_OPEN : PATH_CLOSED;
}
extern "C" void audioPath_release(pathId)
{
    pathOpen = false;
}

#ifndef VP_USE_FILESYSTEM
static void put32(const size_t offset, const uint32_t value)
{
    memcpy(testVpBlob + offset, &value, sizeof(value));
}

static void setup()
{
    memset(testVpBlob, 0, sizeof(testVpBlob));
    put32(0, 0x5056);
    put32(4, 0x1000);
    put32(8 + sizeof(uint32_t), 8);
    for (size_t i = 0; i < 8; i++)
        testVpBlob[DATA_START + i] = i + 1;
    vpData = testVpBlob;
    tick = 1;
    pathOpen = false;
    frames = 0;
    state.settings.vpLevel = vpHigh;
    vp_flush();
}
#endif

/*
 * No volume: the prompts come from the image or the working directory.
 */
int fs_open(struct fsFile **, const char *, const uint8_t)
{
    return -ENODEV;
}

int fs_close(struct fsFile *)
{
    return 0;
}

int fs_read(struct fsFile *, void *, const size_t)
{
    return -EIO;
}

int fs_seek(struct fsFile *, const uint32_t)
{
    return -EIO;
}

/*
 * A word file with "tx" and "it's": their clips are at 1000 and 2000, one
 * frame each, whose first byte is the high byte of its offset.
 */
static bool wordsOpen;
static bool wordsMissing;

int voiceWords_open(void)
{
    if (wordsMissing)
        return -ENODEV;

    wordsOpen = true;
    return 0;
}

void voiceWords_close(void)
{
    wordsOpen = false;
}

int voiceWords_find(const char *word, const size_t len, struct voiceClip *clip)
{
    if ((len == 2) && (memcmp(word, "TX", len) == 0))
        clip->offset = 1000;
    else if ((len == 4) && (memcmp(word, "it's", len) == 0))
        clip->offset = 2000;
    else
        return -ENOENT;

    clip->length = 8;
    return 0;
}

int voiceWords_read(const uint32_t offset, void *buf, const size_t len)
{
    memset(buf, 0, len);
    *static_cast<uint8_t *>(buf) = offset >> 8;
    return 0;
}

static void play(const uint16_t prompt)
{
    vp_queuePrompt(prompt);
    vp_play();
    tick += 51;
    vp_tick();
}

#ifndef VP_USE_FILESYSTEM
TEST_CASE("Embedded voice prompts read their table from the image",
          "[voice][memory]")
{
    setup();
    vp_init();
    play(0);
    REQUIRE(frames == 1);
    REQUIRE(memcmp(lastFrame, testVpBlob + DATA_START, 8) == 0);

    vp_flush();
    put32(8, 8);
    put32(12, 16);
    testVpBlob[DATA_START + 8] = 42;
    play(0);
    REQUIRE(frames == 2);
    REQUIRE(lastFrame[0] == 42);
    vp_terminate();
}

TEST_CASE("Embedded voice prompts accept an unaligned image", "[voice][memory]")
{
    setup();
    memmove(testVpBlob + 1, testVpBlob, BLOB_SIZE - 1);
    vpData = testVpBlob + 1;
    vp_init();
    play(0);
    REQUIRE(frames == 1);
    REQUIRE(lastFrame[0] == 1);
    vp_terminate();
}

TEST_CASE("Embedded voice prompt failure and lifetime paths", "[voice][memory]")
{
    setup();
    SECTION("Invalid header falls back to beeps")
    {
        put32(0, 0);
        vp_init();
        REQUIRE(state.settings.vpLevel == vpBeep);
        vp_terminate();
    }
    SECTION("Truncated image does not start a prompt")
    {
        vpData = testVpBlob + BLOB_SIZE - 4;
        vp_init();
        play(0);
        REQUIRE(frames == 0);
        vp_terminate();
    }
    SECTION("Truncated table falls back to beeps")
    {
        vpData = testVpBlob + BLOB_SIZE - 16;
        const uint32_t magic = 0x5056;
        const uint32_t version = 0x1000;
        memcpy(vpData, &magic, sizeof(magic));
        memcpy(vpData + sizeof(magic), &version, sizeof(version));
        vp_init();
        REQUIRE(state.settings.vpLevel == vpBeep);
        play(0);
        REQUIRE(frames == 0);
        vp_terminate();
    }
    SECTION("Bad offsets and indices do not read outside the image")
    {
        vp_init();
        put32(8, 1000);
        put32(12, 1008);
        play(0);
        REQUIRE(frames == 1);
        const uint8_t silence[8] = {};
        REQUIRE(memcmp(lastFrame, silence, sizeof(silence)) == 0);
        vp_flush();
        put32(8, 16);
        put32(12, 8);
        play(0);
        REQUIRE(frames == 1);
        vp_flush();
        play(TOC_SIZE - 1);
        REQUIRE(frames == 1);
        vp_terminate();
    }
    SECTION("Termination cancels a delayed start and supports reinitialization")
    {
        vp_init();
        vp_queuePrompt(0);
        vp_play();
        vp_terminate();
        REQUIRE_FALSE(vp_sequenceNotEmpty());
        tick += 51;
        vp_tick();
        REQUIRE(frames == 0);
        vp_flush();
        play(0);
        REQUIRE(frames == 0);
        vp_flush();
        vp_init();
        play(0);
        REQUIRE(frames == 1);
        vp_terminate();
    }
}

/*
 * Make a prompt last one frame, whose first byte is 1; setup() leaves only
 * PROMPT_SILENCE with one.
 */
static void setPrompt(const size_t prompt)
{
    put32(8 + (prompt * sizeof(uint32_t)), 0);
    put32(8 + ((prompt + 1) * sizeof(uint32_t)), 8);
}

static std::vector<uint8_t> readAloud(const char *text)
{
    played.clear();
    REQUIRE(vp_readText(text) == 0);
    tick += 51;
    vp_tick();
    return played;
}

using Frames = std::vector<uint8_t>;
static constexpr uint8_t CLIP_TX = 3;  ///< 1000 / 256.
static constexpr uint8_t CLIP_ITS = 7; ///< 2000 / 256.

TEST_CASE("Text is read aloud word by word", "[voice]")
{
    setup();
    wordsMissing = false;
    vp_flush();
    vp_init();

    SECTION("Words, after a silence that starts the queue")
    {
        REQUIRE(readAloud("TX it's") == Frames{ 1, CLIP_TX, CLIP_ITS });
        REQUIRE_FALSE(wordsOpen);
        REQUIRE_FALSE(vp_isPlaying());
    }
    SECTION("Punctuation is a pause")
    {
        REQUIRE(readAloud("TX\nTX")
                == Frames{ 1, CLIP_TX, 1, 1, 1, 1, 1, 1, CLIP_TX });
        REQUIRE(readAloud("TX/TX") == Frames{ 1, CLIP_TX, 1, 1, 1, CLIP_TX });
    }
    SECTION("Keys and signs of numbers are spoken")
    {
        setPrompt(PROMPT_STAR);
        REQUIRE(readAloud("* TX") == Frames{ 1, 1, CLIP_TX });
        setPrompt(PROMPT_MINUS);
        REQUIRE(readAloud("-5 TX") == Frames{ 1, 1, CLIP_TX });
        setPrompt(PROMPT_POINT);
        REQUIRE(readAloud("2.5 TX") == Frames{ 1, 1, CLIP_TX });
    }
    SECTION("A word without a clip is spelled")
    {
        setPrompt(PROMPT_B);
        REQUIRE(readAloud("abBa TX") == Frames{ 1, 1, 1, CLIP_TX });
    }
    SECTION("Queued prompts come first")
    {
        vp_queuePrompt(PROMPT_SILENCE);
        vp_queuePrompt(PROMPT_SILENCE);
        REQUIRE(readAloud("TX") == Frames{ 1, 1, CLIP_TX });
    }
    SECTION("Stopping closes the word file and forgets the text")
    {
        REQUIRE(vp_readText("TX") == 0);
        REQUIRE(wordsOpen);
        vp_stop();
        REQUIRE_FALSE(wordsOpen);
        REQUIRE_FALSE(vp_sequenceNotEmpty());
    }
    SECTION("No word file, or no speech")
    {
        wordsMissing = true;
        REQUIRE(vp_readText("TX") == -ENODEV);
        wordsMissing = false;
        state.settings.vpLevel = vpBeep;
        REQUIRE(vp_readText("TX") == -EPERM);
        REQUIRE_FALSE(wordsOpen);
    }

    vp_terminate();
}

#else
TEST_CASE("Filesystem voice prompts survive missing file and reinitialization",
          "[voice][memory]")
{
    state.settings.vpLevel = vpHigh;
    tick = 1;
    frames = 0;
    pathOpen = false;
    vp_flush();

    REQUIRE(chdir("tests") == 0);
    vp_init();
    play(0);
    REQUIRE(frames == 0);
    vp_terminate();
    REQUIRE(state.settings.vpLevel == vpBeep);
    state.settings.vpLevel = vpHigh;
    REQUIRE(chdir("..") == 0);
    vp_flush();

    FILE *file = fopen("voiceprompts.vpc", "rb");
    REQUIRE(file != nullptr);
    uint32_t start;
    uint32_t end;
    REQUIRE(fseek(file, 8, SEEK_SET) == 0);
    REQUIRE(fread(&start, sizeof(start), 1, file) == 1);
    REQUIRE(fread(&end, sizeof(end), 1, file) == 1);
    REQUIRE(end >= start + 8);
    const uint32_t last = start + ((end - start) / 8 - 1) * 8;
    REQUIRE(fseek(file, 8 + 350 * 4 + 7 + last, SEEK_SET) == 0);
    uint8_t expected[8];
    REQUIRE(fread(expected, sizeof(expected), 1, file) == 1);
    REQUIRE(fclose(file) == 0);

    for (size_t i = 0; i < 2; i++) {
        vp_init();
        play(0);
        REQUIRE(frames == (i + 1) * ((end - start) / 8));
        REQUIRE(memcmp(lastFrame, expected, sizeof(expected)) == 0);
        vp_terminate();
        vp_flush();
    }
}
#endif
