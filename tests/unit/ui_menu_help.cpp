/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <string>
#include <strings.h>

#include "core/state.h"
#include "core/voicePrompts.h"
#include "ui/ui_strings.h"

extern "C" {
#include "ui/ui_default.h"
#include "ui/ui_games.h"
}

static constexpr uint8_t ENTRIES_MAX = 60;

/**
 * Every entry of a menu opens a page with a text of its own.
 */
static void checkMenu(ui_state_t &ui, uint8_t screen)
{
    uint8_t index = 0;

    for (; index < ENTRIES_MAX; index++) {
        ui.menu_selected = index;
        if (_ui_menuEntryHelp(&ui, screen) == -ENOENT)
            break;

        REQUIRE(_ui_helpText() != nullptr);
        const std::string page = _ui_helpText();
        const size_t end = page.find('\n');
        INFO("screen " << int(screen) << ": " << page.substr(0, end));
        CHECK(page.substr(end + 1) != currentLanguage->noHelp);
        _ui_helpClose();
    }
    CHECK(index > 0);
    CHECK(index < ENTRIES_MAX);
}

TEST_CASE("Every menu entry has a help text", "[ui][help]")
{
    static ui_state_t ui;

    state.settings.vpLevel = vpNone;
    ui_init();
    ui.radio_section = RADIO_SECTION_LIST;

    SECTION("Menus")
    {
        const uint8_t screens[] = {
            MENU_TOP,
            MENU_SETTINGS,
            MENU_BACKUP_RESTORE,
            MENU_INFO,
            SETTINGS_DISPLAY,
            SETTINGS_GPS,
            SETTINGS_RADIO,
            SETTINGS_M17,
            SETTINGS_RTTY,
            SETTINGS_POCSAG,
            SETTINGS_FM,
            SETTINGS_SCOPE,
            SMS_COMPOSE,
            SETTINGS_ACCESSIBILITY,
        };
        for (const uint8_t screen : screens)
            checkMenu(ui, screen);
    }

    SECTION("Sections of Settings > Radio")
    {
        for (uint8_t i = 0; i < _ui_radioCount(&ui); i++) {
            ui_state_t section = ui;
            section.radio_section = i;
            checkMenu(section, SETTINGS_RADIO);
        }
    }
}

/**
 * Walk a list with the key DOWN until its first entry comes again.
 */
template <typename Key>
static size_t walk(uint8_t screen, Key key)
{
    static ui_state_t ui;
    std::string first;

    for (size_t i = 0; i < ENTRIES_MAX; i++) {
        REQUIRE(_ui_menuEntryHelp(&ui, screen) == 0);
        const std::string page = _ui_helpText();
        _ui_helpClose();
        if (page == first)
            return i;
        if (i == 0)
            first = page;
        key(KEY_DOWN);
        key(0);
    }

    return 0;
}

TEST_CASE("Every tool and game has a help text", "[ui][help]")
{
    state.settings.vpLevel = vpNone;
    ui_init();

    const auto tool = [](uint32_t keys) {
        kbd_msg_t msg = {};
        bool home = false;
        msg.keys = keys;
        _ui_toolsKey(msg, &home);
    };
    REQUIRE(_ui_toolsEnter() == 0);
    CHECK(walk(TOOLS, tool) > 10);

    // More tools
    for (int i = 0; i < ENTRIES_MAX; i++) {
        static ui_state_t ui;
        REQUIRE(_ui_menuEntryHelp(&ui, TOOLS) == 0);
        const bool found = strncasecmp(_ui_helpText(), "More tools", 10) == 0;
        _ui_helpClose();
        if (found)
            break;
        tool(KEY_DOWN);
        tool(0);
    }
    tool(KEY_ENTER);
    tool(0);
    CHECK(walk(TOOLS, tool) > 8);
    _ui_toolsExit();

    REQUIRE(_ui_gamesEnter() == 0);
    CHECK(walk(GAMES,
               [](uint32_t keys) {
                   kbd_msg_t msg = {};
                   msg.keys = keys;
                   _ui_gamesKey(msg);
               })
          == 10);
    _ui_gamesExit();
}
