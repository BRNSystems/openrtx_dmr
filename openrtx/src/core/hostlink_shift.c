/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include "core/hostlink.h"
#include "core/event.h"
#include "core/hostlink_shift.h"
#include "core/state.h"
#include "core/ui.h"
#include "core/utils.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

#ifdef CONFIG_BANDPLAN
#include "core/bandplan.h"
#endif

#define GET_BYTES 23       ///< HOSTLINK_SHIFT_GET response.
#define TX_STATUS_BYTES 15 ///< HOSTLINK_SHIFT_TX_STATUS response.

#ifdef CONFIG_BANDPLAN

static int shiftGet(uint8_t *resp, size_t *respLen)
{
    pthread_mutex_lock(&state_mutex);
    const uint32_t rx = state.channel.rx_frequency;
    const uint32_t tx = state.channel.tx_frequency;
    const uint8_t region = state.settings.bandplan_region;
    resp[0] = region;
    resp[1] = state.settings.shift_auto;
    pthread_mutex_unlock(&state_mutex);

    const uint32_t offset = (tx > rx) ? (tx - rx) : (rx - tx);

    resp[2] = bandplan_direction(rx, tx);
    putLe32(resp + 3, rx);
    putLe32(resp + 7, tx);
    putLe32(resp + 11, offset);
    putLe32(resp + 15, (uint32_t)bandplan_shift(rx, region));
    putLe32(resp + 19, bandplan_offset(rx, region));
    *respLen = GET_BYTES;

    return 0;
}

/*
 * Offset 0 takes the band's usual offset, as the key does.
 */
static int shiftSet(const uint8_t *arg, const size_t len)
{
    if ((len != 5) || (arg[0] >= SHIFT_DIRECTIONS))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state_ownChannel();
    const uint32_t rx = state.channel.rx_frequency;
    uint32_t offset = getLe32(arg + 1);
    if (offset == 0)
        offset = bandplan_offset(rx, state.settings.bandplan_region);

    const uint32_t tx = bandplan_txFrequency(rx, arg[0], offset);
    if (hostlink_freqOk(tx) == false) {
        pthread_mutex_unlock(&state_mutex);
        return -ERANGE;
    }

    state.channel.tx_frequency = tx;
    pthread_mutex_unlock(&state_mutex);
    ui_pushEvent(EVENT_HOST, 0);

    return 0;
}

static int shiftSettings(const uint8_t *arg, const size_t len)
{
    if ((len != 2) || (arg[0] >= BANDPLAN_REGIONS) || (arg[1] > 1))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state.settings.bandplan_region = arg[0];
    state.settings.shift_auto = arg[1];
    pthread_mutex_unlock(&state_mutex);

    return 0;
}

#endif // CONFIG_BANDPLAN

#ifdef CONFIG_TX_STATUS

static int txStatus(uint8_t *resp, size_t *respLen)
{
    const uint32_t txMs = rtx_txTimeMs();

    resp[0] = (txMs != 0);
    putLe32(resp + 1, txMs);
    putLe32(resp + 5, rtx_txPower());
    putLe16(resp + 9, platform_getVbat());
    resp[11] = platform_getMicLevel();
    putLe16(resp + 12, txstatus_timerS(state.settings.tx_timer));
    resp[14] = state.settings.tx_status;
    *respLen = TX_STATUS_BYTES;

    return 0;
}

#endif // CONFIG_TX_STATUS

int hostlink_shiftCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                          size_t *respLen)
{
    *respLen = 0;
    if (len < 1)
        return -EINVAL;

    const uint8_t *opArg = arg + 1;
    const size_t opLen = len - 1;
    (void)opArg;
    (void)resp;

    switch (arg[0]) {
#ifdef CONFIG_BANDPLAN
        case HOSTLINK_SHIFT_GET:
            return (opLen == 0) ? shiftGet(resp, respLen) : -EINVAL;
        case HOSTLINK_SHIFT_SET:
            return shiftSet(opArg, opLen);
        case HOSTLINK_SHIFT_SETTINGS:
            return shiftSettings(opArg, opLen);
#endif
#ifdef CONFIG_TX_STATUS
        case HOSTLINK_SHIFT_TX_STATUS:
            return (opLen == 0) ? txStatus(resp, respLen) : -EINVAL;
#endif
        default:
            return (arg[0] <= HOSTLINK_SHIFT_TX_STATUS) ? -ENOTSUP : -EINVAL;
    }
}
