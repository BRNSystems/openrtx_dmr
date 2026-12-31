/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SAT_LIST_H
#define SAT_LIST_H

#include "core/sgp4.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Orbital elements in the .txt and .tle files of a directory, as the
 * services that publish them write them: two element lines for a satellite,
 * a line with its name above them or not.
 */

#define SAT_DIR "/sat"   ///< Directory of the files.
#define SAT_LIST_MAX 24U ///< Satellites read, at most.

/**
 * Satellites read, on the heap.
 */
struct satList {
    size_t count;     ///< Valid ones.
    uint16_t skipped; ///< Element lines refused.
    uint16_t left;    ///< Satellites there was no room for.
    struct tle sat[SAT_LIST_MAX];
};

/**
 * Read the files.
 *
 * @param list: filled. Of a satellite found twice the newer elements stay.
 * @return 0, also without a satellite, -ENOENT without the directory,
 * -ENOMEM, or the file system's error.
 */
int satList_load(struct satList *list);

#ifdef __cplusplus
}
#endif

#endif // SAT_LIST_H
