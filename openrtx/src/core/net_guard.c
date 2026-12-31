/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_guard.h"
#include "core/fs.h"
#include "core/hostlink.h"
#include "core/hostlink_config.h"
#include "core/hostlink_log.h"
#include "core/hostlink_net.h"
#include "core/hostlink_scan.h"
#include "core/hostlink_xfer.h"
#include "core/script_guard.h"
#include "core/settings_table.h"
#include "core/utils.h"

#include <string.h>

#define XFER_PATH 5  ///< Of XFER_SEND: after the operation and the station.
#define SHARE_PATH 6 ///< Of XFER_SHARE: and the percentage.
#define FS_LIST_PATH 2
#define FS_READ_PATH 6
#define FS_WRITE_PATH 5

/// Directories with all below: the PIN and the network password, and the keys
/// of the one-time codes (core/totp.h) and of the texts (core/msg_crypt.h).
static const char *const secretDirs[] = { "/sys", "/otp", "/keys" };
/// The same as text, its temporary file and its backup.
static const char settingsFile[] = "/config/settings";

/*
 * Whether each part of a path is a name.
 */
static bool isPlain(const char *path)
{
    if (path[0] != '/')
        return false;

    for (const char *p = path; *p != '\0'; p++) {
        if (*p != '/')
            continue;
        if (p[1] == '/')
            return false;
        const size_t len = strcspn(p + 1, "/");
        if (((len == 1) && (p[1] == '.'))
            || ((len == 2) && (p[1] == '.') && (p[2] == '.')))
            return false;
    }

    return true;
}

bool netGuard_pathOk(const char *path)
{
    if (isPlain(path) == false)
        return false;

    for (size_t i = 0; i < ARRAY_SIZE(secretDirs); i++) {
        const size_t len = strlen(secretDirs[i]);
        if ((strncmp(path, secretDirs[i], len) == 0)
            && ((path[len] == '/') || (path[len] == '\0')))
            return false;
    }

    return strncmp(path, settingsFile, sizeof(settingsFile) - 1) != 0;
}

/*
 * A path in the payload of a command, from an offset on, up to its end or a
 * NUL. Those that make no sense are left to the command.
 */
static bool argPathOk(const uint8_t *arg, const size_t len, const size_t offset)
{
    char path[FS_PATH_MAX + 1];

    if ((len <= offset) || ((len - offset) > FS_PATH_MAX))
        return true;

    memcpy(path, arg + offset, len - offset);
    path[len - offset] = '\0';
    return netGuard_pathOk(path);
}

/*
 * Neither end of a rename may be secret, nor the directory of a secret file.
 */
static bool renameOk(const uint8_t *arg, const size_t len)
{
    static const char dir[] = "/config";
    const uint8_t *nul = (const uint8_t *)memchr(arg, '\0', len);

    if (nul == NULL)
        return true;

    const size_t oldLen = nul - arg;
    if (oldLen > FS_PATH_MAX)
        return true;
    if ((strncmp((const char *)arg, dir, sizeof(dir) - 1) == 0)
        && ((oldLen == (sizeof(dir) - 1)) || (oldLen == sizeof(dir))))
        return false;

    return argPathOk(arg, oldLen, 0) && argPathOk(nul + 1, len - oldLen - 1, 0);
}

bool netGuard_hostlink(const uint8_t cmd, const uint8_t *arg, const size_t len)
{
    switch (cmd) {
        case HOSTLINK_CMD_NVM_READ:
        case HOSTLINK_CMD_NVM_ERASE:
        case HOSTLINK_CMD_NVM_WRITE:
        case HOSTLINK_CMD_FS_FORMAT:
            return false;
        case HOSTLINK_CMD_NET:
            // A stranger must not make the radio call others
            return (len > 0) && (arg[0] == HOSTLINK_NET_ADDRESSES);
        case HOSTLINK_CMD_FS_LIST:
            return argPathOk(arg, len, FS_LIST_PATH);
        case HOSTLINK_CMD_FS_READ:
            return argPathOk(arg, len, FS_READ_PATH);
        case HOSTLINK_CMD_FS_WRITE: {
            const size_t end = (len > FS_WRITE_PATH) ?
                                   (size_t)(FS_WRITE_PATH + arg[4]) :
                                   0;
            return (end > len) || argPathOk(arg, end, FS_WRITE_PATH);
        }
        case HOSTLINK_CMD_FS_STAT:
        case HOSTLINK_CMD_FS_REMOVE:
        case HOSTLINK_CMD_FS_MKDIR:
            return argPathOk(arg, len, 0);
        case HOSTLINK_CMD_FS_RENAME:
            return renameOk(arg, len);
        case HOSTLINK_CMD_CONFIG:
            // It could set the password: the web page has its own way
            // Nor may a stranger let the radio transmit with a profile
            return (len == 0)
                || ((arg[0] != HOSTLINK_CONFIG_SET)
                    && ((arg[0] != HOSTLINK_CONFIG_PROFILE_LOAD) || (len < 2)
                        || (arg[1] == 0)));
        case HOSTLINK_CMD_XFER:
            if ((len > 0) && (arg[0] == HOSTLINK_XFER_SEND))
                return argPathOk(arg, len, XFER_PATH);
            if ((len > 0) && (arg[0] == HOSTLINK_XFER_SHARE))
                return argPathOk(arg, len, SHARE_PATH);
            return true;
        default:
            return true;
    }
}

bool netGuard_air(const uint8_t cmd, const uint8_t *arg, const size_t len,
                  const bool changes)
{
    switch (cmd) {
        case HOSTLINK_CMD_PING:
        case HOSTLINK_CMD_STATUS:
        case HOSTLINK_CMD_MEMORY:
        case HOSTLINK_CMD_STACKS:
        case HOSTLINK_CMD_CRASH_REPORT:
        case HOSTLINK_CMD_TRACE:
        case HOSTLINK_CMD_CPS_READ:
        case HOSTLINK_CMD_FS_INFO:
            return true;
        case HOSTLINK_CMD_FS_LIST:
        case HOSTLINK_CMD_FS_STAT:
        case HOSTLINK_CMD_FS_READ:
            return netGuard_hostlink(cmd, arg, len);
        case HOSTLINK_CMD_LOG:
            return (len > 0)
                && ((arg[0] == HOSTLINK_LOG_INFO)
                    || (arg[0] == HOSTLINK_LOG_READ)
                    || (arg[0] == HOSTLINK_LOG_HEARD));
        default:
            return changes && netGuard_page(cmd, arg, len);
    }
}

bool netGuard_page(const uint8_t cmd, const uint8_t *arg, const size_t len)
{
    switch (cmd) {
        case HOSTLINK_CMD_PING:
        case HOSTLINK_CMD_STATUS:
        case HOSTLINK_CMD_SET_FREQ:
        case HOSTLINK_CMD_SET_MODE:
        case HOSTLINK_CMD_SET_DMR:
        case HOSTLINK_CMD_SET_SQUELCH:
        case HOSTLINK_CMD_SET_BANDWIDTH:
        case HOSTLINK_CMD_CHANNEL:
            return true;
        case HOSTLINK_CMD_SCAN:
            return (len > 0)
                && ((arg[0] == HOSTLINK_SCAN_START)
                    || (arg[0] == HOSTLINK_SCAN_STOP));
        case HOSTLINK_CMD_DUAL_WATCH:
            return (len > 0)
                && ((arg[0] == HOSTLINK_DUAL_SELECT)
                    || (arg[0] == HOSTLINK_DUAL_ENABLE));
        default:
            return false;
    }
}

bool netGuard_settingWritable(const uint16_t id)
{
    // Of those of the scripts: what would write files by itself
    static const char *const files[] = {
        "rec_",  "gpx_",      "gps_survey", "pocsag_save",
        "sstv_", "event_log", "log_",       "fox_log",
    };

    if (scriptGuard_settingWritable(id) == false)
        return false;

    // Bytes are no text
    if (settings_info(id)->type == SETTING_BYTES)
        return false;

    const char *name = settings_info(id)->name;
    for (size_t i = 0; i < ARRAY_SIZE(files); i++) {
        if (strncmp(name, files[i], strlen(files[i])) == 0)
            return false;
    }

    return true;
}
