/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/voice_words.h"

/*
 * The word file of the repository on the Linux NVM table: the volume on the
 * emulated external flash, in a fresh directory.
 */
static const std::string WORD_FILE = std::string(VOICE_FILES_DIR)
                                   + "/voicewords.vpw";

static std::vector<char> readWordFile()
{
    std::ifstream in(WORD_FILE, std::ios::binary);
    REQUIRE(in.good());
    return { std::istreambuf_iterator<char>(in), {} };
}

static void setup()
{
    char dir[] = "/tmp/openrtx_words_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    REQUIRE(setenv("XDG_STATE_HOME", dir, 1) == 0);
    nvm_init();
    REQUIRE(fs_format() == 0);
}

static void cleanup()
{
    voiceWords_close();
    fs_unmount();
    nvm_terminate();
}

static void put(const std::vector<char> &data)
{
    struct fsFile *file;
    const int ret = fs_mkdir("/voice");
    REQUIRE(((ret == 0) || (ret == -EEXIST)));
    REQUIRE(
        fs_open(&file, VOICE_WORDS_PATH, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC)
        == 0);
    REQUIRE(fs_write(file, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(file) == 0);
}

static int find(const char *word, struct voiceWordClip *clip)
{
    return voiceWords_find(word, strlen(word), clip);
}

TEST_CASE("Word file finds its words", "[voice]")
{
    const std::vector<char> data = readWordFile();
    struct voiceWordClip clip;

    setup();
    put(data);
    REQUIRE(voiceWords_open() == 0);
    REQUIRE(voiceWords_open() == -EBUSY);

    for (const char *word : { "0", "zvei1", "Squelch", "TX", "recorder's" }) {
        REQUIRE(find(word, &clip) == 0);
        REQUIRE(clip.length > 0);
        REQUIRE((clip.length % 8) == 0);
        REQUIRE((clip.offset + clip.length) <= data.size());

        char frame[8];
        REQUIRE(voiceWords_read(clip.offset, frame, sizeof(frame)) == 0);
        REQUIRE(memcmp(frame, &data[clip.offset], sizeof(frame)) == 0);
    }

    REQUIRE(find("squelc", &clip) == -ENOENT);
    REQUIRE(find("abcdefghijklmnopqrstuvwxyz", &clip) == -ENOENT);
    REQUIRE(voiceWords_read(data.size(), &clip, 8) == -EIO);
    voiceWords_close();
    REQUIRE(find("tx", &clip) == -ENODEV);
    cleanup();
}

TEST_CASE("Word file that is missing or bad is refused", "[voice]")
{
    std::vector<char> data = readWordFile();

    setup();
    REQUIRE(voiceWords_open() == -ENODEV);

    data[4]++;
    put(data);
    REQUIRE(voiceWords_open() == -EIO);
    data[4]--;
    data.resize(100);
    put(data);
    REQUIRE(voiceWords_open() == -EIO);

    fs_unmount();
    REQUIRE(voiceWords_open() == -ENODEV);
    cleanup();
}
