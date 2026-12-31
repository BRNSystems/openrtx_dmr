/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <string>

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

    return hostlink_configCommand((const uint8_t *)arg.data(), arg.size(),
                                  resp, &respLen);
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
