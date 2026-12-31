/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UID_H
#define UID_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @return a number that tells this chip from others, always the same.
 */
uint32_t uid_get(void);

#ifdef __cplusplus
}
#endif

#endif // UID_H
