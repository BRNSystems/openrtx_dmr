/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/ook_presets.h"
#include "core/settings.h"

/*
 * The presets file on a fresh volume of the emulated external flash.
 */
static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/ook_presets_test_XXXXXX";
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

    fs_mkdir(OOK_PRESETS_DIR);
    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(f) == 0);
}

static int parse(const char *text, struct ookPreset *preset)
{
    char line[OOK_PRESETS_LINE_SIZE];

    strncpy(line, text, sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';
    return ookPresets_parseLine(line, preset);
}

TEST_CASE("OOK preset lines parse", "[ook][presets]")
{
    struct ookPreset p;

    REQUIRE(parse("Gate,EV1527,0x12345,3,0,350,5", &p) == 0);
    REQUIRE(strcmp(p.remote.name, "Gate") == 0);
    REQUIRE(p.remote.protocol == OOK_PROTOCOL_EV1527);
    REQUIRE(p.remote.code == 0x12345U);
    REQUIRE(p.remote.argument == 3U);
    REQUIRE(p.remote.pulse_us == 350U);
    REQUIRE(p.remote.repeats == 5U);
    REQUIRE(p.remote.configured);

    REQUIRE(parse("Shed,pt2262,0F1F,,,300,8", &p) == 0);
    REQUIRE(p.remote.protocol == OOK_PROTOCOL_PT2262);
    REQUIRE(p.remote.argument == 4U);
    char trits[16];
    ook_tritsToString(trits, sizeof(trits), p.remote.code, p.remote.argument);
    REQUIRE(strcmp(trits, "0F1F") == 0);

    REQUIRE(parse("\"Door, back\",2,1234,24,1,400,3", &p) == 0);
    REQUIRE(strcmp(p.remote.name, "Door, back") == 0);
    REQUIRE(p.remote.protocol == OOK_PROTOCOL_RCSWITCH);

    // The frequency is optional
    REQUIRE(p.frequency == 0);
    REQUIRE(parse("Gate,EV1527,1,3,0,350,5,", &p) == 0);
    REQUIRE(p.frequency == 0);
    REQUIRE(parse("Gate,EV1527,1,3,0,350,5,433920000", &p) == 0);
    REQUIRE(p.frequency == 433920000);

    REQUIRE(parse("", &p) == 1);
    REQUIRE(parse("# a comment", &p) == 1);
    REQUIRE(parse("name,protocol,code,argument,extra,pulse_us,repeats", &p)
            == 1);
}

TEST_CASE("Bad OOK preset lines are refused", "[ook][presets]")
{
    struct ookPreset p;

    REQUIRE(parse("Gate,Foo,1,3,0,350,5", &p) == -EINVAL);
    REQUIRE(parse(",EV1527,1,3,0,350,5", &p) == -EINVAL);
    REQUIRE(parse("A name far too long,EV1527,1,3,0,350,5", &p) == -EINVAL);
    REQUIRE(parse("Gate,EV1527,1,3,0,350", &p) == -EINVAL);
    REQUIRE(parse("Gate,EV1527,1,3,0,350,11", &p) == -EINVAL);
    REQUIRE(parse("Gate,EV1527,1,3,0,10,5", &p) == -EINVAL);
    REQUIRE(parse("Gate,EV1527,0x200000,3,0,350,5", &p) == -EINVAL);
    REQUIRE(parse("Gate,EV1527,12a,3,0,350,5", &p) == -EINVAL);
    REQUIRE(parse("Shed,PT2262,0F3,,,300,8", &p) == -EINVAL);
    // Outside the bands of the radio, or not Hz
    REQUIRE(parse("Gate,EV1527,1,3,0,350,5,315000000", &p) == -EINVAL);
    REQUIRE(parse("Gate,EV1527,1,3,0,350,5,433.92", &p) == -EINVAL);
    REQUIRE(parse("Gate,\"EV1527,1,3,0,350,5", &p) == -EINVAL);
}

TEST_CASE("OOK presets format back to the same preset", "[ook][presets]")
{
    const char *lines[] = {
        "Gate,EV1527,74565,3,0,350,5",
        "Shed,PT2262,0F1F01,6,0,300,8",
        "\"Door, back\",rc-switch,1234,24,1,400,3",
        "Gate,EV1527,74565,3,0,350,5,433920000",
    };

    for (const char *text : lines) {
        struct ookPreset p, q;
        char line[OOK_PRESETS_LINE_SIZE];

        REQUIRE(parse(text, &p) == 0);
        REQUIRE(ookPresets_formatLine(&p, line, sizeof(line)) == 0);
        REQUIRE(strcmp(line, text) == 0);
        REQUIRE(parse(line, &q) == 0);
        REQUIRE(memcmp(&p, &q, sizeof(p)) == 0);
    }
}

TEST_CASE("OOK presets load, skipping bad lines", "[ook][presets]")
{
    struct ookPresets list = {};
    struct textReport report;

    freshVolume();
    REQUIRE(ookPresets_load(&list, &report) == -ENOENT);
    REQUIRE(list.count == 0);

    writeText(OOK_PRESETS_FILE,
              "name,protocol,code,argument,extra,pulse_us,repeats\n"
              "Gate,EV1527,1,3,0,350,5\r\n"
              "Broken,EV1527\n"
              "# comment\n"
              "Shed,PT2262,0F1F,,,300,8\n"
              "Bad,Foo,1,1,1,1,1\n");
    REQUIRE(ookPresets_load(&list, &report) == 0);
    REQUIRE(list.count == 2);
    REQUIRE(strcmp(list.preset[1].remote.name, "Shed") == 0);
    REQUIRE(report.applied == 2);
    REQUIRE(report.skipped == 2);
    REQUIRE(report.firstBad == 3);

    struct ookPreset extra = list.preset[0];
    strcpy(extra.remote.name, "Third");
    REQUIRE(ookPresets_append(&list, &extra) == 0);
    ookPresets_remove(&list, 0);
    REQUIRE(ookPresets_save(&list) == 0);
    REQUIRE(readText(OOK_PRESETS_FILE)
            == "name,protocol,code,argument,extra,pulse_us,repeats,freq_hz\n"
               "Shed,PT2262,0F1F,4,0,300,8\n"
               "Third,EV1527,1,3,0,350,5\n");

    REQUIRE(ookPresets_load(&list, &report) == 0);
    REQUIRE(list.count == 2);
    REQUIRE(report.skipped == 0);
    ookPresets_free(&list);
}

TEST_CASE("OOK presets stop at the maximum", "[ook][presets]")
{
    struct ookPresets list = {};
    struct ookPreset p;

    REQUIRE(parse("Gate,EV1527,1,3,0,350,5", &p) == 0);
    for (size_t i = 0; i < OOK_PRESETS_MAX; i++)
        REQUIRE(ookPresets_append(&list, &p) == 0);
    REQUIRE(ookPresets_append(&list, &p) == -ENOSPC);
    ookPresets_free(&list);
}

TEST_CASE("OOK profiles of the settings move to the file once",
          "[ook][presets]")
{
    settings_t s = default_settings;
    struct ookPresets list = {};

    freshVolume();
    strcpy(s.ook_profiles[1].name, "Gate");
    s.ook_profiles[1].code = 5U;
    s.ook_profiles[1].argument = 2U;
    s.ook_profiles[1].configured = true;

    REQUIRE(ookPresets_migrate(&s) == 0);
    REQUIRE(!s.ook_profiles[1].configured);
    REQUIRE(ookPresets_load(&list, nullptr) == 0);
    REQUIRE(list.count == 1);
    REQUIRE(strcmp(list.preset[0].remote.name, "Gate") == 0);
    REQUIRE(list.preset[0].remote.code == 5U);

    REQUIRE(ookPresets_migrate(&s) == 1);

    REQUIRE(ookPresets_activate(0) == 0);
    struct ookPreset active;
    REQUIRE(ookPresets_getActive(&active));
    REQUIRE(strcmp(active.remote.name, "Gate") == 0);
    REQUIRE(ookPresets_activate(1) == 0);
    REQUIRE(!ookPresets_getActive(&active));
    ookPresets_free(&list);
}
