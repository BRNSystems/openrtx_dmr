/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include "core/config_file.h"
#include "core/event.h"
#include "core/hostlink_config.h"
#include "core/state.h"
#include "core/ui.h"

static void putU16(uint8_t *out, const uint16_t v)
{
    out[0] = (uint8_t)(v & 0xFF);
    out[1] = (uint8_t)(v >> 8);
}

static int reload(uint8_t *resp, size_t *respLen)
{
    struct textReport report;
    const int ret = state_reloadSettings(&report);

    if (ret < 0)
        return ret;

    putU16(&resp[0], report.applied);
    putU16(&resp[2], report.skipped);
    putU16(&resp[4], report.firstBad);
    *respLen = 6;

    // The UI applies the display and log settings, and syncs the radio
    if (!ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0)))
        return -EBUSY;

    return 0;
}

int hostlink_configCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                           size_t *respLen)
{
    *respLen = 0;
    if (len != 1)
        return -EINVAL;

    switch (arg[0]) {
        case HOSTLINK_CONFIG_RELOAD:
            return reload(resp, respLen);
        default:
            return -ENOTSUP;
    }
}
