/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef IDLE_OFF_H
#define IDLE_OFF_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Power off when nobody uses the radio, docs/specs/comfort.md.
 */

#define IDLE_OFF_NOTICE_MS 60000U ///< Notice before the end.
#define IDLE_OFF_KNOB 10          ///< Turn of the volume knob that is use.

/**
 * What to do.
 */
enum idleStep {
    IDLE_NOTHING = 0, ///< Stay on.
    IDLE_NOTICE,      ///< It goes off within IDLE_OFF_NOTICE_MS.
    IDLE_POWER_OFF,   ///< Power down.
};

/**
 * The time without use.
 */
struct idleWatch {
    uint32_t since; ///< Tick of the last use, ms.
    uint8_t knob;   ///< Volume knob at the last use.
};

/**
 * Follow the use of the radio.
 *
 * @param watch: since is the tick at power-on.
 * @param choice: enum idleOffTime.
 * @param used: the radio is used now.
 * @param knob: position of the volume knob, 0 to 255.
 * @param now: tick, ms.
 * @return what to do.
 */
enum idleStep idleOff_update(struct idleWatch *watch, const uint8_t choice,
                             const bool used, const uint8_t knob,
                             const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // IDLE_OFF_H
