/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <string>

#include "core/hostlink.h"
#include "core/hostlink_log.h"
#include "core/hostlink_net.h"
#include "core/hostlink_recorder.h"
#include "core/hostlink_scan.h"
#include "core/hostlink_xfer.h"
#include "core/net_guard.h"
#include "core/settings_table.h"

static bool hostlink(const uint8_t cmd, const std::string &payload = "")
{
    return netGuard_hostlink(cmd, (const uint8_t *)payload.data(),
                             payload.size());
}

static bool page(const uint8_t cmd, const std::string &payload = "")
{
    return netGuard_page(cmd, (const uint8_t *)payload.data(), payload.size());
}

TEST_CASE("Files with passwords are not for the network", "[net_guard]")
{
    for (const char *path :
         { "/", "/config", "/config/channels.csv", "/system", "/rec/1.wav",
           "/config/", "/otpx", "/a/.hidden", "/a/..b", "/www/sys/settings.bin" })
        REQUIRE(netGuard_pathOk(path));

    for (const char *path :
         { "/sys", "/sys/", "/sys/settings.bin", "/otp", "/otp/keys.txt",
           "/keys", "/keys/", "/keys/messages.csv", "/keys/state.csv",
           "/www/../otp/keys.txt", "/config/settings.ini",
           "/config/settings.ini.bak", "/config/settings.tmp",
           "//sys/settings.bin", "/www/../sys/settings.bin", "/./sys", "/a//b",
           "/..", "/www/..", "/.", "", "sys/settings.bin" })
        REQUIRE_FALSE(netGuard_pathOk(path));
}

TEST_CASE("Host link over UDP: not the secrets nor the flash", "[net_guard]")
{
    const std::string secret = "/config/settings.ini";
    const std::string harmless = "/www/index.html";

    for (const uint8_t cmd :
         { HOSTLINK_CMD_NVM_READ, HOSTLINK_CMD_NVM_WRITE,
           HOSTLINK_CMD_NVM_ERASE, HOSTLINK_CMD_FS_FORMAT,
           HOSTLINK_CMD_NET })
        REQUIRE_FALSE(hostlink(cmd));
    // All but the list of addresses makes the radio call others
    for (uint8_t op = HOSTLINK_NET_OPEN; op <= HOSTLINK_NET_ADDRESSES; op++)
        REQUIRE(netGuard_hostlink(HOSTLINK_CMD_NET, &op, 1)
                == (op == HOSTLINK_NET_ADDRESSES));
    REQUIRE(hostlink(HOSTLINK_CMD_NVM_INFO));
    REQUIRE(hostlink(HOSTLINK_CMD_STATUS));

    for (const std::string &path : { secret, harmless }) {
        const bool ok = (path == harmless);
        REQUIRE(hostlink(HOSTLINK_CMD_FS_STAT, path) == ok);
        REQUIRE(hostlink(HOSTLINK_CMD_FS_REMOVE, path) == ok);
        REQUIRE(hostlink(HOSTLINK_CMD_FS_READ, std::string(6, '\0') + path)
                == ok);
        REQUIRE(hostlink(HOSTLINK_CMD_FS_WRITE,
                         std::string(4, '\0') + (char)path.size() + path
                             + "data")
                == ok);
        const std::string nul(1, '\0');
        REQUIRE(hostlink(HOSTLINK_CMD_FS_RENAME, "/a" + nul + path) == ok);
        REQUIRE(hostlink(HOSTLINK_CMD_FS_RENAME, path + nul + "/a") == ok);
        std::string xfer(5, '\0');
        xfer[0] = HOSTLINK_XFER_SEND;
        REQUIRE(hostlink(HOSTLINK_CMD_XFER, xfer + path) == ok);
        xfer = std::string(6, '\0');
        xfer[0] = HOSTLINK_XFER_SHARE;
        REQUIRE(hostlink(HOSTLINK_CMD_XFER, xfer + path) == ok);
    }
    REQUIRE_FALSE(hostlink(HOSTLINK_CMD_FS_LIST, std::string(2, '\0')
                                                     + "/sys"));
    REQUIRE(hostlink(HOSTLINK_CMD_FS_LIST, std::string(2, '\0') + "/"));
    REQUIRE_FALSE(hostlink(HOSTLINK_CMD_FS_RENAME,
                           std::string("/config\0/a", 10)));
    REQUIRE_FALSE(hostlink(HOSTLINK_CMD_FS_RENAME,
                           std::string("/config/\0/a", 11)));
    // Payloads that are no paths, for the command to refuse
    REQUIRE(hostlink(HOSTLINK_CMD_FS_READ, "abc"));
    REQUIRE(hostlink(HOSTLINK_CMD_FS_WRITE, std::string(4, '\0') + "\xFF/sys"));
}

TEST_CASE("The web page never transmits or writes files", "[net_guard]")
{
    REQUIRE(page(HOSTLINK_CMD_SET_FREQ));
    REQUIRE(page(HOSTLINK_CMD_SET_SQUELCH));
    REQUIRE(page(HOSTLINK_CMD_SCAN, std::string(1, HOSTLINK_SCAN_START)));
    REQUIRE_FALSE(page(HOSTLINK_CMD_SCAN));
    REQUIRE_FALSE(page(HOSTLINK_CMD_SCAN, "\x7F"));

    for (const uint8_t cmd :
         { HOSTLINK_CMD_PTT, HOSTLINK_CMD_AUDIO, HOSTLINK_CMD_SEND_SMS,
           HOSTLINK_CMD_SEND_DMR_DATA, HOSTLINK_CMD_SEND_DMR_BURSTS,
           HOSTLINK_CMD_BOOTLOADER, HOSTLINK_CMD_KEY, HOSTLINK_CMD_SET_POWER,
           HOSTLINK_CMD_NVM_WRITE, HOSTLINK_CMD_FS_WRITE, HOSTLINK_CMD_FS_FORMAT,
           HOSTLINK_CMD_RECORDER, HOSTLINK_CMD_KISS, HOSTLINK_CMD_XFER,
           HOSTLINK_CMD_SCRIPT, HOSTLINK_CMD_SSTV, HOSTLINK_CMD_M17 }) {
        REQUIRE_FALSE(page(cmd));
        REQUIRE_FALSE(page(cmd, std::string(1, '\0')));
    }
}

TEST_CASE("Settings of the web page", "[net_guard]")
{
    size_t writable = 0;

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        const std::string name = settings_info(id)->name;
        if (netGuard_settingWritable(id) == false)
            continue;
        writable++;
        REQUIRE((settings_info(id)->flags & SETTING_SECRET) == 0);
        for (const char *part : { "net_", "script_", "tx", "ptt", "rec_",
                                  "pin", "log" })
            REQUIRE(name.find(part) == std::string::npos);
    }
    REQUIRE(writable > 20);
    REQUIRE_FALSE(netGuard_settingWritable(SETTING_COUNT));
}

TEST_CASE("Host link by radio reads, and changes with the setting",
          "[net_guard]")
{
    const uint8_t logRead[] = { HOSTLINK_LOG_READ };
    const uint8_t on[] = { 1 };

    for (const bool changes : { false, true }) {
        REQUIRE(netGuard_air(HOSTLINK_CMD_STATUS, nullptr, 0, changes));
        REQUIRE(netGuard_air(HOSTLINK_CMD_LOG, logRead, 1, changes));
        REQUIRE(netGuard_air(HOSTLINK_CMD_SET_FREQ, on, 1, changes)
                == changes);
        for (const uint8_t cmd :
             { HOSTLINK_CMD_PTT, HOSTLINK_CMD_AUDIO, HOSTLINK_CMD_SEND_SMS,
               HOSTLINK_CMD_SEND_DMR_DATA, HOSTLINK_CMD_SEND_DMR_BURSTS,
               HOSTLINK_CMD_BOOTLOADER, HOSTLINK_CMD_NVM_READ,
               HOSTLINK_CMD_NVM_ERASE, HOSTLINK_CMD_NVM_WRITE,
               HOSTLINK_CMD_KEY, HOSTLINK_CMD_XFER, HOSTLINK_CMD_SCRIPT,
               HOSTLINK_CMD_KISS, HOSTLINK_CMD_SSTV, HOSTLINK_CMD_RECORDER,
               HOSTLINK_CMD_SET_EVENTS, HOSTLINK_CMD_SET_POWER,
               HOSTLINK_CMD_FS_WRITE, HOSTLINK_CMD_FS_REMOVE,
               HOSTLINK_CMD_FS_RENAME, HOSTLINK_CMD_FS_FORMAT,
               HOSTLINK_CMD_CONFIG, HOSTLINK_CMD_NET })
            REQUIRE_FALSE(netGuard_air(cmd, on, 1, changes));
    }

    // SET could change the password, RELOAD only reads the file again
    REQUIRE_FALSE(hostlink(HOSTLINK_CMD_CONFIG, "\x04net_password"));
    REQUIRE(hostlink(HOSTLINK_CMD_CONFIG, std::string(1, '\0')));

    // A profile, but not what lets the radio transmit
    REQUIRE(hostlink(HOSTLINK_CMD_CONFIG, std::string("\x06\0home", 6)));
    REQUIRE_FALSE(hostlink(HOSTLINK_CMD_CONFIG, "\x06\x01home"));

    uint8_t secret[] = "\0\0\0\0\0\0/config/settings.ini";
    REQUIRE_FALSE(netGuard_air(HOSTLINK_CMD_FS_READ, secret, sizeof(secret) - 1,
                               true));
}
