/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef STANDBY_H
#define STANDBY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Staying on with the knob off, docs/specs/standby.md.
 */

/**
 * Readings of the knob in a row, 5 ms apart, which make a change: 100 ms, so
 * that one bad reading neither turns the radio off nor wakes it.
 */
#define STANDBY_READINGS 20

/**
 * What the main loop has to do.
 */
enum standbyStep {
    STANDBY_NONE = 0,  ///< Nothing.
    STANDBY_ENTER,     ///< Go dark and silent.
    STANDBY_LEAVE,     ///< The knob is on again.
    STANDBY_POWER_OFF, ///< Power down.
};

/**
 * State of the knob watch, all zero at power-on.
 */
struct standbyWatch {
    long long since;  ///< Tick at which standby started, ms.
    uint8_t readings; ///< Readings in a row against the present state.
    bool active;      ///< In standby.
};

/**
 * Account for a reading of the knob.
 *
 * @param watch: state of the watch.
 * @param knobOn: the knob is not at off.
 * @param allowed: standby is chosen, else the knob powers the radio off.
 * @param now: tick, ms.
 * @param limitMs: longest standby, ms.
 * @return what to do.
 */
enum standbyStep standby_update(struct standbyWatch *watch, const bool knobOn,
                                const bool allowed, const long long now,
                                const long long limitMs);

/**
 * @param choice: enum standbyTime.
 * @return the longest standby in ms, the shortest one for an unknown choice.
 */
long long standby_limitMs(const uint8_t choice);

#ifdef __cplusplus
}
#endif

#endif // STANDBY_H
