/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCRIPT_GUARD_H
#define SCRIPT_GUARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What scripts may do, docs/specs/automation.md, Safety. The one gate
 * every command of a script passes. Whatever it does not know is refused.
 */

/**
 * Access of a script to a host link command.
 */
enum scriptAccess {
    SCRIPT_ACCESS_DENIED = 0, ///< Never.
    SCRIPT_ACCESS_ALLOWED,    ///< Always.
    SCRIPT_ACCESS_TRANSMIT,   ///< With the user's permission to transmit.
};

#define SCRIPT_TX_FREQS 3 ///< Frequencies a transmission may go out on.

/**
 * The limits the user set.
 */
struct scriptTxLimits {
    uint32_t low;     ///< Lowest TX frequency, Hz.
    uint32_t high;    ///< Highest, Hz.
    uint32_t longest; ///< Longest transmission, ms.
    uint8_t share;    ///< Share of time on the air, percent.
    bool enabled;     ///< Scripts may transmit.
};

/**
 * The radio before a transmission.
 */
struct scriptTxRadio {
    uint32_t freq[SCRIPT_TX_FREQS]; ///< Where it may go out; 0: unused.
    bool txDisabled;                ///< Receive only, or TX disabled.
    bool busy;                      ///< Scanning, or already transmitting.
};

/**
 * Transmissions of the scripts so far. All zero at first; kept while no
 * script runs.
 */
struct scriptAirtime {
    uint32_t used;     ///< Time on the air not yet refilled, ms.
    uint32_t refilled; ///< When used was last lowered.
    uint32_t start;    ///< Start of the transmission running.
    uint32_t last;     ///< Last look, while it runs.
    uint32_t until;    ///< TX starting before is of the scripts.
    bool owned;        ///< until holds.
    bool running;      ///< A transmission of the scripts runs.
};

/**
 * Access to a command.
 *
 * @param cmd: enum hostlinkCmd.
 * @param arg: its payload.
 * @param len: bytes in arg.
 * @return enum scriptAccess.
 */
uint8_t scriptGuard_access(const uint8_t cmd, const uint8_t *arg,
                           const size_t len);

/**
 * @param id: setting id, core/settings_table.h.
 * @return true if scripts may change it.
 */
bool scriptGuard_settingWritable(const uint16_t id);

/**
 * @param id: setting id, or SETTING_COUNT.
 * @return true if it exists and scripts may read it.
 */
bool scriptGuard_settingReadable(const uint16_t id);

/**
 * @param choice: enum scriptTxTime.
 * @return longest transmission, ms.
 */
uint32_t scriptGuard_longest(const uint8_t choice);

/**
 * @param choice: enum scriptTxShare.
 * @return share of time on the air, percent.
 */
uint8_t scriptGuard_share(const uint8_t choice);

/**
 * @param air: transmissions so far, refilled by scriptGuard_transmit() or
 * scriptGuard_watch() just before.
 * @param limits: limits of the user.
 * @return time on the air the share still holds, ms.
 */
uint32_t scriptGuard_left(const struct scriptAirtime *air,
                          const struct scriptTxLimits *limits);

/**
 * Whether a script may transmit now; if so, the next transmission is
 * counted as its own.
 *
 * @param air: transmissions so far.
 * @param limits: limits of the user.
 * @param radio: state of the radio.
 * @param now: tick, ms.
 * @return 0, -EACCES without the permission, -EPERM with TX disabled,
 * -EBUSY, -ERANGE for a frequency out of the limits, -EAGAIN with the share
 * of time used up.
 */
int scriptGuard_transmit(struct scriptAirtime *air,
                         const struct scriptTxLimits *limits,
                         const struct scriptTxRadio *radio, const uint32_t now);

/**
 * Follow the radio. Called every few ms, also while no script runs.
 *
 * @param air: transmissions so far, updated.
 * @param limits: limits of the user.
 * @param freq: TX frequency in use, 0 while the radio does not transmit.
 * @param ptt: the user holds the PTT: the transmission is his.
 * @param now: tick, ms.
 * @return true if the transmission must end now.
 */
bool scriptGuard_watch(struct scriptAirtime *air,
                       const struct scriptTxLimits *limits, const uint32_t freq,
                       const bool ptt, const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // SCRIPT_GUARD_H
