/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_script.h"
#include "core/script_run.h"
#include "core/state.h"
#include "core/utils.h"
#include <errno.h>
#include <string.h>

#define POSITION_BYTES 4

static int list(const uint8_t *arg, const size_t len, uint8_t *resp,
                size_t *respLen)
{
    struct scriptInfo info;

    if (len != 2)
        return -EINVAL;

    const int ret = script_list(getLe16(arg), &info);
    if (ret < 0)
        return ret;

    const size_t nameLen = strlen(info.name);
    resp[0] = info.running ? 1 : 0;
    resp[1] = info.autostart ? 1 : 0;
    memcpy(resp + 2, info.name, nameLen);
    *respLen = 2 + nameLen;
    return 0;
}

static int start(const char *name, const bool run, uint8_t *resp,
                 size_t *respLen)
{
    struct scriptError error = { .text = NULL };
    const int ret = run ? script_start(name, &error) :
                          script_check(name, &error);

    if (error.text != NULL) {
        const size_t textLen = strlen(error.text);
        putLe16(resp, error.line);
        memcpy(resp + 2, error.text, textLen);
        *respLen = 2 + textLen;
    }

    return ret;
}

int hostlink_scriptCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                           size_t *respLen)
{
    char name[SCRIPT_NAME_SIZE];
    uint32_t position;

    if (len == 0)
        return -EINVAL;

    // The name comes last, after a byte with AUTOSTART
    const uint8_t op = arg[0];
    const size_t skip = (op == HOSTLINK_SCRIPT_AUTOSTART) ? 2 : 1;
    const size_t nameLen = (len > skip) ? (len - skip) : 0;
    if (nameLen >= sizeof(name))
        return -EINVAL;
    memcpy(name, arg + skip, nameLen);
    name[nameLen] = '\0';

    switch (op) {
        case HOSTLINK_SCRIPT_STATUS:
            resp[0] = script_running();
            resp[1] = state.settings.scriptBoot;
            resp[2] = script_crashed() ? 1 : 0;
            resp[3] = state.settings.scriptTx;
            *respLen = 4;
            return 0;
        case HOSTLINK_SCRIPT_LIST:
            return list(arg + 1, len - 1, resp, respLen);
        case HOSTLINK_SCRIPT_START:
            script_clearCrash();
            return start(name, true, resp, respLen);
        case HOSTLINK_SCRIPT_CHECK:
            return start(name, false, resp, respLen);
        case HOSTLINK_SCRIPT_STOP:
            return script_stop(name);
        case HOSTLINK_SCRIPT_AUTOSTART:
            if (len < 3)
                return -EINVAL;
            return script_setAutostart(name, arg[1] != 0);
        case HOSTLINK_SCRIPT_CLEAR:
            script_clearCrash();
            return 0;
        case HOSTLINK_SCRIPT_OUTPUT:
            if (len != (1 + POSITION_BYTES))
                return -EINVAL;
            position = getLe32(arg + 1);
            *respLen = POSITION_BYTES
                     + script_output(&position, resp + POSITION_BYTES,
                                     SCRIPT_OUTPUT_SIZE);
            putLe32(resp, position);
            return 0;
        default:
            return -EINVAL;
    }
}
