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
#ifdef CONFIG_FILE_TRANSFER
#include "core/xfer.h"
#endif
#ifdef CONFIG_GAMES
#include "core/game_link.h"
#endif
#ifdef CONFIG_SATELLITES
#include "core/sat_track.h"
#endif
#ifdef CONFIG_TONE_SEARCH
#include "core/tone_search.h"
#endif
#ifdef CONFIG_USB_NET
#include "core/netbridge.h"
#endif
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#endif

/*
 * What runs for a longer time on the channel tuned, or tunes the radio. Each
 * of these returns alone: the stack of the rtx thread is small.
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

static bool __attribute__((noinline)) isTransferring()
{
#ifdef CONFIG_FILE_TRANSFER
    struct xferStatus transfer;
    xfer_status(&transfer);
    return transfer.state == FILEXFER_ACTIVE;
#else
    return false;
#endif
}

static bool __attribute__((noinline)) isPlaying()
{
#ifdef CONFIG_GAMES
    struct gameLinkStatus game;
    gameLink_status(&game);
    return (game.state != GAME_SESSION_CLOSED)
        && (game.state != GAME_SESSION_ENDED);
#else
    return false;
#endif
}

static bool isTuning()
{
    bool tuning = false;

#ifdef CONFIG_SCAN
    tuning = tuning || (state.scanReport.state != SCAN_REPORT_IDLE);
#endif
#ifdef CONFIG_DUAL_WATCH
    tuning = tuning || state.dualAway;
#endif
#ifdef CONFIG_EMCOM
    tuning = tuning || state.scheduleAway;
#endif
#ifdef CONFIG_FOX_HUNT
    tuning = tuning || state.foxActive;
#endif
#ifdef CONFIG_SATELLITES
    tuning = tuning || satTrack_running();
#endif
#ifdef CONFIG_TONE_SEARCH
    uint16_t index;
    const uint8_t search = rtx_toneSearchState(&index);
    tuning = tuning || (search == TONE_SEARCH_RUNNING);
#endif

    return tuning;
}

static bool isRadioBusy(const rtxStatus_t *status)
{
    // The gateway's channel, or a sweep of the scope
    if ((status->pttLocked != 0) || (status->opMode == OPMODE_NONE)
        || (status->opMode == OPMODE_SCOPE))
        return true;
#ifdef CONFIG_M17_BERT
    if (status->m17BertMode != M17_BERT_OFF)
        return true;
#endif
#ifdef CONFIG_DMR
    if (status->dmrEmergencyOn != 0)
        return true;
#endif
#ifdef CONFIG_USB_NET
    if (netbridge_active())
        return true;
#endif

    return isTuning() || isRecorderBusy() || isTransferring() || isPlaying();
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

    return isRadioBusy(status) ? APRS_HOLD_RADIO : APRS_HOLD_NONE;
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
