/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef THEME_AUTO_H
#define THEME_AUTO_H

#include "core/position.h"
#include "core/settings.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Whether the theme of the night is due, docs/specs/comfort.md.
 *
 * @param settings: how night is told.
 * @param pos: where the radio is, its source may be POSITION_NONE.
 * @param time: UTC, seconds since 2000, 0 if the clock was never set.
 * @return true at night.
 */
bool themeAuto_isNight(const settings_t *settings, const struct position *pos,
                       const uint32_t time);

#ifdef __cplusplus
}
#endif

#endif // THEME_AUTO_H
