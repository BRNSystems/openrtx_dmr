/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

extern "C" {
#include "core/cps.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
}
#include "core/codeplug_csv.h"
#include "core/config_file.h"
#include "core/fs.h"
#include "core/usb_sync.h"
#include "rtx/rtx.h"

static bool transmitting;

extern "C" bool __wrap_rtx_isTransmitting()
{
    return transmitting;
}

static void start()
{
    static bool opened = false;
    static uint32_t id = 1;

    if (opened == false) {
        char dir[] = "/tmp/usb_sync_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        const std::string cps = std::string(dir) + "/codeplug.rtxc";
        REQUIRE(cps_create((char *)cps.c_str()) == 0);
        REQUIRE(cps_open((char *)cps.c_str()) == 0);
        opened = true;
    }
    // A save the last test started
    while (state_settingsSaving())
        usleep(500);
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);

    transmitting = false;
    state_init();
    state.settings.brightness = 40;
    state.settings.dmr_id = id++; // Not what the last volume held
    REQUIRE(usbSync_phase() == USB_SYNC_IDLE);
}

static std::string readText(const char *path)
{
    struct fsFile *file;
    std::string text;
    char buf[256];
    int n;

    REQUIRE(fs_open(&file, path, FS_O_READ) == 0);
    while ((n = fs_read(file, buf, sizeof(buf))) > 0)
        text.append(buf, n);
    REQUIRE(fs_close(file) == 0);
    return text;
}

static void setBrightness(const char *value)
{
    std::string text = readText(CONFIG_SETTINGS_PATH);
    const size_t at = text.find("\nbrightness = ");
    REQUIRE(at != std::string::npos);
    const size_t from = at + strlen("\nbrightness = ");
    text.replace(from, 2, value);

    struct fsFile *file;
    REQUIRE(fs_open(&file, CONFIG_SETTINGS_PATH,
                    FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC)
            == 0);
    REQUIRE(fs_write(file, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(file) == 0);
}

/*
 * Poll as the UI thread until nothing is left to do.
 *
 * @return whether the files were to be shown.
 */
static bool settle(const bool sending = false)
{
    const channel_t vfo = state.channel;
    bool show = false;

    for (int i = 0; (i < 2000) && (usbSync_phase() != USB_SYNC_IDLE); i++) {
        show |= usbSync_poll(&vfo, sending);
        sleepFor(0, 2);
    }
    return show;
}

/*
 * USB Files opened, and the PC changed the brightness.
 */
static void session(const char *value)
{
    usbSync_open();
    REQUIRE(settle());
    REQUIRE(usbSync_phase() == USB_SYNC_IDLE);
    setBrightness(value);
    usbSync_close(true);
}

TEST_CASE("The files are written, then shown", "[usbsync]")
{
    start();
    usbSync_open();
    REQUIRE(usbSync_phase() == USB_SYNC_WAITING);
    REQUIRE_FALSE(usbSync_poll(&state.channel, false));
    REQUIRE(usbSync_phase() == USB_SYNC_EXPORT);
    REQUIRE(settle());
    REQUIRE(readText(CONFIG_SETTINGS_PATH).find("\nbrightness = 40")
            != std::string::npos);
    struct fsInfo info;
    REQUIRE(fs_stat(CODEPLUG_CSV_CHANNELS, &info) == 0);
}

TEST_CASE("The screen left while the files are written", "[usbsync]")
{
    start();
    usbSync_open();
    REQUIRE_FALSE(usbSync_poll(&state.channel, false));
    usbSync_close(false);
    SECTION("nothing is shown")
    {
        REQUIRE_FALSE(settle());
    }
    SECTION("and opened again")
    {
        usbSync_open();
        REQUIRE(settle());
    }
    REQUIRE(usbSync_phase() == USB_SYNC_IDLE);
}

TEST_CASE("What the PC changed is applied", "[usbsync]")
{
    start();
    session("55");
    REQUIRE_FALSE(settle());
    REQUIRE(state.settings.brightness == 55);
}

TEST_CASE("While transmitting the change waits", "[usbsync]")
{
    const channel_t vfo = cps_getDefaultChannel();

    start();
    session("55");
    for (int i = 0; i < 20; i++)
        REQUIRE_FALSE(usbSync_poll(&vfo, true));
    REQUIRE(usbSync_phase() == USB_SYNC_WAITING);
    REQUIRE(state.settings.brightness == 40);

    SECTION("until the end")
    {
        REQUIRE_FALSE(settle());
        REQUIRE(state.settings.brightness == 55);
    }
    SECTION("also when it begins meanwhile")
    {
        // The radio was not sending when asked, and is by now
        transmitting = true;
        usbSync_poll(&vfo, false);
        for (int i = 0; (i < 2000) && (usbSync_phase() == USB_SYNC_APPLY);
             i++) {
            usbSync_poll(&vfo, true);
            sleepFor(0, 2);
        }
        REQUIRE(usbSync_phase() == USB_SYNC_WAITING);
        REQUIRE(state.settings.brightness == 40);
        transmitting = false;
        REQUIRE_FALSE(settle());
        REQUIRE(state.settings.brightness == 55);
    }
    SECTION("and is applied before USB Files opens again")
    {
        usbSync_open();
        REQUIRE(settle());
        REQUIRE(state.settings.brightness == 55);
        REQUIRE(readText(CONFIG_SETTINGS_PATH).find("\nbrightness = 55")
                != std::string::npos);
    }
    SECTION("or until the radio is switched off")
    {
        usbSync_finish();
        REQUIRE(state.settings.brightness == 55);
        REQUIRE(usbSync_phase() == USB_SYNC_IDLE);
    }
}

TEST_CASE("The files are not written while transmitting", "[usbsync]")
{
    start();
    usbSync_open();
    REQUIRE_FALSE(usbSync_poll(&state.channel, true));
    REQUIRE(usbSync_phase() == USB_SYNC_WAITING);
    REQUIRE(settle());
}

TEST_CASE("A settings reload is refused while transmitting", "[usbsync]")
{
    start();
    REQUIRE(state_saveSettingsNow(&state.channel) == 0);
    setBrightness("60");
    transmitting = true;
    REQUIRE(state_reloadSettings(nullptr) == -EBUSY);
    REQUIRE(state.settings.brightness == 40);
    transmitting = false;
    REQUIRE(state_reloadSettings(nullptr) == 0);
    REQUIRE(state.settings.brightness == 60);
}
