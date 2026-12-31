/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_DMR_ROAM

#include "core/dmr_roam.h"
#include "core/gateway.h"
#include "core/scan.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_scan.h"

static struct dmrRoam roam;
static uint16_t entries[DMR_ROAM_MAX]; // Positions in the channel list
static uint32_t heardAt;               // When the repeater was heard last
static freq_t watched;                 // Its receive frequency
static bool roaming;                   // A round runs

/*
 * A channel of the list on the MEM screen: the zone, or all channels.
 */
static bool readEntry(const uint16_t pos, channel_t *channel)
{
    int index = pos;

    if (state.bank_enabled)
        index = cps_readBankData(state.bank, pos);

    if ((index < 0) || (cps_readChannel(channel, index) < 0))
        return false;

    cps_checkTones(channel);
    return true;
}

static bool isRepeater(const channel_t *ch)
{
    return (ch->mode == OPMODE_DMR) && (ch->rx_frequency != ch->tx_frequency)
        && _ui_freq_check_limits(ch->rx_frequency)
        && _ui_freq_check_limits(ch->tx_frequency);
}

/*
 * Collect the repeaters of the list with the contact of the one in use,
 * which comes first.
 */
static uint8_t findGroup(void)
{
    const channel_t *own = &state.channel;
    channel_t ch;
    uint8_t count = 1;

    entries[0] = state.channel_index;
    for (uint16_t pos = 0; count < DMR_ROAM_MAX; pos++) {
        if (readEntry(pos, &ch) == false)
            break;

        const bool same = (ch.rx_frequency == own->rx_frequency)
                       && (ch.dmr.rxColorCode == own->dmr.rxColorCode);
        if (isRepeater(&ch) && !same
            && (ch.dmr.contact_index == own->dmr.contact_index))
            entries[count++] = pos;
    }

    return count;
}

static void tune(const uint8_t entry, bool *sync_rtx)
{
    channel_t ch;

    if (readEntry(entries[entry], &ch) == false)
        return;

    state.channel = ch;
    state.channel_index = entries[entry];
    *sync_rtx = true;
}

/*
 * Ask for a wake-up burst. The rtx thread sends it only where TX is allowed,
 * and on a quiet channel.
 */
static void wake(void)
{
    if (state.settings.dmrRoamWake
        && (state.smsTxRequest == SMS_TX_REQUEST_NONE))
        state.smsTxRequest = SMS_TX_REQUEST_DMR_WAKE;
}

static void start(const uint32_t now, bool *sync_rtx)
{
    const settings_t *s = &state.settings;
    const uint8_t count = findGroup();

    // Alone, there is nowhere to go
    heardAt = now;
    if (count < 2)
        return;

    dmrRoam_start(&roam, count, s->scanGuard * SCAN_TIME_UNIT_MS,
                  s->scanListen[SCAN_LISTEN_KIND_DMR] * SCAN_TIME_UNIT_MS,
                  s->dmrRoamWake, now);
    roaming = true;
    tune(roam.position, sync_rtx);
    wake();
}

static void finish(const uint8_t entry, bool *sync_rtx)
{
    roaming = false;
    heardAt = getTick();
    tune(entry, sync_rtx);
    watched = state.channel.rx_frequency;
}

/*
 * DMR of the channel's colour code is received, also a call of the other
 * timeslot or to somebody else, and what a repeater sends after a call.
 */
static bool heard(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    return (status.opMode == OPMODE_DMR)
        && (status.rxFrequency == state.channel.rx_frequency)
        && (status.dmrRxActive
            || (status.dmrSeenCcValid
                && (status.dmrCcAny
                    || (status.dmrSeenCc == state.channel.dmr.rxColorCode))));
}

void ui_roamCancel(bool *sync_rtx)
{
    if (roaming)
        finish(0, sync_rtx);
}

bool ui_roaming(void)
{
    return roaming;
}

void ui_roamUpdate(bool *sync_rtx)
{
    const settings_t *s = &state.settings;
    const uint32_t now = getTick();
    const uint32_t limit = dmrRoam_limit(s->dmrRoam, s->dmrRoamWake);
    bool possible = (limit != 0) && (state.ui_screen == MAIN_MEM)
                 && !platform_getPttStatus() && !ui_scanRunning()
                 && !state_listenOnly();

#ifdef CONFIG_DUAL_WATCH
    possible = possible && (state.settings.dualWatch == false);
#endif

#ifdef CONFIG_PARROT
    // Not from the channel the gateway sends on
    possible = possible && !gateway_isAway();
#endif

    if (possible == false) {
        ui_roamCancel(sync_rtx);
        heardAt = now;
        return;
    }

    if (roaming) {
        const uint8_t action = dmrRoam_look(&roam, now, heard(),
                                            rtx_getRssi());
        if (action == DMR_ROAM_TUNE) {
            tune(roam.position, sync_rtx);
            wake();
        } else if (action == DMR_ROAM_END) {
            finish(roam.best, sync_rtx);
        }
        return;
    }

    if ((isRepeater(&state.channel) == false) || rtx_isTransmitting()
        || (watched != state.channel.rx_frequency) || heard()) {
        watched = state.channel.rx_frequency;
        heardAt = now;
        return;
    }

    if ((now - heardAt) >= limit)
        start(now, sync_rtx);
}

#endif // CONFIG_DMR_ROAM
