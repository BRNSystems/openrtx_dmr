/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCAN_H
#define SCAN_H

#include "core/cps.h"
#include "core/settings.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Scan engine (docs/specs/scan.md): steps through a list of entries, stops
 * on a signal and resumes by the chosen rule. An entry is a position in the
 * list, 0 to count - 1; what it stands for (a channel, a bank member, a VFO
 * frequency) is up to the caller, which tunes it. Pure logic: no radio, no
 * clock, no codeplug access.
 */

/**
 * When a scan stopped on a signal moves on.
 */
enum scanResume {
    SCAN_RESUME_CARRIER = 0, ///< When the signal drops plus the hang time.
    SCAN_RESUME_DWELL = 1,   ///< After the dwell time, signal or not.
    SCAN_RESUME_NEVER = 2,   ///< Never: the scan ends on the channel.
};

/**
 * What PTT does while the scan seeks.
 */
enum scanPtt {
    SCAN_PTT_JUMP = 0, ///< Back to the start channel, transmit there.
    SCAN_PTT_STAY = 1, ///< Transmit on the channel being passed.
};

/**
 * How long a channel deleted during a scan is left out.
 */
enum scanDelete {
    SCAN_DELETE_SCAN = 0,  ///< Until the scan ends.
    SCAN_DELETE_POWER = 1, ///< Until the radio is turned off.
};

/**
 * What the caller does after a call to the engine.
 */
enum scanAction {
    SCAN_STAY = 0, ///< Keep the entry tuned now.
    SCAN_TUNE = 1, ///< Tune the entry at scan_position().
    SCAN_END = 2,  ///< The scan is over; nothing to tune.
};

/**
 * Times of the engine and limits of the settings, in ms. Detection times
 * are estimates (docs/specs/scan.md, "Hardware facts"), to be checked on
 * the radio.
 */
enum scanTime {
    SCAN_GUARD_MS = 90,         ///< Retune to a trusted activity flag.
    SCAN_LISTEN_FM_MS = 60,     ///< FM: squelch decision after the guard.
    SCAN_LISTEN_DMR_MS = 360,   ///< DMR: one superframe to sync.
    SCAN_LISTEN_M17_MS = 160,   ///< M17: four 40 ms frames to lock.
    SCAN_LISTEN_YSF_MS = 200,   ///< YSF: two 100 ms frames to lock.
    SCAN_LISTEN_NXDN_MS = 200,  ///< NXDN: two sync words 80 ms apart.
    SCAN_LISTEN_DSTAR_MS = 460, ///< D-STAR: from one data sync to the next.
    SCAN_LISTEN_P25_MS = 240,   ///< P25: a voice unit and its identifier.
    SCAN_LISTEN_TONE_MS = 250,  ///< FM with an RX tone: tone decoding.
    SCAN_SETTING_STEP_MS = 100, ///< Unit of the hang and dwell settings.
    SCAN_HANG_MIN_MS = 500,
    SCAN_HANG_MAX_MS = 10000,
    SCAN_HANG_DEFAULT_MS = 2000,
    SCAN_DWELL_MIN_MS = 1000,
    SCAN_DWELL_MAX_MS = 25000,
    SCAN_DWELL_DEFAULT_MS = 5000,
    SCAN_PRIORITY_MIN_S = 1,
    SCAN_PRIORITY_MAX_S = 30,
    SCAN_PRIORITY_DEFAULT_S = 2,
    SCAN_TIME_UNIT_MS = 10, ///< Unit of the guard and listen settings.
    SCAN_GUARD_MIN_MS = 20,
    SCAN_GUARD_MAX_MS = 300,
    SCAN_LISTEN_MIN_MS = 20,
    SCAN_LISTEN_MAX_MS = 1000,
};

/**
 * Listening times of the settings, index of settings_t.scanListen.
 */
enum scanListenKind {
    SCAN_LISTEN_KIND_FM = 0,   ///< FM without an RX tone.
    SCAN_LISTEN_KIND_TONE = 1, ///< FM with an RX tone.
    SCAN_LISTEN_KIND_DMR = 2,  ///< DMR and DMR2.
    SCAN_LISTEN_KIND_M17 = 3,
    SCAN_LISTEN_KIND_YSF = 4,  ///< System Fusion and NXDN.
    SCAN_LISTEN_KINDS,
};

/**
 * Requests of the host link to the scan of the UI (EVENT_HOST with
 * HOST_EVENT_SCAN).
 */
enum scanRequest {
    SCAN_REQUEST_START_MEM = 0, ///< Scan the bank or all channels.
    SCAN_REQUEST_START_VFO = 1, ///< Scan the VFO edges.
    SCAN_REQUEST_STOP = 2,      ///< As ESC.
    SCAN_REQUEST_DELETE = 3,    ///< Nuisance delete, as '*'.
};

/**
 * State of the scan in struct scanReport.
 */
enum scanReportState {
    SCAN_REPORT_IDLE = 0, ///< No scan.
    SCAN_REPORT_SEEK = 1, ///< Looking for a signal.
    SCAN_REPORT_STOP = 2, ///< Stopped on a signal.
};

/**
 * Flags of struct scanReport.
 */
enum scanReportFlag {
    SCAN_REPORT_VFO = 0x01,      ///< A VFO scan, else a channel scan.
    SCAN_REPORT_PRIORITY = 0x02, ///< The priority channel is tuned.
    SCAN_REPORT_MEM_OK = 0x04,   ///< Idle: a channel scan can start.
    SCAN_REPORT_VFO_OK = 0x08,   ///< Idle: a VFO scan can start.
};

/**
 * What the UI publishes of its scan, in state.scanReport, for the host
 * link. Written by the UI thread under the state mutex.
 */
struct scanReport {
    uint32_t position;    ///< Entry tuned.
    uint32_t rxFrequency; ///< RX frequency tuned, Hz.
    uint16_t channel;     ///< Channel index, UINT16_MAX on a VFO scan.
    uint8_t state;        ///< enum scanReportState.
    uint8_t flags;        ///< enum scanReportFlag.
    uint8_t deleted;      ///< Channels deleted in this scan.
    uint8_t generation;   ///< Changes when the state changes.
};

/**
 * Most entries one scan can nuisance-delete.
 */
#define SCAN_MAX_DELETED 16

/**
 * Callbacks into the owner of the list.
 */
struct scan_ops {
    /**
     * Whether an entry is left out: not valid, a mode not built in, marked
     * to skip.
     *
     * @param ctx: the context given to scan_start().
     * @param pos: entry.
     * @return true to leave it out.
     */
    bool (*skip)(void *ctx, uint32_t pos);

    /**
     * How long to look for a signal on an entry after the guard time.
     *
     * @param ctx: the context given to scan_start().
     * @param pos: entry.
     * @return listening time in ms, scan_listenTime() of its mode.
     */
    uint16_t (*listenTime)(void *ctx, uint32_t pos);
};

/**
 * Timing of one scan.
 */
struct scan_config {
    uint16_t guardMs; ///< After a retune, activity is ignored this long.
    uint16_t hangMs;  ///< SCAN_RESUME_CARRIER: quiet time before moving on.
    uint16_t dwellMs; ///< SCAN_RESUME_DWELL: time on a stop.
    uint8_t resume;   ///< enum scanResume.
};

/**
 * State of one scan. Fields are private to core/scan.c.
 */
struct scan {
    const struct scan_ops *ops;
    void *ctx;
    uint32_t count;      ///< Entries in the list.
    uint32_t home;       ///< Entry tuned when the scan started.
    uint32_t position;   ///< Entry tuned now.
    uint32_t tunedAt;    ///< Time of the last retune, ms.
    uint32_t heardAt;    ///< Stop time, then last activity, ms.
    uint32_t deleted[SCAN_MAX_DELETED];
    uint32_t priorityAt; ///< End of the last look at the priority entry.
    uint32_t returnPos;  ///< Entry to go back to after the priority.
    struct scan_config cfg;
    uint16_t listenMs;   ///< Listening time of the entry.
    uint16_t priorityMs; ///< Priority interval, 0: no priority entry.
    uint8_t nDeleted;
    uint8_t state;       ///< Seeking, stopped or idle.
    bool onPriority;     ///< The priority entry is tuned.
    bool returnHold;     ///< Stopped on returnPos before the priority.
    bool priorityOnStop; ///< Look at the priority while stopped too.
};

/**
 * Start a scan of count entries from home: the first entry visited is the
 * next one after home that is not skipped, wrapping round, home itself
 * last. The caller then tunes scan_position().
 *
 * @param s: scan state.
 * @param ops: callbacks, kept until the scan ends.
 * @param ctx: context passed to the callbacks.
 * @param cfg: timing, copied.
 * @param count: number of entries.
 * @param home: entry tuned now.
 * @param now: time in ms.
 * @return 0 on success, -EINVAL for an empty list or home out of it,
 * -ENOENT if every entry is skipped.
 */
int scan_start(struct scan *s, const struct scan_ops *ops, void *ctx,
               const struct scan_config *cfg, uint32_t count, uint32_t home,
               uint32_t now);

/**
 * End the scan. The tuned entry is left to the caller: scan_position() to
 * stay, scan_home() to go back.
 *
 * @param s: scan state.
 */
void scan_stop(struct scan *s);

/**
 * Advance the scan. Call it periodically, at least as often as the shortest
 * time of the configuration.
 *
 * @param s: scan state.
 * @param now: time in ms.
 * @param activity: the receiver hears its mode on the tuned entry
 * (rtx_rxActivity()).
 * @return what the caller does next.
 */
enum scanAction scan_tick(struct scan *s, uint32_t now, bool activity);

/**
 * Move to the next entry now, whatever the state.
 *
 * @param s: scan state.
 * @param now: time in ms.
 * @return SCAN_TUNE, SCAN_STAY if the tuned entry is the only one left, or
 * SCAN_END if none is left.
 */
enum scanAction scan_next(struct scan *s, uint32_t now);

/**
 * Tune a given entry next and look for a signal there, as if the scan had
 * stepped to it. Lets a caller such as dual watch pick the entry itself.
 *
 * @param s: scan state.
 * @param pos: entry, below the count.
 * @param now: time in ms.
 */
void scan_goto(struct scan *s, uint32_t pos, uint32_t now);

/**
 * Look at a priority entry every intervalMs during the scan: when the scan
 * moves on from an entry, and, if onStop, while it is stopped on one. The
 * priority
 * entry is position count, outside the list: the callbacks get pos ==
 * count for it. On a signal there the scan stops on it, as on any entry;
 * else it goes back where it was. scan_start() turns the priority off.
 *
 * @param s: running scan.
 * @param intervalMs: time between two looks, 0 to turn the priority off.
 * @param onStop: also look while stopped on a signal.
 * @param now: time in ms, from which the first interval counts.
 */
void scan_setPriority(struct scan *s, uint16_t intervalMs, bool onStop,
                      uint32_t now);

/**
 * @param s: scan state.
 * @return true while the priority entry is tuned (scan_position() is then
 * the count).
 */
bool scan_onPriority(const struct scan *s);

/**
 * Leave the tuned entry out for the rest of this scan (nuisance delete).
 * On the priority entry, turns the priority off for this scan.
 * The scan stays on it until scan_next() is called.
 *
 * @param s: scan state.
 * @return 0 on success, -ENOSPC when SCAN_MAX_DELETED are deleted already.
 */
int scan_delete(struct scan *s);

/**
 * @param s: scan state.
 * @return true from scan_start() until the scan ends.
 */
bool scan_running(const struct scan *s);

/**
 * @param s: scan state.
 * @return true while the scan is stopped on a signal.
 */
bool scan_stopped(const struct scan *s);

/**
 * @param s: scan state.
 * @return the entry to tune now.
 */
uint32_t scan_position(const struct scan *s);

/**
 * @param s: scan state.
 * @return the entry that was tuned when the scan started.
 */
uint32_t scan_home(const struct scan *s);

/**
 * @param s: scan state.
 * @return the number of entries deleted in this scan.
 */
uint8_t scan_deletedCount(const struct scan *s);

/**
 * Listening time of an operating mode, for scan_ops.listenTime.
 *
 * @param mode: enum opmode.
 * @return ms; 0 for a mode the scan cannot detect, which should be skipped.
 */
uint16_t scan_listenTime(uint8_t mode);

/**
 * Listening time of a channel: that of its mode, longer on an FM channel
 * with an RX tone or code, which the squelch waits for.
 *
 * @param channel: channel.
 * @return ms; 0 for a mode the scan cannot detect.
 */
uint16_t scan_channelListenTime(const channel_t *channel);

/**
 * Listening time of a channel from the settings.
 *
 * @param settings: checked settings.
 * @param channel: the channel.
 * @return listening time in ms, 0 for a mode the scan cannot detect.
 */
uint16_t scan_channelListenSetting(const settings_t *settings,
                                   const channel_t *channel);

/**
 * Put the scan settings in range: an out-of-range value, as an erased
 * settings field, becomes its default.
 *
 * @param settings: settings to check.
 */
void scan_checkSettings(settings_t *settings);

/**
 * Priority channel of the settings.
 *
 * @param settings: checked settings.
 * @param channel: the channel index, when there is one.
 * @return true if a priority channel is set.
 */
bool scan_priorityChannel(const settings_t *settings, uint16_t *channel);

/**
 * Timing of a scan from the settings.
 *
 * @param settings: checked settings.
 * @param cfg: timing to fill.
 */
void scan_configFromSettings(const settings_t *settings,
                             struct scan_config *cfg);

#ifdef __cplusplus
}
#endif

#endif // SCAN_H
