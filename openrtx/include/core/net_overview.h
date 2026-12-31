/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_OVERVIEW_H
#define NET_OVERVIEW_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * All IP addresses of the radio and its PC, and what answers where, as rows
 * of text: docs/specs/net-addresses.md, The list. For the screen All
 * addresses and for rtxctl.py net.
 */

#define NET_OVERVIEW_TEXT 24 ///< Longest name or value, with the NUL.

/**
 * A row, from the settings and the networks as they are now.
 *
 * @param index: row, from 0.
 * @param name: NET_OVERVIEW_TEXT bytes, what it is about.
 * @param value: NET_OVERVIEW_TEXT bytes, empty for a heading.
 * @return 0, or -ENOENT after the last row.
 */
int netOverview_row(const uint8_t index, char *name, char *value);

#ifdef __cplusplus
}
#endif

#endif // NET_OVERVIEW_H
