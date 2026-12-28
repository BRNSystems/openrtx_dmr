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
#include <unistd.h>
#include <vector>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/voicePrompts.h"
#include "core/voice_data.h"
#include "ui/ui_strings.h"

/*
 * The prompt file of the repository on the Linux NVM table: the volume on the
 * emulated external flash, in a fresh directory.
 */
static const std::string PROMPT_FILE = std::string(VOICE_FILES_DIR)
                                     + "/voiceprompts.vpc";

static std::vector<char> readPromptFile()
{
    std::ifstream in(PROMPT_FILE, std::ios::binary);
    REQUIRE(in.good());
    return { std::istreambuf_iterator<char>(in), {} };
}

static void setup()
{
    char dir[] = "/tmp/openrtx_vpc_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    REQUIRE(setenv("XDG_STATE_HOME", dir, 1) == 0);
    nvm_init();
    REQUIRE(fs_format() == 0);
}

static void cleanup()
{
    voiceData_close();
    fs_unmount();
    nvm_terminate();
}

static void put(const std::vector<char> &data)
{
    struct fsFile *file;
    const int ret = fs_mkdir("/voice");
    REQUIRE(((ret == 0) || (ret == -EEXIST)));
    REQUIRE(
        fs_open(&file, VOICE_DATA_PATH, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC)
        == 0);
    REQUIRE(fs_write(file, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(file) == 0);
}

TEST_CASE("Voice prompts are read from the volume", "[voice]")
{
    std::vector<char> data = readPromptFile();
    struct voiceClip clip;
    char frame[8];

    setup();
    put(data);
    REQUIRE(voiceData_open() == 0);
    REQUIRE(voiceData_open() == 0);

    REQUIRE(voiceData_find(PROMPT_0, &clip) == 0);
    REQUIRE(clip.length > 0);
    REQUIRE((clip.length % 8) == 0);
    REQUIRE(voiceData_read(clip.offset, frame, sizeof(frame)) == 0);
    REQUIRE(memcmp(frame, &data[clip.offset], sizeof(frame)) == 0);

    REQUIRE(voiceData_find(PROMPT_VOICE_NAME, &clip) == 0);
    REQUIRE((clip.offset + clip.length) == data.size());
    REQUIRE(voiceData_find(349, &clip) == -ENOENT);
    REQUIRE(voiceData_read(data.size(), frame, sizeof(frame)) == -EIO);

    voiceData_close();
    REQUIRE(voiceData_find(PROMPT_0, &clip) == -ENODEV);
    cleanup();
}

TEST_CASE("A volume's bad prompt file is not used", "[voice]")
{
    // Nor is there a voiceprompts.vpc to fall back to in this directory
    std::vector<char> data = readPromptFile();

    setup();
    REQUIRE(chdir("/tmp") == 0);
    REQUIRE(voiceData_open() == -ENODEV);

    data[4]++;
    put(data);
    REQUIRE(voiceData_open() == -ENODEV);
    data[4]--;
    data.resize(1000);
    put(data);
    REQUIRE(voiceData_open() == -ENODEV);

    // Found as soon as it is there
    put(readPromptFile());
    REQUIRE(voiceData_open() == 0);
    cleanup();
}
