/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SAFE_START_H
#define SAFE_START_H

#include "core/settings.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The first moments after power-on: nothing is sent by itself, or the volume
 * is low. See docs/specs/comfort.md.
 */

/**
 * The hold after power-on. It ends once and does not come back.
 */
struct safeStartHold {
    uint32_t since; ///< Power-on, ms as getTick().
    bool over;      ///< The time is up, or the PTT was used.
};

/**
 * Follow the hold.
 *
 * @param hold: only the time of power-on is set before the first call.
 * @param settings: what is held, and for how long.
 * @param now: ms, as getTick().
 * @param ptt: the PTT key is pressed.
 * @return seconds left, 0 when nothing is held.
 */
uint16_t safeStart_left(struct safeStartHold *hold, const settings_t *settings,
                        const uint32_t now, const bool ptt);

/**
 * @param settings: the settings.
 * @param left: seconds left of the hold.
 * @return true while only the PTT key may transmit.
 */
bool safeStart_holdsTx(const settings_t *settings, const uint16_t left);

/**
 * Cap the volume.
 *
 * @param settings: the settings.
 * @param left: seconds left of the hold.
 * @param volume: 0 to 255.
 * @return the volume to use.
 */
uint8_t safeStart_volume(const settings_t *settings, const uint16_t left,
                         const uint8_t volume);

#ifdef __cplusplus
}
#endif

#endif // SAFE_START_H
