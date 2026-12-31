/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DNS_H
#define DNS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The messages of a DNS client that asks for the IPv4 address of a name (RFC
 * 1035, record A): docs/specs/net-clients.md. No heap and no network.
 */

#define DNS_PORT 53
#define DNS_NAME_MAX 63                   ///< Longest name taken.
#define DNS_QUERY_MAX (DNS_NAME_MAX + 18) ///< Longest question.

/**
 * Write a question.
 *
 * @param out: DNS_QUERY_MAX bytes.
 * @param id: number of the question, not to be guessed.
 * @param name: the name, "example.org".
 * @return bytes written, 0 if it is not a name.
 */
size_t dns_query(uint8_t *out, const uint16_t id, const char *name);

/**
 * Read an answer. The bytes may be anything.
 *
 * @param msg: the message.
 * @param len: its length.
 * @param id: number of the question.
 * @param name: the name asked for.
 * @param ip: set to the first address.
 * @return 0, -EBADMSG if it is no answer to this question and is to be
 * ignored, -ENOENT if the name has no address, or -EIO if the server cannot
 * tell.
 */
int dns_answer(const uint8_t *msg, const size_t len, const uint16_t id,
               const char *name, uint32_t *ip);

#ifdef __cplusplus
}
#endif

#endif // DNS_H
