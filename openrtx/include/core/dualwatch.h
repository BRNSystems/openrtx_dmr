/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DUALWATCH_H
#define DUALWATCH_H

#include "core/cps.h"
#include "core/scan.h"
#include "core/settings.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Dual watch (docs/specs/dual-watch.md): two sides, A and B, one shown and
 * tuned (home), the other looked at briefly while home is quiet. Built on
 * core/scan.h as a list: entry 0 is home, entry 1 the other side, and with
 * dualwatch_setList() more channels follow.
 * Pure logic: the caller tunes, keeps the clock and reads the receiver.
 */

/**
 * What happens on a signal on the other side.
 */
enum dualMode {
    DUAL_SWITCH = 0, ///< Listen there while the signal lasts.
    DUAL_STAY = 1,   ///< Go back home and alert.
};

/**
 * When DUAL_STAY alerts.
 */
enum dualAlert {
    DUAL_ALERT_ONCE = 0,  ///< Once per signal: again after a quiet peek.
    DUAL_ALERT_EVERY = 1, ///< On every peek that hears a signal.
    DUAL_ALERT_NEVER = 2, ///< Never: only the host link event.
};

/**
 * Where PTT transmits while DUAL_SWITCH listens to the other side.
 */
enum dualPtt {
    DUAL_PTT_SHOWN = 0, ///< On the side shown, after going home.
    DUAL_PTT_HEARD = 1, ///< On the side heard, which becomes the side shown.
};

/**
 * What the caller does after a call to the engine.
 */
enum dualAction {
    DUAL_NONE = 0, ///< Keep the side tuned now.
    DUAL_PEEK,     ///< Tune the entry of dualwatch_entry().
    DUAL_HOLD,     ///< A signal on the other side: stay tuned there.
    DUAL_HOME,     ///< Tune home again.
    DUAL_ALERT,    ///< Tune home again and alert: a signal on the other side.
    DUAL_HEARD,    ///< Tune home again: a signal there, no alert wanted.
};

/**
 * State of the engine.
 */
enum dualState {
    DUAL_AT_HOME = 0, ///< Home tuned.
    DUAL_PEEKING,     ///< Other side tuned, looking for a signal.
    DUAL_HOLDING,     ///< Other side tuned, listening to a signal.
};

/**
 * Side changes asked by the host link, applied by the UI on a main screen.
 */
enum dualRequest {
    DUAL_REQUEST_NONE = 0,
    DUAL_REQUEST_A = 1, ///< Show side A.
    DUAL_REQUEST_B = 2, ///< Show side B.
};

/**
 * Changes reported to the host link, in state.dualEvent.
 */
enum dualEvent {
    DUAL_EVENT_SIDE = 0,     ///< The side shown changed.
    DUAL_EVENT_HOLD = 1,     ///< Listening to a signal on the other side.
    DUAL_EVENT_HOME = 2,     ///< Back home after listening there.
    DUAL_EVENT_ALERT = 3,    ///< DUAL_STAY: a signal on the other side.
    DUAL_EVENT_SETTINGS = 4, ///< Dual watch turned on or off.
};

/**
 * Times of the settings, in ms.
 */
enum dualTime {
    DUAL_SETTING_STEP_MS = 100, ///< Unit of the time settings.
    DUAL_QUIET_MIN_MS = 500,
    DUAL_QUIET_MAX_MS = 10000,
    DUAL_QUIET_DEFAULT_MS = 3000,
    DUAL_INTERVAL_MIN_MS = 500,
    DUAL_INTERVAL_MAX_MS = 10000,
    DUAL_INTERVAL_DEFAULT_MS = 1500,
    DUAL_HANG_MIN_MS = 500,
    DUAL_HANG_MAX_MS = 10000,
    DUAL_HANG_DEFAULT_MS = 2000,
    DUAL_GUARD_STEP_MS = 10, ///< Unit of the settling time setting.
    DUAL_GUARD_MIN_MS = 30,
    DUAL_GUARD_MAX_MS = 500,
    DUAL_GUARD_DEFAULT_MS = 90,
};

/**
 * Entries besides home.
 */
enum dualEntry {
    DUAL_ENTRY_HOME = 0,
    DUAL_ENTRY_OTHER = 1,
    DUAL_ENTRY_LIST = 2, ///< The first channel of the list.
    DUAL_LIST_MAX = 16,  ///< Channels of the list.
};

/**
 * What an interval looks at, settings_t.dualRound.
 */
enum dualRound {
    DUAL_ROUND_ONE = 0, ///< One entry, in turn.
    DUAL_ROUND_ALL = 1, ///< All of them.
};

/**
 * One side as it is parked while the other is shown.
 */
struct dualSide {
    channel_t channel;   ///< Tuned: the VFO, or a memory channel.
    channel_t vfo;       ///< The side's VFO.
    uint16_t index;      ///< Memory channel index.
    uint16_t bank;       ///< Bank of the memory channel.
    uint8_t mem     : 1, ///< The side shows a memory channel.
        bankEnabled : 1, ///< Banks are on for the side.
        _reserved   : 6;
};

/**
 * Timing of the engine.
 */
struct dualwatch_config {
    uint16_t quietMs;    ///< Home quiet this long before the first peek.
    uint16_t intervalMs; ///< Time at home between two peeks.
    uint16_t guardMs;    ///< After a retune, activity is ignored this long.
    uint16_t hangMs;     ///< DUAL_SWITCH: quiet time before going home.
    uint8_t mode;        ///< enum dualMode.
    uint8_t alert;       ///< enum dualAlert.
};

/**
 * State of the engine. Fields are private to core/dualwatch.c.
 */
struct dualwatch {
    struct scan scan;
    struct dualwatch_config cfg;
    uint32_t heardAt;     ///< Last activity at home, ms.
    uint32_t homeAt;      ///< Last retune home, ms.
    uint32_t busy;        ///< DUAL_STAY: entries whose last peek heard one.
    const uint16_t *list; ///< Listening times of the list, 0: left out.
    uint16_t homeListen;  ///< Listening time of home.
    uint16_t otherListen; ///< Listening time of the other side, 0: none.
    uint8_t listCount;    ///< Channels in the list.
    uint8_t round;        ///< enum dualRound.
    uint8_t entry;        ///< Tuned now, or last away from home.
    uint8_t state;        ///< enum dualState.
};

/**
 * Start watching, home tuned. The first peek comes once home has been
 * quiet for the quiet time, and the interval has passed.
 *
 * @param dw: engine state.
 * @param cfg: timing, copied.
 * @param homeListen: listening time of home, dualwatch_listenTime().
 * @param otherListen: listening time of the other side; 0 never peeks.
 * @param now: time in ms.
 */
void dualwatch_start(struct dualwatch *dw, const struct dualwatch_config *cfg,
                     uint16_t homeListen, uint16_t otherListen, uint32_t now);

/**
 * Watch the channels of a list too, after dualwatch_start().
 *
 * @param dw: engine state.
 * @param listen: listening time of each channel, 0 to leave it out. Kept
 * until the next start.
 * @param count: channels, at most DUAL_LIST_MAX.
 * @param round: enum dualRound.
 */
void dualwatch_setList(struct dualwatch *dw, const uint16_t *listen,
                       const uint8_t count, const uint8_t round);

/**
 * @param dw: engine state.
 * @return the entry tuned now, enum dualEntry; at home the last one looked
 * at.
 */
uint8_t dualwatch_entry(const struct dualwatch *dw);

/**
 * Advance the engine; call it periodically, as often as the scan engine.
 *
 * @param dw: engine state.
 * @param now: time in ms.
 * @param activity: the receiver hears its mode on the side tuned now.
 * @return what the caller does next.
 */
enum dualAction dualwatch_tick(struct dualwatch *dw, uint32_t now,
                               bool activity);

/**
 * Go home now, on a key, PTT or anything else that needs the home side, and
 * count home as busy from now.
 *
 * @param dw: engine state.
 * @param now: time in ms.
 * @return DUAL_HOME if the other side was tuned, else DUAL_NONE.
 */
enum dualAction dualwatch_home(struct dualwatch *dw, uint32_t now);

/**
 * @param dw: engine state.
 * @return enum dualState.
 */
uint8_t dualwatch_state(const struct dualwatch *dw);

/**
 * Listening time of the other side as seen from home: 0 when it cannot be
 * watched, because its mode cannot be detected or it receives exactly what
 * home receives.
 *
 * @param settings: checked settings, for the scan's listening times.
 * @param other: channel of the other side.
 * @param home: channel of home.
 * @return ms, 0 to never peek.
 */
uint16_t dualwatch_listenTime(const settings_t *settings,
                              const channel_t *other, const channel_t *home);

/**
 * Whether two channels receive the same thing: frequency, mode, and the RX
 * tone in FM or the colour code in DMR.
 *
 * @param a: channel.
 * @param b: channel.
 * @return true if they do.
 */
bool dualwatch_sameReception(const channel_t *a, const channel_t *b);

/**
 * Put the dual watch settings in range: an out-of-range value, as an erased
 * field, becomes its default; side B's VFO, if it is not a channel of the
 * radio's bands, becomes the default channel.
 *
 * @param settings: settings to check.
 */
void dualwatch_checkSettings(settings_t *settings);

/**
 * Timing of the engine from the settings.
 *
 * @param settings: checked settings.
 * @param cfg: timing to fill.
 */
void dualwatch_configFromSettings(const settings_t *settings,
                                  struct dualwatch_config *cfg);

#ifdef __cplusplus
}
#endif

#endif // DUALWATCH_H
