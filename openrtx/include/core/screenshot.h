/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCREENSHOT_H
#define SCREENSHOT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCREENSHOT_DIR "/screens" ///< Where the pictures go.
#define SCREENSHOT_NAME_MAX 12    ///< "scr0000.bmp" and its NUL.
#define SCREENSHOT_MAX 9999       ///< Highest picture number.

/**
 * The number of a screenshot's file name, "scrNNNN.bmp".
 *
 * @param name: a file name.
 * @return its number, or -1 for another name.
 */
int32_t screenshot_number(const char *name);

/**
 * Save the screen as last rendered to SCREENSHOT_DIR, as a top-down RGB565
 * bitmap named after the highest number there plus one. Written under a
 * temporary name and renamed, so a power cut leaves no half picture. Waits
 * for the flash: from the UI thread only.
 *
 * @param name: set to the file name, SCREENSHOT_NAME_MAX bytes; may be
 * NULL.
 * @return 0, -ENODEV without a volume, -ENOSPC past SCREENSHOT_MAX or with
 * the volume full, -ENOTSUP on a 1 bit display, or the file system's error.
 */
int screenshot_save(char *name);

#ifdef __cplusplus
}
#endif

#endif // SCREENSHOT_H
