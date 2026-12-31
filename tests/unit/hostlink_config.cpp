/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/hostlink_config.h"
#include "core/state.h"

static bool transmitting;

extern "C" bool __wrap_rtx_isTransmitting()
{
    return transmitting;
}

static int set(const std::string &text)
{
    const std::string arg = "\x04" + text;
    uint8_t resp[8];
    size_t respLen;

    return hostlink_configCommand((const uint8_t *)arg.data(), arg.size(), resp,
                                  &respLen);
}

static std::string line(const char *name, const char *value)
{
    return std::string(name) + '\0' + value;
}

TEST_CASE("One setting is set by its name", "[hostlink][config]")
{
    state.settings = default_settings;

    REQUIRE(set(line("brightness", "35")) == 0);
    REQUIRE(state.settings.brightness == 35);
    REQUIRE(set(line("ui.brightness", "40")) == 0);
    REQUIRE(state.settings.brightness == 40);
    REQUIRE(set(line("radio.callsign", "N0CALL")) == 0);
    REQUIRE(strcmp(state.settings.callsign, "N0CALL") == 0);
}

TEST_CASE("A wrong setting changes nothing", "[hostlink][config]")
{
    state.settings = default_settings;

    REQUIRE(set(line("no_such", "1")) == -ENOENT);
    REQUIRE(set(line("m17.brightness", "35")) == -ENOENT);
    REQUIRE(set(line(".brightness", "35")) == -ENOENT);
    REQUIRE(set(line("brightness", "x")) == -EINVAL);
    REQUIRE(set(line("brightness", "101")) == -ERANGE);
    REQUIRE(set("brightness") == -EINVAL);
    REQUIRE(set("") == -EINVAL);
    REQUIRE(set(line("brightness", "35") + '\0') == -EINVAL);
    REQUIRE(set(line("brightness", std::string(300, '1').c_str())) == -EINVAL);
    REQUIRE(memcmp(&state.settings, &default_settings, sizeof(settings_t))
            == 0);
}

TEST_CASE("Nothing is set while transmitting", "[hostlink][config]")
{
    state.settings = default_settings;

    transmitting = true;
    const int refused = set(line("brightness", "35"));
    const int unknown = set(line("no_such", "1"));
    transmitting = false;
    REQUIRE(refused == -EBUSY);
    REQUIRE(unknown == -ENOENT);
    REQUIRE(state.settings.brightness == default_settings.brightness);
    REQUIRE(set(line("brightness", "35")) == 0);
    REQUIRE(state.settings.brightness == 35);
}

/*
 * Send an operation and return the answer; its status goes to ret.
 */
static std::string send(const std::string &arg, int &ret)
{
    uint8_t resp[HOSTLINK_PROFILE_DIFF_MAX];
    size_t respLen;

    ret = hostlink_configCommand((const uint8_t *)arg.data(), arg.size(), resp,
                                 &respLen);
    return std::string((const char *)resp, respLen);
}

TEST_CASE("Settings profiles over the host link", "[hostlink][config]")
{
    char cwd[PATH_MAX];
    int ret;

    REQUIRE(getcwd(cwd, sizeof(cwd)) != nullptr);
    std::string dir = std::string(cwd) + "/hostlink_config_test_XXXXXX";
    REQUIRE(mkdtemp(&dir[0]) != nullptr);
    setenv("XDG_STATE_HOME", dir.c_str(), 1);
    nvm_init();
    REQUIRE(fs_format() == 0);

    state.settings = default_settings;
    state.settings.brightness = 40;
    state.settings.voxLevel = 2;
    send("\x05home", ret);
    REQUIRE(ret == 0);

    state.settings = default_settings;
    std::string diff = send(std::string("\x07\0\0home", 7), ret);
    REQUIRE(ret == 0);
    REQUIRE(diff.substr(0, 2) == std::string("\2\0", 2));
    REQUIRE(diff.find("\n!vox_level\n") != std::string::npos);
    diff = send(std::string("\x07\1\0home", 7), ret);
    REQUIRE(diff.substr(2) == "!vox_level\n");

    REQUIRE(send(std::string("\x06\0home", 6), ret)
            == std::string("\1\0\1\0\0\0", 6));
    REQUIRE(state.settings.brightness == 40);
    REQUIRE(state.settings.voxLevel == 0);
    send("\x06\x01home", ret);
    REQUIRE(state.settings.voxLevel == 2);

    transmitting = true;
    send("\x06\x01home", ret);
    transmitting = false;
    REQUIRE(ret == -EBUSY);
    send("\x06\x01none", ret);
    REQUIRE(ret == -ENOENT);
    send("\x05../a", ret);
    REQUIRE(ret == -EINVAL);
    send("\x06", ret);
    REQUIRE(ret == -EINVAL);
}
