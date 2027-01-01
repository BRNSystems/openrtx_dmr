/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/profile.h"
#include "core/config_file.h"
#include "core/fs.h"
#include "core/settings_table.h"
#include "core/utils.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

/*
 * The starts of the names of settings. A list is looked at only for what the
 * lists before it do not have.
 */

/// Keys, calibration, debug options, counters: beside SETTING_SECRET.
static const char *const never[] = {
    "standby_pin",       "msg_encrypt",   "battery_trim",  "tx_low_trim",
    "freq_trim",         "rssi_offset",   "dmr_tx_shift",  "pocsag_tx_shift",
    "dmr_deviation",     "m17_deviation", "ysf_deviation", "chip_",
    "rtty_sms_sequence",
};

/// Neither transmits nor lets anybody in.
static const char *const harmless[] = {
    "brightness",
    "contrast",
    "display_timer",
    "battery_icon",
    "battery_warn",
    "smeter_",
    "menu_memory",
    "text_scroll",
    "home_screen",
    "boot_screen",
    "theme",
    "long_press",
    "macro_latch",
    "vp_",
    "channel_digits",
    "volume_",
    "msg_modes",
    "msg_rows",
    "screenshot_",
    "usb_files_exit",
    "sql_",
    "noise_sql",
    "tx_status",
    "blackout",
    "auto_lock",
    "tone_search_kind",
    "fm_data_id",
    "same_rx",
    "dtmf_rx",
    "code_sql",
    "selcall_rx",
    "rx_",
    "dmr_tg_filter",
    "dmr_cc_",
    "dmr_voice_level",
    "dmr_tones",
    "m17_can_rx",
    "scan_",
    "dual_",
    "gps_enabled",
    "gps_set_time",
    "gps_format",
    "gps_trip_to",
    "gps_survey",
    "gpx_log",
    "utc_offset",
    "pocsag_save",
    "pocsag_copies",
    "aprs_4800",
    "pocsag_ric_filter",
    "sstv_speaker",
    "sstv_save",
    "sstv_keep",
    "scope_",
    "fox_",
    "event_log",
    "log_",
    "rec_",
    "audio_rate",
    "radar_",
    "sat_picture",
    "schedule_alert",
    "cw_train_",
    "over_report",
    "roll_quiet",
    "ook_rx",
    "marine_rx",
    "pager_rx",
    "nxdn_rate",
    "nxdn_rx_ran",
    "battery_log",
    "night_",
    "boot_",
    "qr_",
    "spectrum_",
    "same_",
    "msg_notice",
    "msg_sound",
};

/// Parts of a name that take a setting off that list again.
static const char *const notHarmless[] = { "_tx", "ptt" };

/// Limits, and who transmits: the value as delivered may be the looser one.
static const char *const limits[] = {
    "tx_",           "auto_tx_",  "lock_ptt",  "fm_admit", "dmr_admit",
    "m17_busy_wait", "parrot_id", "relay_",   "script_tx",
    "net_write",     "net_edit",  "net_air_",  "callsign", "dmr_id",
};

static const char head[] =
    "; A settings profile of OpenRTX. A key left out keeps its value.\n";

static bool inList(const char *name, const char *const *list,
                   const size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (strncmp(name, list[i], strlen(list[i])) == 0)
            return true;
    }

    return false;
}

static bool isHarmless(const char *name)
{
    if (!inList(name, harmless, ARRAY_SIZE(harmless)))
        return false;

    for (size_t i = 0; i < ARRAY_SIZE(notHarmless); i++) {
        if (strstr(name, notHarmless[i]) != NULL)
            return false;
    }

    return true;
}

uint8_t profile_rule(const uint16_t id)
{
    const struct settingInfo *info = settings_info(id);

    if ((info == NULL) || (info->type == SETTING_BYTES)
        || ((info->flags & (SETTING_READ_ONLY | SETTING_SECRET)) != 0)
        || inList(info->name, never, ARRAY_SIZE(never)))
        return PROFILE_NEVER;
    if (isHarmless(info->name))
        return PROFILE_FREE;

    return inList(info->name, limits, ARRAY_SIZE(limits)) ? PROFILE_ASK_ALWAYS :
                                                            PROFILE_ASK;
}

static bool wantedInFile(const uint16_t id)
{
    return profile_rule(id) != PROFILE_NEVER;
}

bool profile_nameOk(const char *name, const size_t len)
{
    if ((len == 0) || (len > PROFILE_NAME_MAX))
        return false;

    for (size_t i = 0; i < len; i++) {
        if (!isalnum((unsigned char)name[i]) && (name[i] != '-')
            && (name[i] != '_'))
            return false;
    }

    return true;
}

bool profile_fromFile(char *name, const char *file)
{
    const size_t len = strlen(file);
    const size_t ext = sizeof(PROFILE_EXT) - 1;

    if ((len <= ext) || (strcmp(file + len - ext, PROFILE_EXT) != 0)
        || !profile_nameOk(file, len - ext))
        return false;

    memcpy(name, file, len - ext);
    name[len - ext] = '\0';
    return true;
}

static int makePath(char *path, const char *name)
{
    if (!profile_nameOk(name, strlen(name)))
        return -EINVAL;

    snprintf(path, PROFILE_PATH_SIZE, "%s/%s%s", PROFILE_DIR, name,
             PROFILE_EXT);
    return 0;
}

int profile_save(const char *name, const settings_t *settings)
{
    char path[PROFILE_PATH_SIZE];

    int ret = makePath(path, name);
    if (ret < 0)
        return ret;
    if (!fs_isMounted())
        return -ENODEV;

    ret = fs_mkdir(CONFIG_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    return configFile_saveKeys(PROFILE_DIR, path, settings, wantedInFile, head);
}

int profile_read(const char *name, settings_t *settings,
                 struct textReport *report)
{
    char path[PROFILE_PATH_SIZE];
    const int ret = makePath(path, name);

    if (ret < 0)
        return ret;

    return configFile_loadKeys(path, settings, wantedInFile, report);
}

int profile_remove(const char *name)
{
    char path[PROFILE_PATH_SIZE];
    const int ret = makePath(path, name);

    return (ret < 0) ? ret : fs_remove(path);
}

bool profile_differs(const uint16_t id, const settings_t *now,
                     const settings_t *wanted)
{
    const struct settingInfo *info = settings_info(id);
    int64_t a;
    int64_t b;

    if (profile_rule(id) == PROFILE_NEVER)
        return false;

    if (info->type == SETTING_STRING)
        return strncmp((const char *)settings_getData(now, id),
                       (const char *)settings_getData(wanted, id),
                       (size_t)info->max)
            != 0;

    settings_getNumber(now, id, &a);
    settings_getNumber(wanted, id, &b);
    return a != b;
}

bool profile_asks(const uint16_t id, const settings_t *wanted)
{
    switch (profile_rule(id)) {
        case PROFILE_FREE:
            return false;
        case PROFILE_ASK:
            return profile_differs(id, &default_settings, wanted);
        default:
            return true;
    }
}

static int copySetting(settings_t *to, const settings_t *from,
                       const uint16_t id)
{
    const struct settingInfo *info = settings_info(id);
    int64_t value;

    if (info->type == SETTING_STRING) {
        const char *text = (const char *)settings_getData(from, id);
        return settings_setData(to, id, (const uint8_t *)text,
                                strnlen(text, (size_t)info->max));
    }

    const int ret = settings_getNumber(from, id, &value);
    return (ret < 0) ? ret : settings_setNumber(to, id, value);
}

struct profileResult profile_apply(settings_t *now, const settings_t *wanted,
                                   const bool all)
{
    struct profileResult result = { 0, 0 };

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        if (!profile_differs(id, now, wanted))
            continue;

        if (!all && profile_asks(id, wanted))
            result.left++;
        else if (copySetting(now, wanted, id) == 0)
            result.changed++;
    }

    return result;
}
