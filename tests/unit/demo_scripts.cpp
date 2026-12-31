/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <string>
#include <vector>

#include "core/script.h"

static constexpr size_t LIST_MAX = 16;     ///< Of the screen of the scripts.
static constexpr size_t CODE_SMALL = 1536; ///< Heap is short in digital modes.
static constexpr size_t NAME_MAX_LEN = 23;

static std::vector<std::string> scriptsIn(const std::string &directory)
{
    std::vector<std::string> paths;
    DIR *dir = opendir(directory.c_str());

    REQUIRE(dir != nullptr);
    while (const struct dirent *entry = readdir(dir)) {
        const std::string name = entry->d_name;
        const size_t dot = name.rfind(".rtx");
        if ((dot == std::string::npos) || ((dot + 4) != name.size()))
            continue;
        REQUIRE(dot <= NAME_MAX_LEN);
        paths.push_back(directory + "/" + name);
    }
    closedir(dir);

    return paths;
}

static int readFile(void *ctx, void *buf, size_t len)
{
    return static_cast<int>(fread(buf, 1, len, static_cast<FILE *>(ctx)));
}

static void requireCompiles(const std::string &path)
{
    struct scriptProgram *program = nullptr;
    struct scriptError error = {};
    FILE *file = fopen(path.c_str(), "rb");

    REQUIRE(file != nullptr);
    const struct scriptSource source = { file, readFile };
    const int ret = script_compile(&source, &program, &error);
    fclose(file);

    INFO(path << ":" << error.line << ": "
              << ((error.text != nullptr) ? error.text : ""));
    REQUIRE(ret == 0);
    CHECK(program->len <= CODE_SMALL);
    free(program);
}

TEST_CASE("The scripts of the demo compile and stay small", "[script][demo]")
{
    const auto scripts = scriptsIn(DEMO_DIR "/scripts");

    CHECK(scripts.size() > 0);
    CHECK(scripts.size() <= LIST_MAX);
    for (const std::string &path : scripts)
        requireCompiles(path);
}

TEST_CASE("The page scripts of the demo compile and stay small",
          "[script][demo]")
{
    const auto scripts = scriptsIn(DEMO_DIR "/www/demo");

    CHECK(scripts.size() > 0);
    for (const std::string &path : scripts)
        requireCompiles(path);
}
