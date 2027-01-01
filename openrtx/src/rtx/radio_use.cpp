/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/state.h"
#include "rtx/radio_use.h"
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
#ifdef CONFIG_HOTSPOT
#include "core/hotspot.h"
#endif
#ifdef CONFIG_USB_NET
#include "core/netbridge.h"
#endif

/*
 * Each of these returns alone: the stack of the rtx thread is small.
 */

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

bool radioUse_isBusy(const rtxStatus_t *status)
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

#ifdef CONFIG_HOTSPOT
    if (hotspot_isStarted())
        return true;
#endif

    return isTuning() || isTransferring() || isPlaying();
}
