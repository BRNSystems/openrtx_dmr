/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef URL_H
#define URL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Addresses of web pages, RFC 3986, for the browser: "http://host/path" and
 * "file:/path", a page on the radio's volume.
 */

#define URL_SIZE 160     ///< Place for an address, with the NUL.
#define URL_HOST_SIZE 64 ///< Place for a host, with the NUL.

/**
 * Make a whole address of a typed one or of a link.
 *
 * @param out: URL_SIZE characters, filled: scheme, host in lower case, port
 * if it is not 80, and a path, without a fragment. All printable ASCII.
 * @param base: address of the page the link is on; NULL for a typed address,
 * which may do without "http://".
 * @param ref: the link.
 * @return 0, -EPROTONOSUPPORT for https and other schemes, -EPERM for a file
 * that a page of the network points to, -ENAMETOOLONG or -EINVAL.
 */
int url_resolve(char *out, const char *base, const char *ref);

/**
 * Take an http address of url_resolve() apart.
 *
 * @param url: the address.
 * @param host: URL_HOST_SIZE characters, filled.
 * @param port: receives the port.
 * @return the path and the query, NULL if it is a file.
 */
const char *url_split(const char *url, char *host, uint16_t *port);

/**
 * @param url: address of url_resolve().
 * @return the path of a file address, NULL if it is another.
 */
const char *url_file(const char *url);

#ifdef __cplusplus
}
#endif

#endif // URL_H
