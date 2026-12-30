/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef REPEATERS_H
#define REPEATERS_H

#include "core/cps.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The repeaters nearest to a position, from a CSV file made on a computer
 * (docs/specs/nearest-repeater.md). The first line names the columns, in any
 * order: latitude and longitude in decimal degrees, and those of channels.csv
 * (core/channel_text.h), of which name and rx_hz are needed:
 *
 *     name,latitude,longitude,rx_hz,tx_hz,tx_tone
 *     OM0ABC,48.148600,17.107700,145600000,145000000,88.5
 *
 * The file may be long: only the nearest ones are kept.
 */

#define REPEATERS_FILE "/gps/repeaters.csv" ///< The repeaters.
#define REPEATERS_MAX 16U                   ///< Repeaters kept.

/**
 * A repeater.
 */
struct repeater {
    uint32_t metres;   ///< Distance from the position it was looked up at.
    int32_t latitude;  ///< Millionths of a degree, north positive.
    int32_t longitude; ///< Millionths of a degree, east positive.
    channel_t channel; ///< To tune to it; tx_frequency 0 if the file has none.
};

/**
 * The nearest repeaters, nearest first.
 */
struct repeaters {
    struct repeater entry[REPEATERS_MAX]; ///< The first count are valid.
    size_t count;                         ///< Number of repeaters.
    uint16_t skipped;                     ///< Lines of the file refused.
};

/**
 * Read the file and keep the nearest ones. It is read whole: from the UI
 * thread only when asked to.
 *
 * @param latitude: position, millionths of a degree.
 * @param longitude: position, millionths of a degree.
 * @param base: channel each one starts from, for what the file leaves out.
 * @param list: filled with the repeaters.
 * @return 0, -ENOENT without the file, -EINVAL if its first line does not name
 * the columns needed, -ENOMEM or the file system's error.
 */
int repeaters_nearest(const int32_t latitude, const int32_t longitude,
                      const channel_t *base, struct repeaters *list);

#ifdef __cplusplus
}
#endif

#endif // REPEATERS_H
