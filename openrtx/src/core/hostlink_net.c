/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink.h"
#include "core/hostlink_net.h"
#include "core/net_overview.h"
#include "core/net_services.h"
#include "core/net_socket.h"
#include "core/utils.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#define OPEN_HOST 3 ///< Of OPEN without the operation: kind and port.

static uint32_t lastCommand;
static bool isOpen; ///< The connection is the PC's, not a screen's.

static void close(void)
{
    if (isOpen)
        netSocket_close();
    isOpen = false;
}

static int open(const uint8_t *arg, const size_t len)
{
    char host[NET_SOCKET_HOST_MAX + 1];

    if ((len <= OPEN_HOST) || ((len - OPEN_HOST) > NET_SOCKET_HOST_MAX)
        || (arg[0] > NET_SOCKET_UDP) || (getLe16(arg + 1) == 0))
        return -EINVAL;
    memcpy(host, arg + OPEN_HOST, len - OPEN_HOST);
    host[len - OPEN_HOST] = '\0';

    close();
    int ret = netSocket_open(NET_LINK_AIR);
    if (ret != 0)
        return ret;
    isOpen = true;
    ret = netSocket_connect(host, getLe16(arg + 1), arg[0]);
    if (ret != 0)
        close();

    return ret;
}

static void status(uint8_t *resp, size_t *respLen)
{
    struct netSocketStatus net;

    netSocket_status(&net);
    resp[0] = net.state;
    resp[1] = (net.canWrite ? HOSTLINK_NET_CAN_WRITE : 0)
            | (net.unread ? HOSTLINK_NET_UNREAD : 0)
            | (net.limited ? HOSTLINK_NET_LIMITED : 0);
    putLe16(resp + 2, (uint16_t)hostlink_status(net.error));
    *respLen = 4;
}

static int addressRow(const uint8_t *arg, const size_t len, uint8_t *resp,
                      size_t *respLen)
{
    char value[NET_OVERVIEW_TEXT];
    char *name = (char *)resp;

    if (len != 1)
        return -EINVAL;
    const int ret = netOverview_row(arg[0], name, value);
    if (ret != 0)
        return ret;

    const size_t nameSize = strlen(name) + 1;
    const size_t valueLen = strlen(value);
    memcpy(resp + nameSize, value, valueLen);
    *respLen = nameSize + valueLen;
    return 0;
}

int hostlink_netCommand(const uint8_t *arg, const size_t len,
                        const uint32_t now, uint8_t *resp, size_t *respLen)
{
    if (len == 0)
        return -EINVAL;

    if (arg[0] == HOSTLINK_NET_ADDRESSES)
        return addressRow(arg + 1, len - 1, resp, respLen);

    lastCommand = now;
    if (arg[0] == HOSTLINK_NET_OPEN)
        return open(arg + 1, len - 1);
    if (isOpen == false)
        return -ENOTCONN;

    switch (arg[0]) {
        case HOSTLINK_NET_STATUS:
            status(resp, respLen);
            return 0;
        case HOSTLINK_NET_READ:
            *respLen = netSocket_read(resp, HOSTLINK_NET_BLOCK);
            return 0;
        case HOSTLINK_NET_WRITE: {
            const int taken = netSocket_write(arg + 1, len - 1);
            if (taken < 0)
                return taken;
            putLe16(resp, taken);
            *respLen = 2;
            return 0;
        }
        case HOSTLINK_NET_CLOSE:
            close();
            return 0;
        default:
            return -EINVAL;
    }
}

void hostlink_netTick(const uint32_t now)
{
    if (isOpen && ((now - lastCommand) >= HOSTLINK_NET_MS))
        close();
}
