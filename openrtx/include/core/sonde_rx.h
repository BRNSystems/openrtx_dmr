/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SONDE_RX_H
#define SONDE_RX_H

#include <stddef.h>
#include <stdint.h>
#include "protocols/data/sonde.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Radiosondes heard since the mode SONDE was entered, for the host link
 * (docs/specs/radiosonde.md). The list is on the heap, only during the mode.
 */

#define SONDE_RX_MAX 8U          ///< Sondes kept, the oldest is replaced.
#define SONDE_RX_COMMENT_SIZE 32 ///< Longest text of sondeRx_describe().

/**
 * A sonde heard.
 */
struct sondeHeard {
    uint32_t tick;         ///< When its last frame came, ms.
    struct sondeData data; ///< What that frame said.
};

/**
 * Start an empty list. Called once when the mode is entered.
 *
 * @return 0, -ENOMEM.
 */
int sondeRx_open(void);

/**
 * Free the list.
 */
void sondeRx_close(void);

/**
 * Put a frame in the list, which then starts with its sonde.
 *
 * @param data: the frame.
 * @param tick: time, ms.
 */
void sondeRx_add(const struct sondeData *data, const uint32_t tick);

/**
 * Read an entry of the list.
 *
 * @param index: 0 for the sonde heard last.
 * @param heard: filled with the entry.
 * @return 0, -EPERM without a list, -ENOENT past the last entry.
 */
int sondeRx_get(const size_t index, struct sondeHeard *heard);

/**
 * Describe a frame in a few words: height, climb and speed.
 *
 * @param data: the frame.
 * @param text: filled with the text.
 * @param size: size of text, SONDE_RX_COMMENT_SIZE is enough.
 */
void sondeRx_describe(const struct sondeData *data, char *text,
                      const size_t size);

#ifdef __cplusplus
}
#endif

#endif // SONDE_RX_H
