/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include "core/codeplug_csv.h"
#include "core/config_file.h"
#include "core/event.h"
#include "core/hostlink_config.h"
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
    ui_hostVfoGet(false, &vfo);
    const bool pending = state_settingsPending(&vfo);
    pthread_mutex_unlock(&state_mutex);

    resp[0] = pending;
    *respLen = 1;
    if (pending && !ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SAVE, 0)))
        return -EBUSY;

    return 0;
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
        default:
            return -ENOTSUP;
    }
}
