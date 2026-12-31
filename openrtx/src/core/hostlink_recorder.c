/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <string.h>
#include "core/gateway.h"
#include "core/hostlink_recorder.h"
#include "core/recorder.h"
#include "core/state.h"
#include "core/utils.h"

size_t hostlink_recorderStatus(uint8_t *p)
{
    struct recorderStatus st;

    recorder_getStatus(&st);
    const size_t nameLen = strnlen(st.name, sizeof(st.name));

    p[0] = st.state;
    p[1] = st.flags;
    putLe32(p + 2, st.frames);
    putLe32(p + 6, st.dropped);
    p[10] = (uint8_t)nameLen;
    memcpy(p + 11, st.name, nameLen);

    return 11 + nameLen;
}

/*
 * The path at the end of a payload, without its NUL.
 */
static int takePath(const uint8_t *p, const size_t len, char *path)
{
    if ((len == 0) || (len >= REC_PATH_SIZE))
        return -EINVAL;

    memcpy(path, p, len);
    path[len] = '\0';
    return 0;
}

int hostlink_recorderCommand(const uint8_t *arg, const size_t len,
                             uint8_t *resp, size_t *respLen)
{
    char path[REC_PATH_SIZE];
    const uint8_t *p = arg + 1;
    const size_t n = len - 1;
    int ret;

    if (len == 0)
        return -EINVAL;

    switch (arg[0]) {
        case HOSTLINK_RECORDER_STATUS:
            *respLen = hostlink_recorderStatus(resp);
            return 0;
        case HOSTLINK_RECORDER_RECORD:
            if (n != 1)
                return -EINVAL;
            return recorder_record(p[0]);
        case HOSTLINK_RECORDER_STOP:
            recorder_stop();
            return 0;
        case HOSTLINK_RECORDER_PAUSE:
            return recorder_pause();
        case HOSTLINK_RECORDER_PLAY:
            ret = takePath(p, n, path);
            return (ret < 0) ? ret : recorder_play(path);
        case HOSTLINK_RECORDER_SEND:
            ret = takePath(p, n, path);
            if (ret < 0)
                return ret;
            pthread_mutex_lock(&state_mutex);
            gateway_comeBack();
            pthread_mutex_unlock(&state_mutex);
            return recorder_send(path);
        default:
            return -EINVAL;
    }
}
