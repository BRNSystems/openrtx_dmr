/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_PARROT

#include "core/relay_tx.h"
#include "core/auto_tx.h"
#include "core/recorder.h"
#include "core/script_guard.h"
#include "core/state.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include <errno.h>

#define START_MS 5000                ///< From the claim to the transmission.
#define LOOK_MS 100                  ///< Between two looks at the channel.
#define LOOKS 3                      ///< Quiet ones needed in a row.

static struct scriptAirtime airtime; ///< Outlives what is relayed.
static uint32_t lookedAt;
static uint8_t quietLooks;

/*
 * Not inlined: the copy of the status is large, and off the stack again
 * before a recording is opened.
 */
static bool __attribute__((noinline)) rtxInhibited(void)
{
    rtxStatus_t status = rtx_getCurrentStatus();

    // It is sent in the mode of the channel, whatever is received now
    status.rxAllAway = 0;

    return rtx_ownTxDisabled(&status, false);
}

/*
 * As the rtx thread knows it, and as the UI wants it, whichever is first.
 */
static bool inhibited(void)
{
    return state_rxOnly() || state.txDisable || state_uiBlocksOwn()
        || state_listenOnly() || state_txHeld() || rtxInhibited();
}

static bool elsewhere(void)
{
#ifdef CONFIG_SCAN
    if (state.scanReport.state != SCAN_REPORT_IDLE)
        return true;
#endif
#ifdef CONFIG_BAND_SCOPE
    if (state.scopeActive)
        return true;
#endif
#ifdef CONFIG_DUAL_WATCH
    if (state.settings.dualWatch != 0)
        return true;
#endif
    return false;
}

static void getLimits(struct scriptTxLimits *limits)
{
    limits->enabled = true;
    limits->low = 0;
    limits->high = UINT32_MAX;
    limits->longest = scriptGuard_longest(state.settings.relayTime);
    limits->share = scriptGuard_share(state.settings.relayShare);
}

int relayTx_allowed(void)
{
    if (inhibited())
        return -EPERM;

    return (rtx_isTransmitting() || elsewhere()) ? -EBUSY : 0;
}

bool relayTx_quiet(const uint32_t now)
{
    const bool quiet = rtx_channelQuiet();

    // A look is enough to know that it is not
    if (quiet == false) {
        quietLooks = 0;
        lookedAt = now;
    } else if ((now - lookedAt) >= LOOK_MS) {
        // Looks of long ago say nothing
        if ((now - lookedAt) > (2 * LOOKS * LOOK_MS))
            quietLooks = 0;
        lookedAt = now;
        if (quietLooks < LOOKS)
            quietLooks++;
    }

    return quietLooks >= LOOKS;
}

int relayTx_claim(const uint32_t ms, const uint32_t now)
{
    static const struct scriptTxRadio radio = { .busy = false };
    struct scriptTxLimits limits;
    int ret = relayTx_allowed();

    if (ret < 0)
        return ret;

    getLimits(&limits);
    ret = scriptGuard_transmit(&airtime, &limits, &radio, now);
    if (ret < 0)
        return ret;

    if (ms > scriptGuard_left(&airtime, &limits)) {
        airtime.owned = false;
        return -EAGAIN;
    }

    if (autoTx_take(now) == false) {
        airtime.owned = false;
        return -EAGAIN;
    }

    // It starts at once: what comes later is the user's
    airtime.until = now + START_MS;
    quietLooks = 0;
    return 0;
}

bool relayTx_active(void)
{
    return airtime.owned;
}

uint32_t relayTx_longest(void)
{
    return scriptGuard_longest(state.settings.relayTime);
}

static void stop(void)
{
    struct recorderStatus recorder;

    recorder_getStatus(&recorder);
    if (recorder.state == RECORDER_SENDING)
        recorder_stop();
    rtx_stopTx();
}

void relayTx_run(const uint32_t now)
{
    if (airtime.owned == false)
        return;

    const uint32_t freq = rtx_isTransmitting() ? rtx_getTxFrequency() : 0;
    const bool ptt = platform_getPttStatus();
    const bool wasRunning = airtime.running;
    struct scriptTxLimits limits;

    getLimits(&limits);
    const bool over = scriptGuard_watch(&airtime, &limits, freq, ptt, now);

    if (wasRunning && !airtime.running)
        airtime.owned = false;
    // Also before it started: a file may already be open
    if (over || (airtime.owned && inhibited()))
        stop();
}

#endif // CONFIG_PARROT
