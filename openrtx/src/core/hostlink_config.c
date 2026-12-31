/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "core/codeplug_csv.h"
#include "core/config_file.h"
#include "core/event.h"
#include "core/hostlink_config.h"
#include "core/settings_table.h"
#include "core/gateway.h"
#include "core/profile.h"
#include "core/state.h"
#include "core/ui.h"
#include "rtx/rtx.h"

static void putU16(uint8_t *out, const uint16_t v)
{
    out[0] = (uint8_t)(v & 0xFF);
    out[1] = (uint8_t)(v >> 8);
}

static void putReport(const struct textReport *report, uint8_t *resp,
                      size_t *respLen)
{
    putU16(&resp[0], report->applied);
    putU16(&resp[2], report->skipped);
    putU16(&resp[4], report->firstBad);
    *respLen = 6;
}

static int import(const uint8_t files, uint8_t *resp, size_t *respLen)
{
    struct textReport report;

    // The codeplug is in flash: no erase while sending
    if (rtx_isTransmitting())
        return -EBUSY;

    const bool mirror = !state.settings.csvMerge;
    const int ret = codeplugCsv_import(files & CODEPLUG_CSV_FILE_ALL, mirror,
                                       &report);
    const bool queued = ui_pushEvent(EVENT_HOST,
                                     HOST_EVENT(HOST_EVENT_CODEPLUG, 0));
    if (ret < 0)
        return ret;

    putReport(&report, resp, respLen);
    return queued ? 0 : -EBUSY;
}

static int reload(uint8_t *resp, size_t *respLen)
{
    struct textReport report;
    const int ret = state_reloadSettings(&report);

    if (ret < 0)
        return ret;

    putReport(&report, resp, respLen);

    // The UI applies the display and log settings, and syncs the radio
    if (!ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0)))
        return -EBUSY;

    return 0;
}

static int save(uint8_t *resp, size_t *respLen)
{
    channel_t vfo;

    pthread_mutex_lock(&state_mutex);
    gateway_comeBack();
    ui_hostVfoGet(false, &vfo);
    const bool pending = state_settingsPending(&vfo);
    pthread_mutex_unlock(&state_mutex);

    resp[0] = pending;
    *respLen = 1;
    if (pending && !ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SAVE, 0)))
        return -EBUSY;

    return 0;
}

/*
 * The setting of a name as "brightness" or "ui.brightness".
 */
static uint16_t findSetting(const char *name)
{
    const char *dot = strchr(name, '.');
    const char *key = (dot != NULL) ? (dot + 1) : name;
    const uint16_t id = settings_find(key, strlen(key));

    if ((id >= SETTING_COUNT) || (dot == NULL))
        return id;

    const char *section = settings_sectionName(settings_section(id));
    const size_t len = dot - name;
    if ((strlen(section) != len) || (strncmp(section, name, len) != 0))
        return SETTING_COUNT;

    return id;
}

static int set(const uint8_t *arg, const size_t len)
{
    char text[CONFIG_LINE_MAX];

    if (len >= sizeof(text))
        return -EINVAL;
    memcpy(text, arg, len);
    text[len] = '\0';

    // Exactly one NUL, between the two
    const size_t nameLen = strlen(text);
    const char *value = &text[nameLen + 1];
    if ((nameLen >= len) || ((nameLen + 1 + strlen(value)) != len))
        return -EINVAL;

    const uint16_t id = findSetting(text);
    if (id >= SETTING_COUNT)
        return -ENOENT;
    if (rtx_isTransmitting())
        return -EBUSY;

    pthread_mutex_lock(&state_mutex);
    const int ret = settings_setText(&state.settings, id, value);
    pthread_mutex_unlock(&state_mutex);
    if (ret < 0)
        return ret;

    // The UI applies the display and log settings, and syncs the radio
    return ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0)) ?
               0 :
               -EBUSY;
}

/*
 * A copy of the settings in use, on the heap.
 */
static settings_t *copySettings(void)
{
    settings_t *copy = malloc(sizeof(*copy));

    if (copy == NULL)
        return NULL;

    pthread_mutex_lock(&state_mutex);
    *copy = state.settings;
    pthread_mutex_unlock(&state_mutex);
    return copy;
}

static int loadProfile(const uint8_t flags, const settings_t *wanted,
                       const struct textReport *report, uint8_t *resp,
                       size_t *respLen)
{
    if (rtx_isTransmitting())
        return -EBUSY;

    pthread_mutex_lock(&state_mutex);
    const struct profileResult result =
        profile_apply(&state.settings, wanted,
                      (flags & HOSTLINK_PROFILE_ALL) != 0);
    pthread_mutex_unlock(&state_mutex);

    putU16(&resp[0], result.changed);
    putU16(&resp[2], result.left);
    putU16(&resp[4], report->skipped);
    *respLen = 6;

    // The UI applies the display and log settings, and syncs the radio
    return ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0)) ?
               0 :
               -EBUSY;
}

/*
 * The names of the settings that differ, from the first-th on, as many as
 * fit.
 */
static void diffProfile(const uint16_t first, const settings_t *wanted,
                        uint8_t *resp, size_t *respLen)
{
    uint16_t count = 0;
    size_t used = 2;
    bool full = false;

    // Compared only: one changed meanwhile shows its old or its new value
    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        if (!profile_differs(id, &state.settings, wanted))
            continue;

        const char *name = settings_info(id)->name;
        const size_t len = strlen(name);
        // With the mark and the newline
        if ((used + len + 2) > HOSTLINK_PROFILE_DIFF_MAX)
            full = true;
        if ((count >= first) && !full) {
            if (profile_asks(id, wanted))
                resp[used++] = '!';
            memcpy(&resp[used], name, len);
            used += len;
            resp[used++] = '\n';
        }
        count++;
    }

    putU16(resp, count);
    *respLen = used;
}

/*
 * An operation with the name of a profile, which ends the payload.
 * option: the flags of a load, the first setting of a comparison.
 */
static int profile(const uint8_t op, const uint16_t option, const uint8_t *arg,
                   const size_t len, uint8_t *resp, size_t *respLen)
{
    char name[PROFILE_NAME_MAX + 1];
    struct textReport report;

    if (!profile_nameOk((const char *)arg, len))
        return -EINVAL;
    memcpy(name, arg, len);
    name[len] = '\0';

    // No long work with the flash while sending
    if (rtx_isTransmitting())
        return -EBUSY;

    settings_t *copy = copySettings();
    if (copy == NULL)
        return -ENOMEM;

    int ret;
    if (op == HOSTLINK_CONFIG_PROFILE_SAVE) {
        ret = profile_save(name, copy);
    } else {
        ret = profile_read(name, copy, &report);
        if ((ret == 0) && (op == HOSTLINK_CONFIG_PROFILE_LOAD))
            ret = loadProfile((uint8_t)option, copy, &report, resp, respLen);
        else if (ret == 0)
            diffProfile(option, copy, resp, respLen);
    }

    free(copy);
    return ret;
}

int hostlink_configCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                           size_t *respLen)
{
    *respLen = 0;
    if (len < 1)
        return -EINVAL;

    switch (arg[0]) {
        case HOSTLINK_CONFIG_RELOAD:
            return (len == 1) ? reload(resp, respLen) : -EINVAL;
        case HOSTLINK_CONFIG_EXPORT:
            return (len == 1) ? codeplugCsv_export() : -EINVAL;
        case HOSTLINK_CONFIG_IMPORT:
            return (len == 2) ? import(arg[1], resp, respLen) : -EINVAL;
        case HOSTLINK_CONFIG_SAVE:
            return (len == 1) ? save(resp, respLen) : -EINVAL;
        case HOSTLINK_CONFIG_SET:
            return set(arg + 1, len - 1);
        case HOSTLINK_CONFIG_PROFILE_SAVE:
            return profile(arg[0], 0, arg + 1, len - 1, resp, respLen);
        case HOSTLINK_CONFIG_PROFILE_LOAD:
            if (len < 2)
                return -EINVAL;
            return profile(arg[0], arg[1], arg + 2, len - 2, resp, respLen);
        case HOSTLINK_CONFIG_PROFILE_DIFF:
            if (len < 3)
                return -EINVAL;
            return profile(arg[0], (uint16_t)(arg[1] | (arg[2] << 8)), arg + 3,
                           len - 3, resp, respLen);
        default:
            return -ENOTSUP;
    }
}
