/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/script_guard.h"
#include "core/hostlink.h"
#include "core/hostlink_config.h"
#include "core/hostlink_foxhunt.h"
#include "core/hostlink_kiss.h"
#include "core/hostlink_log.h"
#include "core/hostlink_m17.h"
#include "core/hostlink_recorder.h"
#include "core/hostlink_scan.h"
#include "core/hostlink_scope.h"
#include "core/hostlink_shift.h"
#include "core/hostlink_xfer.h"
#include "core/settings_table.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <string.h>

#define WINDOW_S 300    ///< Seconds the share of time is held for.
#define CLAIM_MS 60000  ///< From a command to its transmission.
#define FOLLOW_MS 15000 ///< From one to the next: past an ACK timeout.
#define REFILL_MS 1000
#define PERCENT 100
#define MS_PER_S 1000

#define OP(n) (1U << (n)) ///< An operation in a mask.

/*
 * Commands scripts may send whatever their payload. The rest of the
 * commands without operations is refused or below.
 */
static const uint8_t allowed[] = {
    HOSTLINK_CMD_PING,          HOSTLINK_CMD_STATUS,
    HOSTLINK_CMD_SET_FREQ,      HOSTLINK_CMD_SET_MODE,
    HOSTLINK_CMD_SET_DMR,       HOSTLINK_CMD_SET_POWER,
    HOSTLINK_CMD_MEMORY,        HOSTLINK_CMD_CRASH_REPORT,
    HOSTLINK_CMD_STACKS,        HOSTLINK_CMD_SET_SQUELCH,
    HOSTLINK_CMD_NVM_INFO,      HOSTLINK_CMD_NVM_READ,
    HOSTLINK_CMD_TRACE,         HOSTLINK_CMD_FS_INFO,
    HOSTLINK_CMD_FS_LIST,       HOSTLINK_CMD_FS_STAT,
    HOSTLINK_CMD_FS_READ,       HOSTLINK_CMD_CPS_READ,
    HOSTLINK_CMD_SET_BANDWIDTH, HOSTLINK_CMD_CHANNEL,
};

/*
 * Commands with operations, the first payload byte: which are allowed and
 * which transmit.
 */
static const struct {
    uint8_t cmd;
    uint16_t allowed;
    uint16_t transmit;
} withOps[] = {
    { HOSTLINK_CMD_SCAN,
      OP(HOSTLINK_SCAN_STATUS) | OP(HOSTLINK_SCAN_START)
          | OP(HOSTLINK_SCAN_STOP) | OP(HOSTLINK_SCAN_DELETE)
          | OP(HOSTLINK_SCAN_SKIP_GET) | OP(HOSTLINK_SCAN_SKIP_SET)
          | OP(HOSTLINK_SCAN_SKIP_CLEAR) | OP(HOSTLINK_SCAN_SETTINGS_GET)
          | OP(HOSTLINK_SCAN_PRIORITY_GET) | OP(HOSTLINK_SCAN_PRIORITY_SET),
      0 },
    { HOSTLINK_CMD_DUAL_WATCH,
      OP(HOSTLINK_DUAL_STATUS) | OP(HOSTLINK_DUAL_SELECT)
          | OP(HOSTLINK_DUAL_ENABLE) | OP(HOSTLINK_DUAL_GET),
      0 },
    { HOSTLINK_CMD_SCOPE,
      OP(HOSTLINK_SCOPE_GET) | OP(HOSTLINK_SCOPE_START)
          | OP(HOSTLINK_SCOPE_STOP) | OP(HOSTLINK_SCOPE_SET)
          | OP(HOSTLINK_SCOPE_LISTEN) | OP(HOSTLINK_SCOPE_READ),
      0 },
    { HOSTLINK_CMD_FOX_HUNT,
      OP(HOSTLINK_FOX_GET) | OP(HOSTLINK_FOX_START) | OP(HOSTLINK_FOX_STOP)
          | OP(HOSTLINK_FOX_RESET) | OP(HOSTLINK_FOX_SET),
      0 },
    { HOSTLINK_CMD_SSTV,
      OP(HOSTLINK_SSTV_STATUS) | OP(HOSTLINK_SSTV_GET_SETTINGS)
          | OP(HOSTLINK_SSTV_SAVE_STATUS),
      OP(HOSTLINK_SSTV_SEND) },
    { HOSTLINK_CMD_C6000,
      OP(HOSTLINK_C6000_STATUS) | OP(HOSTLINK_C6000_GET_DEVIATION)
          | OP(HOSTLINK_C6000_GET_OPTIONS),
      0 },
    { HOSTLINK_CMD_LOG,
      OP(HOSTLINK_LOG_INFO) | OP(HOSTLINK_LOG_READ) | OP(HOSTLINK_LOG_HEARD),
      0 },
    { HOSTLINK_CMD_SHIFT,
      OP(HOSTLINK_SHIFT_GET) | OP(HOSTLINK_SHIFT_SET)
          | OP(HOSTLINK_SHIFT_TX_STATUS),
      0 },
    { HOSTLINK_CMD_M17,
      OP(HOSTLINK_M17_STATUS) | OP(HOSTLINK_M17_BERT_CLEAR)
          | OP(HOSTLINK_M17_DEST),
      OP(HOSTLINK_M17_BERT) | OP(HOSTLINK_M17_COMMAND) },
    { HOSTLINK_CMD_RECORDER,
      OP(HOSTLINK_RECORDER_STATUS) | OP(HOSTLINK_RECORDER_RECORD)
          | OP(HOSTLINK_RECORDER_STOP) | OP(HOSTLINK_RECORDER_PLAY)
          | OP(HOSTLINK_RECORDER_PAUSE),
      OP(HOSTLINK_RECORDER_SEND) },
    { HOSTLINK_CMD_CONFIG, OP(HOSTLINK_CONFIG_PROFILE_DIFF), 0 },
    { HOSTLINK_CMD_KISS, OP(HOSTLINK_KISS_STATUS), OP(HOSTLINK_KISS_SEND) },
    { HOSTLINK_CMD_XFER, OP(HOSTLINK_XFER_STATUS) | OP(HOSTLINK_XFER_CANCEL),
      OP(HOSTLINK_XFER_SEND) | OP(HOSTLINK_XFER_SHARE) },
};

/*
 * Settings scripts may change: the starts of their names. None makes the
 * radio transmit, now or later, or holds a limit.
 */
static const char *const writable[] = {
    "brightness",    "contrast",    "display_timer", "sql_",
    "noise_sql",     "vp_",         "battery_icon",  "battery_warn",
    "volume_",       "msg_modes",   "msg_rows",      "smeter_",
    "text_scroll",   "theme",
    "scope_",        "fox_",        "scan_",         "dual_",
    "rec_",          "gps_enabled", "gps_format",    "gps_survey",
    "gpx_log",       "pocsag_save", "pocsag_copies", "sstv_save",     "sstv_speaker",
    "sstv_keep",     "event_log",   "log_level",     "blackout",
    "dmr_tg_filter", "dmr_cc_any",  "dmr_cc_finder", "m17_can_rx",
    "home_screen",   "audio_rate",
};

/*
 * Parts of a name that take a setting off that list again.
 */
static const char *const notWritable[] = { "tx", "ptt" };

static uint8_t opAccess(const uint8_t cmd, const uint8_t op)
{
    for (size_t i = 0; i < ARRAY_SIZE(withOps); i++) {
        if (withOps[i].cmd != cmd)
            continue;
        if (op >= (8 * sizeof(withOps[i].allowed)))
            return SCRIPT_ACCESS_DENIED;
        if ((withOps[i].transmit & OP(op)) != 0)
            return SCRIPT_ACCESS_TRANSMIT;
        if ((withOps[i].allowed & OP(op)) != 0)
            return SCRIPT_ACCESS_ALLOWED;
    }

    return SCRIPT_ACCESS_DENIED;
}

uint8_t scriptGuard_access(const uint8_t cmd, const uint8_t *arg,
                           const size_t len)
{
    switch (cmd) {
        case HOSTLINK_CMD_SEND_SMS:
        case HOSTLINK_CMD_SEND_DMR_DATA:
        case HOSTLINK_CMD_SEND_DMR_BURSTS:
        case HOSTLINK_CMD_AUDIO:
            return SCRIPT_ACCESS_TRANSMIT;
        case HOSTLINK_CMD_PTT:
            return ((len == 1) && (arg[0] == 0)) ? SCRIPT_ACCESS_ALLOWED :
                                                   SCRIPT_ACCESS_TRANSMIT;
        case HOSTLINK_CMD_M17:
            if ((len == 2) && (arg[0] == HOSTLINK_M17_BERT)
                && (arg[1] != M17_BERT_TX))
                return SCRIPT_ACCESS_ALLOWED;
            break;
        case HOSTLINK_CMD_CONFIG:
            // Never what a profile asks for: it may transmit
            if ((len > 2) && (arg[0] == HOSTLINK_CONFIG_PROFILE_LOAD)
                && (arg[1] == 0))
                return SCRIPT_ACCESS_ALLOWED;
            break;
        default:
            break;
    }

    if (memchr(allowed, cmd, sizeof(allowed)) != NULL)
        return SCRIPT_ACCESS_ALLOWED;

    return (len > 0) ? opAccess(cmd, arg[0]) : SCRIPT_ACCESS_DENIED;
}

bool scriptGuard_settingWritable(const uint16_t id)
{
    const struct settingInfo *info = settings_info(id);

    if ((info == NULL) || ((info->flags & SETTING_SECRET) != 0))
        return false;

    for (size_t i = 0; i < ARRAY_SIZE(notWritable); i++) {
        if (strstr(info->name, notWritable[i]) != NULL)
            return false;
    }
    for (size_t i = 0; i < ARRAY_SIZE(writable); i++) {
        if (strncmp(info->name, writable[i], strlen(writable[i])) == 0)
            return true;
    }

    return false;
}

bool scriptGuard_settingReadable(const uint16_t id)
{
    const struct settingInfo *info = settings_info(id);

    return (info != NULL) && ((info->flags & SETTING_SECRET) == 0)
        && (info->type != SETTING_BYTES);
}

/*
 * Time on the air
 */

static bool before(const uint32_t now, const uint32_t time)
{
    return (int32_t)(now - time) < 0;
}

static bool inLimits(const struct scriptTxLimits *limits, const uint32_t freq)
{
    return (freq >= limits->low) && (freq <= limits->high);
}

uint32_t scriptGuard_longest(const uint8_t choice)
{
    static const uint8_t seconds[SCRIPT_TX_TIMES] = { 5, 10, 30, 60, 120, 180 };

    return seconds[choice % SCRIPT_TX_TIMES] * MS_PER_S;
}

uint8_t scriptGuard_share(const uint8_t choice)
{
    static const uint8_t percent[SCRIPT_TX_SHARES] = { 1, 5, 10, 25, 50 };

    return percent[choice % SCRIPT_TX_SHARES];
}

static uint32_t capacity(const struct scriptTxLimits *limits)
{
    return (uint32_t)WINDOW_S * MS_PER_S / PERCENT * limits->share;
}

static void refill(struct scriptAirtime *air,
                   const struct scriptTxLimits *limits, const uint32_t now)
{
    const uint32_t seconds = (now - air->refilled) / REFILL_MS;

    if (seconds == 0)
        return;

    air->refilled += seconds * REFILL_MS;
    // All of it is forgotten, also what a larger share allowed before; and
    // no overflow in the product below
    if (seconds >= WINDOW_S) {
        air->used = 0;
        return;
    }

    const uint32_t gone = seconds * REFILL_MS / PERCENT * limits->share;
    air->used = (air->used > gone) ? (air->used - gone) : 0;
}

uint32_t scriptGuard_left(const struct scriptAirtime *air,
                          const struct scriptTxLimits *limits)
{
    const uint32_t most = capacity(limits);

    return (air->used < most) ? (most - air->used) : 0;
}

int scriptGuard_transmit(struct scriptAirtime *air,
                         const struct scriptTxLimits *limits,
                         const struct scriptTxRadio *radio, const uint32_t now)
{
    if (limits->enabled == false)
        return -EACCES;
    if (radio->txDisabled)
        return -EPERM;
    if (radio->busy)
        return -EBUSY;

    for (size_t i = 0; i < SCRIPT_TX_FREQS; i++) {
        if ((radio->freq[i] != 0) && !inLimits(limits, radio->freq[i]))
            return -ERANGE;
    }

    refill(air, limits, now);
    if (air->used >= capacity(limits))
        return -EAGAIN;

    air->until = now + CLAIM_MS;
    air->owned = true;
    return 0;
}

bool scriptGuard_watch(struct scriptAirtime *air,
                       const struct scriptTxLimits *limits, const uint32_t freq,
                       const bool ptt, const uint32_t now)
{
    refill(air, limits, now);

    if (ptt || (freq == 0)) {
        if (air->running) {
            air->running = false;
            air->until = now + FOLLOW_MS;
        }
        // The user's own, while a message of a script may still wait
        if (!before(now, air->until))
            air->owned = false;
        return false;
    }

    if (air->running == false) {
        if ((air->owned == false) || !before(now, air->until))
            return false;
        air->running = true;
        air->start = now;
        air->last = now;
    }

    air->used += now - air->last;
    air->last = now;

    return (limits->enabled == false) || !inLimits(limits, freq)
        || ((now - air->start) >= limits->longest)
        || (air->used >= capacity(limits));
}
