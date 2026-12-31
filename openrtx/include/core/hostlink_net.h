/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_NET_H
#define HOSTLINK_NET_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_NET, the first payload byte
 * (docs/specs/net-clients.md, From the PC): the radio's own connection, by
 * radio. All but STATUS, READ and ADDRESSES transmit.
 */
enum hostlinkNetOp {
    /// Kind (1), enum netSocketKind, port (2), host: connect.
    HOSTLINK_NET_OPEN = 0,
    /// -, then state (1), enum netSocketState, flags (1), enum
    /// hostlinkNetFlag, error (2), minus an enum
    /// hostlinkStatus value.
    HOSTLINK_NET_STATUS = 1,
    /// -, then the bytes received, up to HOSTLINK_NET_BLOCK.
    HOSTLINK_NET_READ = 2,
    /// Bytes, then how many were taken (2): 0 while older ones wait.
    HOSTLINK_NET_WRITE = 3,
    HOSTLINK_NET_CLOSE = 4, ///< -
    /// Row (1), then the name, a NUL and the value of core/net_overview.h.
    /// Needs no connection and transmits nothing.
    HOSTLINK_NET_ADDRESSES = 5,
};

enum hostlinkNetFlag {
    HOSTLINK_NET_CAN_WRITE = 1 << 0,
    HOSTLINK_NET_UNREAD = 1 << 1,
    HOSTLINK_NET_LIMITED = 1 << 2, ///< The share of time on the air is used up.
};

#define HOSTLINK_NET_BLOCK 256 ///< Bytes of a READ.
#define HOSTLINK_NET_MS 60000  ///< Without a command it is closed.

/**
 * Run a HOSTLINK_CMD_NET command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param now: tick, ms.
 * @param resp: response payload, after the status byte: room for
 * HOSTLINK_NET_BLOCK bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, -EINVAL, -ENOTCONN without OPEN, -ENOENT after the last row of
 * the addresses, or the error of
 * netSocket_open(), netSocket_connect() and netSocket_write().
 */
int hostlink_netCommand(const uint8_t *arg, const size_t len,
                        const uint32_t now, uint8_t *resp, size_t *respLen);

/**
 * Close a connection that the PC forgot. Called in each round of the host
 * link thread.
 *
 * @param now: tick, ms.
 */
void hostlink_netTick(const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_NET_H
