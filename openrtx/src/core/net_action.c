/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_action.h"
#include "core/event.h"
#include "core/hostlink.h"
#include "core/net_guard.h"
#include "core/script_cmd.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/ui.h"

#include <errno.h>
#include <pthread.h>

static int changeSetting(const struct scriptRequest *r)
{
    if (netGuard_settingWritable(r->setting) == false)
        return -EACCES;

    pthread_mutex_lock(&state_mutex);
    const int ret = settings_setText(&state.settings, r->setting, r->value);
    pthread_mutex_unlock(&state_mutex);

    if (ret == 0)
        ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0));
    return ret;
}

int netAction_run(const uint8_t cmd, const char *args, const size_t argc)
{
    struct scriptRequest request = { .value = NULL };

    const int ret = scriptCmd_encode(cmd, args, argc, &request);
    if (ret < 0)
        return ret;
    if (request.value != NULL)
        return changeSetting(&request);
    if (netGuard_page(request.cmd, request.payload, request.len) == false)
        return -EACCES;

    return hostlink_run(request.cmd, request.payload, request.len);
}
