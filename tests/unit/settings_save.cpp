/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <thread>
#include <unistd.h>

extern "C" {
#include "core/cps.h"
#include "core/state.h"
#include "interfaces/nvmem.h"
}
#include "core/config_file.h"
#include "core/fs.h"
#include "rtx/rtx.h"

static std::atomic<bool> transmitting;
static std::atomic<bool> gateShut; ///< Writes wait.
static std::atomic<int> writes;    ///< Writes since the start of the test.
static std::atomic<int> writeError;
static std::atomic<unsigned int> freeHeap; ///< 0: not measured.
static std::atomic<long long> now;

extern "C" {
int __real_fs_write(struct fsFile *file, const void *buf, const size_t len);

int __wrap_fs_write(struct fsFile *file, const void *buf, const size_t len)
{
    writes++;
    while (gateShut)
        usleep(500);
    if (writeError != 0)
        return writeError;
    return __real_fs_write(file, buf, len);
}

bool __wrap_rtx_isTransmitting()
{
    return transmitting;
}

unsigned int __wrap_getCurrentFreeHeap()
{
    return freeHeap;
}

long long __wrap_getTick()
{
    return now;
}
}

static channel_t vfo;

/*
 * One pass of the UI thread, 100 ms.
 */
static void pass()
{
    now += 100;
    state_flushSettings(&vfo);
}

/*
 * Pass until a save started.
 */
static void waitStart()
{
    for (int i = 0; (i < 100) && !state_settingsSaving(); i++)
        pass();
    REQUIRE(state_settingsSaving());
}

static void waitEnd()
{
    for (int i = 0; (i < 4000) && state_settingsSaving(); i++)
        usleep(500);
    REQUIRE_FALSE(state_settingsSaving());
}

/*
 * Pass for some seconds, for whatever is to be saved.
 */
static void settle()
{
    for (int i = 0; i < 60; i++) {
        pass();
        waitEnd();
    }
}

static std::string readFile()
{
    struct fsFile *file;
    std::string text;
    char buf[256];
    int n;

    REQUIRE(fs_open(&file, CONFIG_SETTINGS_PATH, FS_O_READ) == 0);
    while ((n = fs_read(file, buf, sizeof(buf))) > 0)
        text.append(buf, n);
    REQUIRE(fs_close(file) == 0);
    return text;
}

static bool stored(const char *line)
{
    return readFile().find(std::string("\n") + line + " ") != std::string::npos;
}

/*
 * The file replaced as by rtxctl.py.
 */
static void replaceFile(const std::string &text)
{
    struct fsFile *file;
    REQUIRE(fs_open(&file, "/config/pc", FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(__real_fs_write(file, text.data(), text.size())
            == (int)text.size());
    REQUIRE(fs_close(file) == 0);
    REQUIRE(fs_rename("/config/pc", CONFIG_SETTINGS_PATH) == 0);
}

/*
 * A radio with brightness 40 in its file and in use.
 */
static void start()
{
    static bool opened = false;
    static uint32_t id = 1;

    if (opened == false) {
        char dir[] = "/tmp/settings_save_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);

    transmitting = false;
    gateShut = false;
    writeError = 0;
    freeHeap = 0;
    now += 100000;
    state_init();
    vfo = state.channel;
    state.settings.brightness = 40;
    state.settings.dmr_id = id++; // Not what the last test stored
    pass();
    settle();
    REQUIRE(state_saveSettingsNow(&vfo) == 0);
    REQUIRE(stored("brightness = 40"));
    writes = 0;
}

TEST_CASE("Saving does not hold up the caller", "[settingssave]")
{
    start();
    gateShut = true;
    state.settings.brightness = 50;
    waitStart();
    pass();
    REQUIRE(state_settingsPending(&vfo));
    REQUIRE(state_settingsSaving());
    gateShut = false;
    waitEnd();
    REQUIRE_FALSE(state_settingsPending(&vfo));
    REQUIRE(stored("brightness = 50"));

    // Nothing changed: nothing written
    writes = 0;
    settle();
    REQUIRE(writes == 0);
}

TEST_CASE("What changes during a save is saved after it", "[settingssave]")
{
    start();
    gateShut = true;
    state.settings.brightness = 50;
    waitStart();
    state.settings.brightness = 60;
    vfo.rx_frequency = 145500000;
    gateShut = false;
    waitEnd();
    REQUIRE(stored("brightness = 50"));
    REQUIRE(state_settingsPending(&vfo));

    SECTION("by itself")
    {
        settle();
        REQUIRE_FALSE(state_settingsPending(&vfo));
    }
    SECTION("when it is asked for")
    {
        REQUIRE(state_startSettingsSave(&vfo));
        waitEnd();
    }
    REQUIRE(stored("brightness = 60"));
    REQUIRE(readFile().find("rx_hz = 145500000") != std::string::npos);
}

TEST_CASE("A transmission stops the save", "[settingssave]")
{
    start();
    gateShut = true;
    state.settings.brightness = 50;
    waitStart();
    while (writes == 0)
        usleep(500);
    transmitting = true;
    gateShut = false;
    waitEnd();
    // The write in progress was the last one
    REQUIRE(writes == 1);
    REQUIRE(stored("brightness = 40"));
    REQUIRE(state_settingsPending(&vfo));

    settle();
    REQUIRE(writes == 1);
    transmitting = false;
    settle();
    REQUIRE(stored("brightness = 50"));
    REQUIRE_FALSE(state_settingsPending(&vfo));
}

TEST_CASE("Power-off loses no change", "[settingssave]")
{
    start();
    SECTION("during a save")
    {
        gateShut = true;
        state.settings.brightness = 50;
        waitStart();
        state.settings.contrast = 77;
        std::thread opener([]() {
            usleep(20000);
            gateShut = false;
        });
        state_terminate();
        opener.join();
        REQUIRE(stored("brightness = 50"));
        REQUIRE(stored("contrast = 77"));
    }
    SECTION("during a save given up for the PTT")
    {
        gateShut = true;
        state.settings.brightness = 50;
        waitStart();
        transmitting = true;
        gateShut = false;
        waitEnd();
        state_terminate();
        REQUIRE(stored("brightness = 50"));
    }
    SECTION("before the delay is over")
    {
        state.settings.brightness = 50;
        pass();
        state_terminate();
        REQUIRE(stored("brightness = 50"));
    }
    SECTION("and does not write twice what is stored")
    {
        state_terminate();
        REQUIRE(writes == 0);
    }
    SECTION("unless the file is gone")
    {
        REQUIRE(fs_remove(CONFIG_SETTINGS_PATH) == 0);
        state_terminate();
        REQUIRE(stored("brightness = 40"));
    }
}

TEST_CASE("A save that fails keeps the old file", "[settingssave]")
{
    start();
    writeError = -ENOSPC;
    state.settings.brightness = 50;
    waitStart();
    waitEnd();
    REQUIRE(stored("brightness = 40"));
    REQUIRE(state_settingsPending(&vfo));

    // Not again and again: each one erases flash
    const int tried = writes;
    settle();
    REQUIRE(writes == tried);
    writeError = 0;

    SECTION("the next change is saved")
    {
        state.settings.brightness = 60;
        settle();
        REQUIRE(stored("brightness = 60"));
    }
    SECTION("the user may try again")
    {
        now += 10000;
        REQUIRE(state_startSettingsSave(&vfo));
        waitEnd();
        REQUIRE(stored("brightness = 50"));
    }
    SECTION("power-off tries again")
    {
        state_terminate();
        REQUIRE(stored("brightness = 50"));
    }
}

TEST_CASE("Without memory for a thread the caller saves", "[settingssave]")
{
    start();
    freeHeap = 5000;
    state.settings.brightness = 50;
    for (int i = 0; i < 40; i++) {
        pass();
        REQUIRE_FALSE(state_settingsSaving());
    }
    REQUIRE(stored("brightness = 50"));
    REQUIRE_FALSE(state_settingsPending(&vfo));
}

TEST_CASE("The file the PC puts there wins", "[settingssave]")
{
    start();
    const std::string text = "[ui]\nbrightness = 70\n";

    // Over a save that runs, or one that would start before it is read
    if (GENERATE(true, false)) {
        gateShut = true;
        state.settings.brightness = 50;
        waitStart();
        while (writes == 0)
            usleep(500);
        std::thread opener([]() {
            usleep(20000);
            gateShut = false;
        });
        state_holdSettings(true);
        opener.join();
        REQUIRE(stored("brightness = 40"));
    } else {
        state.settings.brightness = 50;
        state_holdSettings(true);
    }
    replaceFile(text);
    for (int i = 0; i < 25; i++) {
        pass();
        waitEnd();
    }
    REQUIRE(readFile() == text);

    SECTION("and is read")
    {
        REQUIRE(state_reloadSettings(nullptr) == 0);
        REQUIRE(state.settings.brightness == 70);
        state.settings.contrast = 77;
        settle();
        REQUIRE(stored("brightness = 70"));
        REQUIRE(stored("contrast = 77"));
    }
    SECTION("unless it was not replaced after all")
    {
        state_holdSettings(false);
        REQUIRE(state_startSettingsSave(&vfo));
        waitEnd();
        REQUIRE(stored("brightness = 50"));
    }
    SECTION("but not for ever if it is not read")
    {
        settle();
        REQUIRE(stored("brightness = 50"));
    }
}

TEST_CASE("Reading the file waits for a save that runs", "[settingssave]")
{
    start();
    gateShut = true;
    state.settings.brightness = 50;
    waitStart();
    while (writes == 0)
        usleep(500);
    std::thread opener([]() {
        usleep(20000);
        gateShut = false;
    });
    REQUIRE(state_reloadSettings(nullptr) == 0);
    opener.join();
    REQUIRE(state.settings.brightness == 50);
    waitEnd();
    settle();
    REQUIRE(stored("brightness = 50"));
}

TEST_CASE("A brightness of 0 is not stored", "[settingssave]")
{
    start();
    state.settings.brightness = 0;
    settle();
    REQUIRE(stored("brightness = 5"));
    REQUIRE(state.settings.brightness == 0);
    REQUIRE_FALSE(state_settingsPending(&vfo));
}
