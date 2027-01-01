/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_RX_ALL

#include "core/hostlink.h"
#include "core/recorder.h"
#include "core/rx_all.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/all_modes.h"
#include "rtx/radio_use.h"

static constexpr uint32_t BUSY_LOOK_MS = 250;     ///< Between two looks.
static constexpr uint32_t MESSAGE_HOME_MS = 30000; ///< For the answer to one.
static constexpr freq_t SAME_CHANNEL_HZ = 5000;   ///< Doppler, not a channel.

static struct rxAll all;
static bool isActive;          ///< Any mode may be tuned.
static bool isCarrier;         ///< The squelch is open.
static bool isBusy;            ///< The radio does something else.
static bool isMessage;         ///< messageAt is valid.
static bool isAgain;           ///< Take the configuration once more.
static uint8_t home;           ///< Mode of the channel.
static uint8_t nxdnRate;       ///< Of the signal found.
static uint8_t commandGen;     ///< M17 command given last.
static freq_t frequency;       ///< Received.
static uint32_t busyAt;        ///< Last look for what the radio does.
static uint32_t messageAt;     ///< A message was to be sent.
static volatile bool goesHome; ///< allModes_goHome() called.

/*
 * Settings that need the receiver of the channel all the time: speech is
 * listened for, or another side.
 */
static bool isExcluded()
{
    const settings_t &s = state.settings;
    bool excluded = (s.voxLevel != 0);

#ifdef CONFIG_USB_SOUND
    excluded = excluded || (s.usbSoundTx == USB_TX_AUTO);
#endif
#ifdef CONFIG_DUAL_WATCH
    excluded = excluded || (s.dualWatch != 0);
#endif
#ifdef CONFIG_PARROT
    excluded = excluded || (s.parrot != 0);
#endif

    return excluded;
}

/*
 * Whether the radio transmits, or is about to, or is not free for this.
 */
static bool isUsed(const rtxStatus_t *status, const struct allModesHeard *heard,
                   const uint32_t now)
{
    if (heard->request || (status->smsTxRequest != SMS_TX_REQUEST_NONE)) {
        isMessage = true;
        messageAt = now;
    }
    isMessage = isMessage && ((now - messageAt) < MESSAGE_HOME_MS);

    if ((now - busyAt) >= BUSY_LOOK_MS) {
        busyAt = now;
        isBusy = isExcluded() || radioUse_isBusy(status);
    }

    const bool wanted = goesHome || isAgain;
    goesHome = false;

    return wanted || isMessage || isBusy || (status->opStatus == TX)
        || platform_getPttStatus() || hostlink_ptt() || recorder_sending();
}

bool allModes_step(const rtxStatus_t *status, const struct allModesHeard *heard)
{
    const uint32_t now = static_cast<uint32_t>(getTick());
    const bool on = (state.settings.rxAll != 0) && rxAll_isFor(home);

    if (on != isActive)
        return true;
    if (on == false)
        return false;

    isCarrier = (status->opStatus == RX)
             && rtx_squelchUpdate(status, isCarrier);
    if (heard->found == OPMODE_NXDN)
        nxdnRate = heard->nxdnRate;

    const bool again = isAgain;
    struct rxAllInput in;
    in.used = isUsed(status, heard, now);
    in.carrier = isCarrier;
    in.heard = heard->signal;
    in.found = heard->found;
    in.hold = state.settings.rxAllHold;
    in.fm = state.settings.rxAllFm;
    isAgain = false;

    return (rxAll_update(&all, &in, now) != status->opMode) || again;
}

/*
 * The settings of the channel are for its own mode: in another one everything
 * is heard.
 */
static void openFilters(rtxStatus_t *status)
{
    status->rxToneEn = 0;
    status->canRxEn = 0;
#ifdef CONFIG_DMR
    status->dmrTgFilter = 0;
    status->dmrCcAny = 1;
    status->dmrAnySlot = 1;
#endif
#ifdef CONFIG_NXDN
    status->nxdnRate = nxdnRate;
    status->nxdnRanWanted = 0;
#endif
}

void allModes_configure(rtxStatus_t *status, const uint8_t before)
{
    const uint32_t now = static_cast<uint32_t>(getTick());
    const freq_t was = frequency;
    const bool isOther = (status->opMode != home);
    const bool isMoved = (status->rxFrequency > (was + SAME_CHANNEL_HZ))
                      || (was > (status->rxFrequency + SAME_CHANNEL_HZ));

    home = status->opMode;
    frequency = status->rxFrequency;
    const bool on = (state.settings.rxAll != 0) && rxAll_isFor(home);
    if (on && (!isActive || isOther || isMoved)) {
        rxAll_start(&all, home, now);
        isCarrier = false;
    }
    isActive = on;

#ifdef CONFIG_M17_DEST
    // The M17 mode takes only a command that comes while it is on
    if (on && (home == OPMODE_M17) && (before != OPMODE_M17)
        && (status->m17CommandGen != commandGen)) {
        status->m17CommandGen = commandGen;
        isAgain = true;
    } else {
        commandGen = status->m17CommandGen;
    }
#endif
    if (on == false)
        return;

    status->rxAllHome = home;
    // isBusy is of the last look: here the configuration is locked, and a look
    // would wait for other locks
    if (!isAgain && !isBusy && !isExcluded())
        status->opMode = all.mode;
    if (status->opMode == home)
        return;

    openFilters(status);
    status->rxAllAway = (status->opMode != OPMODE_DETECT);
}

void allModes_goHome(void)
{
    goesHome = true;
}

#endif // CONFIG_RX_ALL
