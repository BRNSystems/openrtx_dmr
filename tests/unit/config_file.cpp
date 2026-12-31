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
#include <limits.h>
#include <string>
#include <unistd.h>

extern "C" {
#include "core/cps.h"
#include "core/dcs.h"
#include "core/state.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"
}
#include "core/channel_text.h"
#include "core/config_file.h"
#include "core/config_sync.h"
#include "core/fs.h"
#include "core/settings_table.h"

/*
 * What the user does while the file is read.
 */
static void (*meanwhile)() = nullptr;

extern "C" {
int __real_configFile_load(settings_t *settings, channel_t *vfo,
                           struct textReport *report);
int __wrap_configFile_load(settings_t *settings, channel_t *vfo,
                           struct textReport *report)
{
    const int ret = __real_configFile_load(settings, vfo, report);
    if (meanwhile != nullptr)
        meanwhile();
    return ret;
}
}

/*
 * settings.ini on a fresh volume of the emulated external flash.
 */
static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char cwd[PATH_MAX];
        REQUIRE(getcwd(cwd, sizeof(cwd)) != nullptr);
        char dir[PATH_MAX];
        REQUIRE(snprintf(dir, sizeof(dir), "%s/config_file_test_XXXXXX", cwd)
                < static_cast<int>(sizeof(dir)));
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static std::string readText(const char *path)
{
    struct fsFile *f;
    std::string text;
    char buf[128];
    int n;

    REQUIRE(fs_open(&f, path, FS_O_READ) == 0);
    while ((n = fs_read(f, buf, sizeof(buf))) > 0)
        text.append(buf, (size_t)n);
    REQUIRE(fs_close(f) == 0);

    return text;
}

static void writeText(const char *path, const std::string &text)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(f) == 0);
}

static size_t field(const char *name)
{
    const size_t f = chtext_find(name, strlen(name));
    REQUIRE(f < chtext_count());
    return f;
}

static int parse(channel_t *ch, const char *name, const char *value)
{
    return chtext_parse(ch, field(name), value, strlen(value));
}

static std::string format(const channel_t *ch, const char *name)
{
    char buf[CHTEXT_VALUE_MAX];

    chtext_format(ch, field(name), buf);
    return buf;
}

TEST_CASE("Settings sections and names", "[config]")
{
    const char name[] = "brightness = 3";

    REQUIRE(settings_find(name, 10) == SETTING_BRIGHTNESS);
    REQUIRE(settings_find(name, 9) == SETTING_COUNT);
    REQUIRE(settings_find("nothing", 7) == SETTING_COUNT);
    REQUIRE(settings_section(SETTING_BRIGHTNESS) == SECTION_UI);
    REQUIRE(settings_section(SETTING_SCAN_RESUME) == SECTION_SCAN);
    REQUIRE(settings_section(SETTING_DMR_ID) == SECTION_DMR);
    REQUIRE(settings_section(SETTING_ROGER_BEEP) == SECTION_FM);
    REQUIRE(settings_section(SETTING_CALLSIGN) == SECTION_RADIO);
    REQUIRE(std::string(settings_sectionName(SECTION_DUAL)) == "dual");
    REQUIRE(settings_sectionName(SECTION_COUNT) == nullptr);

    // Every setting has a section with a name
    for (uint16_t id = 0; id < SETTING_COUNT; id++)
        REQUIRE(settings_sectionName(settings_section(id)) != nullptr);
}

TEST_CASE("Channel fields as text", "[config]")
{
    channel_t ch = cps_getDefaultChannel();

    SECTION("FM tones")
    {
        REQUIRE(parse(&ch, "mode", "fm") == 0);
        REQUIRE(parse(&ch, "rx_tone", "88.5") == 0);
        REQUIRE(format(&ch, "rx_tone") == "88.5");
        REQUIRE(parse(&ch, "tx_tone", "100") == 0);
        REQUIRE(format(&ch, "tx_tone") == "100.0");
        REQUIRE(parse(&ch, "tx_tone", "D023I") == 0);
        REQUIRE(format(&ch, "tx_tone") == "D023I");
        REQUIRE(parse(&ch, "rx_tone", "off") == 0);
        REQUIRE(format(&ch, "rx_tone") == "off");
        REQUIRE(parse(&ch, "rx_tone", "88.4") == -ERANGE);
        REQUIRE(parse(&ch, "rx_tone", "D999N") == -EINVAL);
        REQUIRE(parse(&ch, "rx_tone", "D024N") == -ERANGE);
        REQUIRE(parse(&ch, "rx_tone", "8x") == -EINVAL);
        REQUIRE(format(&ch, "rx_cc") == "");
    }

    SECTION("Numbers, text and modes")
    {
        REQUIRE(parse(&ch, "rx_hz", "433500000") == 0);
        REQUIRE(ch.rx_frequency == 433500000);
        REQUIRE(parse(&ch, "rx_hz", "0") == -ERANGE);
        REQUIRE(parse(&ch, "rx_hz", "4335x") == -EINVAL);
        REQUIRE(parse(&ch, "rx_hz", "") == 0);
        REQUIRE(ch.rx_frequency == 433500000);
        REQUIRE(parse(&ch, "bandwidth_khz", "12.5") == 0);
        REQUIRE(ch.bandwidth == BW_12_5);
        REQUIRE(parse(&ch, "bandwidth_khz", "20") == -EINVAL);
        REQUIRE(parse(&ch, "name", "Home") == 0);
        REQUIRE(format(&ch, "name") == "Home");
        REQUIRE(parse(&ch, "name", "a very long name, longer than the field")
                == -ERANGE);

        REQUIRE(parse(&ch, "mode", "dmr") == 0);
        REQUIRE(ch.mode == OPMODE_DMR);
        REQUIRE(format(&ch, "timeslot") == "1");
        REQUIRE(parse(&ch, "timeslot", "2") == 0);
        REQUIRE(parse(&ch, "timeslot", "3") == -ERANGE);
        REQUIRE(parse(&ch, "rx_cc", "16") == -ERANGE);
        REQUIRE(format(&ch, "rx_tone") == "");
        REQUIRE(parse(&ch, "mode", "x") == -EINVAL);
        REQUIRE(chtext_find("rx", 2) == chtext_count());
    }
}

TEST_CASE("Settings file round trip", "[config]")
{
    freshVolume();

    settings_t s = default_settings;
    channel_t vfo = cps_getDefaultChannel();
    REQUIRE(configFile_load(&s, &vfo, nullptr) == -ENOENT);

    strcpy(s.callsign, "OM0AB \"x\"");
    s.brightness = 40;
    s.sqlDbm = -115;
    vfo.rx_frequency = 145500000;
    vfo.fm.txToneEn = 1;
    vfo.fm.txToneType = TONE_CTCSS;
    vfo.fm.txTone = 8;
    REQUIRE(configFile_save(&s, &vfo, nullptr) == 0);

    const std::string text = readText(CONFIG_SETTINGS_PATH);
    REQUIRE(text.find("\nbrightness = 40 ; ") != std::string::npos);
    REQUIRE(text.find("; Settings > Display > Brightness\n")
            != std::string::npos);
    REQUIRE(text.find("; 0 = Off, 1 = Moni+F1\n") != std::string::npos);
    REQUIRE(text.find("callsign = \"OM0AB \\\"x\\\"\"") != std::string::npos);
    REQUIRE(text.find("\n[vfo_a]\n") != std::string::npos);
    REQUIRE(text.find("rx_hz = 145500000") != std::string::npos);
    REQUIRE(text.find("tx_tone = 88.5") != std::string::npos);

    settings_t s2 = default_settings;
    channel_t vfo2 = cps_getDefaultChannel();
    struct textReport report;
    REQUIRE(configFile_load(&s2, &vfo2, &report) == 0);
    // On a failure, show the first refused line
    size_t at = 0;
    for (uint16_t n = 1; (n < report.firstBad) && (at != std::string::npos);
         n++)
        at = text.find('\n', at + 1);
    INFO(text.substr(at, text.find('\n', at + 1) - at));
    REQUIRE(report.skipped == 0);
    REQUIRE(report.applied > 100);
    REQUIRE(memcmp(&s, &s2, sizeof(s)) == 0);
    REQUIRE(vfo2.rx_frequency == 145500000);
    REQUIRE(vfo2.fm.txToneEn == 1);
    REQUIRE(vfo2.fm.txTone == 8);
}

TEST_CASE("A save that is stopped leaves the old file", "[config]")
{
    static int left;
    settings_t s = default_settings;
    const channel_t vfo = cps_getDefaultChannel();
    const auto stop = []() { return --left < 0; };

    freshVolume();
    s.brightness = 40;
    REQUIRE(configFile_save(&s, &vfo, nullptr) == 0);
    const std::string old = readText(CONFIG_SETTINGS_PATH);

    s.brightness = 60;
    for (const int lines : { 0, 1, 50, 1000 }) {
        left = lines;
        REQUIRE(configFile_save(&s, &vfo, stop) == -ECANCELED);
        REQUIRE(readText(CONFIG_SETTINGS_PATH) == old);
    }
    // Nothing stays open, and what is left does not matter
    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_mount() == 0);
    REQUIRE(readText(CONFIG_SETTINGS_PATH) == old);
    REQUIRE(configFile_save(&s, &vfo, nullptr) == 0);
    REQUIRE(readText(CONFIG_SETTINGS_PATH).find("\nbrightness = 60")
            != std::string::npos);
}

TEST_CASE("Settings file with bad lines", "[config]")
{
    freshVolume();
    REQUIRE(fs_mkdir(CONFIG_DIR) == 0);
    writeText(CONFIG_SETTINGS_PATH, "; comment\r\n"
                                    "[ui]\n"
                                    "brightness = 30   ; a comment\n"
                                    "contrast = 999999\n"
                                    "unknown_key = 1\n"
                                    "no equals sign\n"
                                    "  [radio]  \n"
                                    "callsign = \"AB1CD\"\n"
                                    "sql_dbm=-118\n"
                                    "[vfo_a]\n"
                                    "rx_hz = 430125000\n"
                                    "rx_tone = 78\n"
                                    "[vfo_b]\n"
                                    "tx_hz = 431000000\n"
                                    "dmr_id = \""
                                        + std::string(300, '1')
                                        + "\"\n"
                                          "name = \"unterminated");

    settings_t s = default_settings;
    channel_t vfo = cps_getDefaultChannel();
    struct textReport report;
    REQUIRE(configFile_load(&s, &vfo, &report) == 0);

    REQUIRE(s.brightness == 30);
    REQUIRE(s.contrast == default_settings.contrast);
    REQUIRE(std::string(s.callsign) == "AB1CD");
    REQUIRE(s.sqlDbm == -118);
    REQUIRE(vfo.rx_frequency == 430125000);
    REQUIRE(s.dualVfoB.tx_frequency == 431000000);
    REQUIRE(report.applied == 5);
    // contrast, unknown_key, no equals, rx_tone 78, long line, unterminated
    REQUIRE(report.skipped == 6);
    REQUIRE(report.firstBad == 4);
}

TEST_CASE("Settings file rejects malformed quoted values", "[config]")
{
    freshVolume();
    REQUIRE(fs_mkdir(CONFIG_DIR) == 0);
    std::string input = "[radio]\ncallsign = \"AB1CD\" garbage\n"
                        "callsign = \"bad\\q\"\n";
    input += "callsign = \"ignored\"";
    input.push_back('\0');
    input += "garbage\ncallsign = \"OK1AB\" ; valid\n";
    writeText(CONFIG_SETTINGS_PATH, input);

    settings_t s = default_settings;
    channel_t vfo = cps_getDefaultChannel();
    struct textReport report;
    REQUIRE(configFile_load(&s, &vfo, &report) == 0);
    REQUIRE(report.applied == 1);
    REQUIRE(report.skipped == 3);
    REQUIRE(std::string(s.callsign) == "OK1AB");
}

TEST_CASE("Config files changed while the PC had them", "[config]")
{
    freshVolume();

    settings_t s = default_settings;
    channel_t vfo = cps_getDefaultChannel();

    // Missing before and after: no change
    configSync_mark();
    REQUIRE(configSync_changed() == 0);

    // Created
    REQUIRE(configFile_save(&s, &vfo, nullptr) == 0);
    REQUIRE(configSync_changed() == CONFIG_FILE_SETTINGS);

    // Rewritten with the same content: no change
    configSync_mark();
    REQUIRE(configFile_save(&s, &vfo, nullptr) == 0);
    REQUIRE(configSync_changed() == 0);

    // One value changed, same length
    s.brightness = (s.brightness == 50) ? 60 : 50;
    REQUIRE(configFile_save(&s, &vfo, nullptr) == 0);
    REQUIRE(configSync_changed() == CONFIG_FILE_SETTINGS);

    // Removed
    configSync_mark();
    REQUIRE(fs_remove(CONFIG_SETTINGS_PATH) == 0);
    REQUIRE(configSync_changed() == CONFIG_FILE_SETTINGS);
}

TEST_CASE("Keys pressed while the settings are read again count", "[config]")
{
    static int reads;

    freshVolume();
    REQUIRE(fs_mkdir(CONFIG_DIR) == 0);
    writeText(CONFIG_SETTINGS_PATH, "[ui]\nbrightness = 30\n");
    state.settings = default_settings;
    reads = 0;
    meanwhile = []() {
        if (reads++ == 0)
            state.settings.contrast = 77;
    };

    SECTION("Once")
    {
        REQUIRE(state_reloadSettings(nullptr) == 0);
        REQUIRE(reads == 2);
        REQUIRE(state.settings.contrast == 77);
    }
    SECTION("A knob that is turned all the time does not keep it")
    {
        meanwhile = []() { state.settings.contrast = ++reads; };
        REQUIRE(state_reloadSettings(nullptr) == 0);
        REQUIRE(reads == 3);
    }
    REQUIRE(state.settings.brightness == 30);
    meanwhile = nullptr;
}
