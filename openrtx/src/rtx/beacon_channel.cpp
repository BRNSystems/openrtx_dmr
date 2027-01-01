/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_APRS_AUTO

#include "core/auto_tx.h"
#include "core/scope.h"
#include "core/state.h"
#include "core/tx_power.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/beacon_channel.h"
#include "rtx/radio_use.h"
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#endif

/*
 * Not inlined: the stack of the rtx thread is small.
 */
static bool __attribute__((noinline)) isRecorderBusy()
{
#ifdef CONFIG_VOICE_RECORDER
    struct recorderStatus recorder;
    recorder_getStatus(&recorder);
    return recorder.state != RECORDER_IDLE;
#else
    return false;
#endif
}

uint8_t beaconChannel_hold(const rtxStatus_t *status)
{
    if (status->aprsAway != 0)
        return APRS_HOLD_AWAY;

    const freq_t frequency = state.settings.aprsFrequency;
    const bool here = (status->opMode == OPMODE_APRS);
    if (!here && (frequency == 0))
        return APRS_HOLD_MODE;
    if (!here && !scope_inBand(frequency, platform_getHwInfo()))
        return APRS_HOLD_FREQUENCY;
    if (rtx_ownTxDisabled(status, false) || !autoTx_left((uint32_t)getTick()))
        return APRS_HOLD_TX;
    if (here)
        return (status->pttLocked != 0) ? APRS_HOLD_RADIO : APRS_HOLD_NONE;

    const bool isBusy = radioUse_isBusy(status) || isRecorderBusy();
    return isBusy ? APRS_HOLD_RADIO : APRS_HOLD_NONE;
}

void beaconChannel_tune(rtxStatus_t *status)
{
    const settings_t *s = &state.settings;

    status->opMode = OPMODE_APRS;
    status->rxFrequency = s->aprsFrequency;
    status->txFrequency = s->aprsFrequency;
    status->bandwidth = (s->aprsWide != 0) ? BW_25 : BW_12_5;
    status->rxToneEn = 0;
    status->txToneEn = 0;
    status->rxSave = 0;
    // Neither the PTT nor anything else but the beacon is for this channel
    status->pttLocked = 1;
    status->aprsAway = 1;

    // 0 keeps the power of the channel
    if ((s->aprsPower == 0) || (s->aprsPower > TX_POWER_LEVEL_COUNT))
        return;
    const uint8_t level = s->aprsPower - 1;
#ifdef CONFIG_MASTER_TX_POWER
    status->txPowerLevel = level;
#endif
    status->txPower = tx_power_level_mw(level);
}

#endif // CONFIG_APRS_AUTO
