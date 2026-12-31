/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_HOSTLINK_H
#define NET_HOSTLINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The host link over UDP, on USB Network or by radio: the bytes of the
 * program logged in (core/net_auth.h), in the place of the serial port. The
 * memory is on the heap, for one network at a time.
 */

#define NET_HOSTLINK_FRAME_MAX 1200 ///< Longest frame, encoded.
#define NET_HOSTLINK_AIR_BYTES 400  ///< Of a frame in a datagram by radio.

/**
 * A program, at the other end.
 */
struct netHostlinkPeer {
    uint32_t ip;
    uint16_t port;
};

/**
 * Get the memory.
 *
 * @param air: by radio: long frames go in pieces, one that comes too soon
 * after another is lost, and nobody without the password gets an answer.
 * @return 0, -EBUSY if it is there, or -ENOMEM.
 */
int netHostlink_start(const bool air);

/**
 * Free it, which ends the session. Safe when there is none.
 */
void netHostlink_stop(void);

/**
 * @param air: the network asked for.
 * @return true while the host link is on it.
 */
bool netHostlink_active(const bool air);

/**
 * Link thread: a datagram to the port of the host link.
 *
 * @param from: the sender.
 * @param data: the payload.
 * @param len: its length.
 * @param now: tick, ms.
 * @param out: room for the payload of an answer, as the longest datagram.
 * @return bytes of the answer, 0 for none.
 */
size_t netHostlink_input(const struct netHostlinkPeer *from,
                         const uint8_t *data, const size_t len,
                         const uint32_t now, uint8_t *out);

/**
 * Link thread: the next datagram for the program.
 *
 * @param now: tick, ms.
 * @param out: room for its payload.
 * @param to: set to where it goes.
 * @return bytes of the payload, 0 for none.
 */
size_t netHostlink_output(const uint32_t now, uint8_t *out,
                          struct netHostlinkPeer *to);

/**
 * Host link thread: read what the program sent, as from the serial port.
 *
 * @param buf: filled with the bytes.
 * @param len: size of buf.
 * @return bytes read, 0 if there are none.
 */
ssize_t netHostlink_read(void *buf, const size_t len);

/**
 * Host link thread.
 *
 * @return true if the bytes of the last netHostlink_read() are of a program
 * that logged in with the password for reading.
 */
bool netHostlink_readOnly(void);

/**
 * Host link thread: send a frame to the program. On USB Network it waits for
 * the one before to leave.
 *
 * @param buf: the frame, encoded.
 * @param len: its length.
 * @return len, or -1 if the program does not take it or no one is logged in.
 */
ssize_t netHostlink_write(const void *buf, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // NET_HOSTLINK_H
