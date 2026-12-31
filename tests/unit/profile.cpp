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
#include "core/profile.h"
#include "core/settings_table.h"

/*
 * A fresh volume of the emulated external flash.
 */
static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char cwd[PATH_MAX];
        REQUIRE(getcwd(cwd, sizeof(cwd)) != nullptr);
        std::string dir = std::string(cwd) + "/profile_test_XXXXXX";
        REQUIRE(mkdtemp(&dir[0]) != nullptr);
        setenv("XDG_STATE_HOME", dir.c_str(), 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static std::string readFile(const char *path)
{
    struct fsFile *file;
    std::string text;
    char buf[128];
    int count;

    REQUIRE(fs_open(&file, path, FS_O_READ) == 0);
    while ((count = fs_read(file, buf, sizeof(buf))) > 0)
        text.append(buf, static_cast<size_t>(count));
    REQUIRE(fs_close(file) == 0);
    return text;
}

static void writeFile(const char *path, const std::string &text)
{
    struct fsFile *file;

    fs_mkdir("/config");
    fs_mkdir(PROFILE_DIR);
    REQUIRE(fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(file, text.data(), text.size())
            == static_cast<int>(text.size()));
    REQUIRE(fs_close(file) == 0);
}

static uint8_t rule(const char *name)
{
    const uint16_t id = settings_find(name, strlen(name));

    INFO(name);
    REQUIRE(id < SETTING_COUNT);
    return profile_rule(id);
}

TEST_CASE("A profile never holds secrets or calibration", "[profile]")
{
    for (const char *name :
         { "pin", "net_password", "standby_pin", "msg_encrypt", "freq_trim",
           "battery_trim", "tx_low_trim", "rssi_offset_vhf", "chip_path",
           "dmr_tx_shift_100hz", "scan_skip", "dual_vfo_b" })
        REQUIRE(rule(name) == PROFILE_NEVER);

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        if ((settings_info(id)->flags & SETTING_SECRET) != 0)
            REQUIRE(profile_rule(id) == PROFILE_NEVER);
    }
}

TEST_CASE("What may transmit is asked for", "[profile]")
{
    for (const char *name : { "vox_level",
                              "aprs_beacon",
                              "aprs_move",
                              "aprs_smart",
                              "aprs_ack",
                              "aprs_digi",
                              "dmr_radio_check_reply",
                              "dmr_call_alert_ack",
                              "dmr_data_ack",
                              "dmr_ping_reply",
                              "dmr_emergency",
                              "dmr_roam_wake",
                              "dmr_position_tx",
                              "mesh_relay",
                              "mesh_ack",
                              "file_rx",
                              "script_boot",
                              "usb_net_tx",
                              "usb_sound_tx",
                              "kiss_tx",
                              "standby_tx",
                              "standby_start",
                              "parrot",
                              "gateway",
                              "remote_status",
                              "net_services",
                              "net_change",
                              "net_shell",
                              "net_chat",
                              "net_air",
                              "games_radio",
                              "msg_repeat",
                              "converter_tx",
                              "ptt_toggle",
                              "share_spare",
                              "roger_beep",
                              "mdc_tx",
                              "selcall_when",
                              "tone_search_tx",
                              "scan_ptt",
                              "dual_ptt",
                              "rec_fm_tx",
                              "key_f1" })
        REQUIRE(rule(name) == PROFILE_ASK);
    for (const char *name :
         { "tx_power_level", "tx_timer", "tx_timer_end", "tx_in_menus",
           "tx_own", "lock_ptt", "fm_admit", "dmr_admit", "script_tx",
           "script_tx_high_hz", "relay_time", "callsign", "dmr_id" })
        REQUIRE(rule(name) == PROFILE_ASK_ALWAYS);
    for (const char *name : { "brightness", "sql_dbm", "theme", "scan_resume",
                              "dual_watch", "tx_status", "rec_auto" })
        REQUIRE(rule(name) == PROFILE_FREE);
}

TEST_CASE("Names of profiles", "[profile]")
{
    char name[PROFILE_NAME_MAX + 1];

    REQUIRE(profile_nameOk("home-2_B", 8));
    REQUIRE(profile_nameOk("1234567890123456", 16));
    REQUIRE_FALSE(profile_nameOk("12345678901234567", 17));
    REQUIRE_FALSE(profile_nameOk("", 0));
    REQUIRE_FALSE(profile_nameOk("../sys", 6));

    REQUIRE(profile_fromFile(name, "home.ini"));
    REQUIRE(std::string(name) == "home");
    REQUIRE_FALSE(profile_fromFile(name, "home.txt"));
    REQUIRE_FALSE(profile_fromFile(name, ".ini"));
    REQUIRE_FALSE(profile_fromFile(name, "a.b.ini"));
}

TEST_CASE("A profile is saved, compared and switched to", "[profile]")
{
    freshVolume();
    settings_t home = default_settings;
    home.brightness = 20;
    home.voxLevel = 3;
    strcpy(home.pin, "1234");
    strcpy(home.callsign, "TEST1");
    REQUIRE(profile_save("home", &home) == 0);

    const std::string text = readFile("/config/profiles/home.ini");
    REQUIRE(text.find("\nbrightness = 20\n") != std::string::npos);
    REQUIRE(text.find("\ncallsign = \"TEST1\"\n") != std::string::npos);
    REQUIRE(text.find("\npin =") == std::string::npos);
    REQUIRE(text.find("1234") == std::string::npos);

    settings_t now = default_settings;
    strcpy(now.pin, "5678");
    settings_t wanted = now;
    struct textReport report;
    REQUIRE(profile_read("home", &wanted, &report) == 0);
    REQUIRE(report.skipped == 0);
    REQUIRE(profile_differs(SETTING_BRIGHTNESS, &now, &wanted));
    REQUIRE_FALSE(profile_asks(SETTING_BRIGHTNESS, &wanted));
    REQUIRE(profile_differs(SETTING_VOX_LEVEL, &now, &wanted));
    REQUIRE(profile_asks(SETTING_VOX_LEVEL, &wanted));
    REQUIRE_FALSE(profile_differs(SETTING_CONTRAST, &now, &wanted));

    struct profileResult result = profile_apply(&now, &wanted, false);
    REQUIRE(result.changed == 1);
    REQUIRE(result.left == 2);
    REQUIRE(now.brightness == 20);
    REQUIRE(now.voxLevel == 0);
    REQUIRE(std::string(now.callsign) == default_settings.callsign);

    result = profile_apply(&now, &wanted, true);
    REQUIRE(result.changed == 2);
    REQUIRE(result.left == 0);
    REQUIRE(now.voxLevel == 3);
    REQUIRE(std::string(now.callsign) == "TEST1");
    REQUIRE(std::string(now.pin) == "5678");
}

TEST_CASE("Switching off what transmits is not asked for", "[profile]")
{
    settings_t now = default_settings;
    settings_t wanted = default_settings;

    now.voxLevel = 4;
    now.tx_timer = 3;
    const struct profileResult result = profile_apply(&now, &wanted, false);
    REQUIRE(now.voxLevel == 0);
    // The timer limits: its default is none
    REQUIRE(now.tx_timer == 3);
    REQUIRE(result.changed == 1);
    REQUIRE(result.left == 1);
}

TEST_CASE("A profile of a few lines, with some refused", "[profile]")
{
    freshVolume();
    writeFile("/config/profiles/few.ini", "[ui]\nbrightness = 30\n"
                                          "pin = \"1111\"\nfreq_trim = 5\n"
                                          "contrast = 999\n"
                                          "[vfo_a]\nrx_hz = 145000000\n");
    settings_t wanted = default_settings;
    struct textReport report;

    REQUIRE(profile_read("few", &wanted, &report) == 0);
    REQUIRE(report.applied == 1);
    REQUIRE(report.skipped == 4);
    settings_t expected = default_settings;
    expected.brightness = 30;
    REQUIRE(memcmp(&wanted, &expected, sizeof(wanted)) == 0);

    REQUIRE(profile_remove("few") == 0);
    REQUIRE(profile_read("few", &wanted, nullptr) == -ENOENT);
    REQUIRE(profile_save("a/b", &wanted) == -EINVAL);
}
