/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_xfer.h"
#include <errno.h>
#include <pthread.h>
#include <string.h>
#include "core/fs.h"
#include "core/hostlink.h"
#include "core/state.h"
#include "core/utils.h"
#include "core/xfer.h"
#include "core/zone_share.h"
#include "interfaces/delays.h"

#define DST_BYTES 4

static int send(const uint8_t *arg, const size_t len, const bool share)
{
    const size_t head = DST_BYTES + (share ? 1U : 0U);
    char path[FS_PATH_MAX + 1];

    if ((len <= head) || ((len - head) > FS_PATH_MAX))
        return -EINVAL;

    const uint8_t percent = arg[DST_BYTES];
    if (share && ((percent == 0) || (percent > 100)))
        return -EINVAL;

    memcpy(path, arg + head, len - head);
    path[len - head] = '\0';

    pthread_mutex_lock(&state_mutex);
    const int ret = xfer_canSend();
    pthread_mutex_unlock(&state_mutex);

    if (ret < 0)
        return ret;

    const uint32_t now = (uint32_t)getTick();
    return share ? xfer_share(path, getLe32(arg), percent, now) :
                   xfer_send(path, getLe32(arg), now);
}

static void status(const bool files, uint8_t *resp, size_t *respLen)
{
    struct xferStatus st;
    xfer_status(&st);
    const size_t nameLen = strlen(st.name);

    resp[0] = st.state;
    resp[1] = st.direction;
    putLe16(resp + 2, st.chunk);
    putLe16(resp + 4, st.count);
    resp[6] = st.retries;
    putLe16(resp + 7, (uint16_t)hostlink_status(st.error));
    putLe32(resp + 9, st.peer);
    putLe32(resp + 13, st.generation);
    memcpy(resp + HOSTLINK_XFER_STATUS_BYTES, st.name, nameLen);
    *respLen = HOSTLINK_XFER_STATUS_BYTES + nameLen;
    if (files == false)
        return;

    uint8_t *more = resp + *respLen;
    more[0] = '\0';
    more[1] = st.file;
    more[2] = st.files;
    more[3] = st.refused;
    more[4] = st.waiting ? 1 : 0;
    *respLen += HOSTLINK_XFER_FILES_BYTES;
}

static int zoneOut(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
    char path[FS_PATH_MAX + 1];

    if (len != 2)
        return -EINVAL;

    const int ret = zoneShare_export(getLe16(arg), path, sizeof(path));
    if (ret < 0)
        return ret;

    *respLen = strlen(path);
    memcpy(resp, path, *respLen);
    return 0;
}

static int zoneIn(const uint8_t *arg, const size_t len, uint8_t *resp,
                  size_t *respLen)
{
    char path[FS_PATH_MAX + 1];
    struct zoneShareReport report;

    if ((len == 0) || (len > FS_PATH_MAX))
        return -EINVAL;

    memcpy(path, arg, len);
    path[len] = '\0';
    const int ret = zoneShare_import(path, &report);
    if (ret < 0)
        return ret;

    putLe16(resp, report.added);
    putLe16(resp + 2, report.reused);
    putLe16(resp + 4, report.skipped);
    putLe16(resp + 6, report.zone);
    *respLen = HOSTLINK_XFER_ZONE_IN_BYTES;
    return 0;
}

int hostlink_xferCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                         size_t *respLen)
{
    if (len == 0)
        return -EINVAL;

    *respLen = 0;
    switch (arg[0]) {
        case HOSTLINK_XFER_SEND:
            return send(arg + 1, len - 1, false);
        case HOSTLINK_XFER_SHARE:
            return send(arg + 1, len - 1, true);
        case HOSTLINK_XFER_STATUS:
            status((len > 1) && (arg[1] == 1), resp, respLen);
            return 0;
        case HOSTLINK_XFER_CANCEL:
            xfer_cancel();
            return 0;
        case HOSTLINK_XFER_ZONE_OUT:
            return zoneOut(arg + 1, len - 1, resp, respLen);
        case HOSTLINK_XFER_ZONE_IN:
            return zoneIn(arg + 1, len - 1, resp, respLen);
        default:
            return -EINVAL;
    }
}
