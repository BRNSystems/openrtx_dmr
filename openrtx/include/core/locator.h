/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LOCATOR_H
#define LOCATOR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LOCATOR_SIZE 9U ///< Bytes of a locator of 8 characters and its NUL.

/**
 * The locator of a position (Maidenhead system, IARU Region 1), as JO53AN12.
 *
 * @param buf: LOCATOR_SIZE bytes for the text.
 * @param latitude: millionths of a degree, north positive.
 * @param longitude: millionths of a degree, east positive.
 */
void locator_print(char *buf, const int32_t latitude, const int32_t longitude);

/**
 * The position of the middle of a locator.
 *
 * @param text: a locator of 4, 6 or 8 characters, small letters allowed.
 * @param latitude: set to millionths of a degree.
 * @param longitude: set to millionths of a degree.
 * @return 0, or -EINVAL.
 */
int locator_parse(const char *text, int32_t *latitude, int32_t *longitude);

#ifdef __cplusplus
}
#endif

#endif // LOCATOR_H
