/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ui/ui_dual.h"
#include "ui/ui_field.h"
#include "ui/ui_default.h"
#include "ui/ui_scan.h"
#include "core/beeps.h"
#include "core/converter.h"
#include "core/crc.h"
#include "core/dualwatch.h"
#include "core/gateway.h"
#include "core/graphics.h"
#include "core/scan_list.h"
#include "core/scan_skip.h"
#include "core/state.h"
#include "core/utils.h"
#include "core/voicePrompts.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The parked side is in state only with CONFIG_DUAL_WATCH
#ifdef CONFIG_DUAL_WATCH

/**
 * Steps and display of the settings and the top bar.
 */
enum dualUi {
    QUIET_STEP_MS = 500,    ///< Quiet time step in the menu.
    INTERVAL_STEP_MS = 500, ///< Interval step in the menu.
    HANG_STEP_MS = 500,     ///< Hold time step in the menu.
    GUARD_STEP_MS = 10,     ///< Settling time step in the menu.
    ALERT_COUNT = DUAL_ALERT_NEVER + 1,
    ALERT_SHOW_MS = 5000,   ///< The alert mark stays this long.
    LIST_DELAY_MS = 400,    ///< Below the shortest quiet time.
    MODE_COUNT = DUAL_STAY + 1,
};

/**
 * The channels of the scan list also watched, on the heap while dual watch
 * may run.
 */
struct watchList {
    channel_t channel;              ///< The one looked at.
    uint16_t index[DUAL_LIST_MAX];  ///< Channel numbers, from 0.
    uint16_t listen[DUAL_LIST_MAX]; ///< Listening times, 0 to leave it out.
    uint8_t count;
};

static struct watchList *watched; // NULL without a list
static struct dualwatch dw;
static long long alertAt;         // Tick of the last alert
static uint16_t homeCrc;     // Channel shown when the engine started
static uint16_t otherCrc;    // Other side when the engine started
static uint16_t settingsKey; // Dual watch settings when it started
static long long startedAt;  // Tick the engine started
static bool running;         // The engine runs
static bool listRead;        // The list was looked for since then
static bool forced;          // Whatever the setting says
static bool txInhibited;     // Dual watch disabled TX while away
static bool alertShown;      // The alert mark is on
static char heardName[9];    // Of the channel of the list that alerted

static bool mainScreen(void)
{
    return (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
}

static bool watchable(const channel_t *channel)
{
    return ui_scanModeBuilt(channel->mode)
        && (scan_channelListenTime(channel) != 0)
        && _ui_freq_check_limits(channel->rx_frequency);
}

static void report(const enum dualEvent event)
{
    state.dualEvent = event;
    state.dualGeneration++;
}

/*
 * Keep TX off while the other side is tuned. Only TX dual watch disabled
 * itself is enabled again; off the main screen TX stays disabled, as the UI
 * wants it there, unless a setting allows it in menus.
 */
static void updateTxInhibit(bool *sync_rtx)
{
    const bool away = (state.dualAway != 0);

    if (away && !txInhibited && !state.txDisable) {
        state.txDisable = true;
        txInhibited = true;
        *sync_rtx = true;
    } else if (!away && txInhibited) {
        if (mainScreen() || state.settings.txInMenus
            || (state.settings.txOwn != TX_OWN_MAIN))
            state.txDisable = false;
        txInhibited = false;
        *sync_rtx = true;
    }
}

static void setAway(const bool away, bool *sync_rtx)
{
    if ((state.dualAway != 0) != away) {
        state.dualAway = away ? 1 : 0;
        *sync_rtx = true;
    }

    updateTxInhibit(sync_rtx);
}

/*
 * Read a channel of the list. False if it is gone.
 */
static bool readListed(const uint16_t index)
{
    if (cps_readChannel(&watched->channel, index) < 0)
        return false;

    cps_checkTones(&watched->channel);
    return true;
}

/*
 * Tune the entry the engine looks at. One of the list that cannot be read any
 * more is left out from now on.
 */
static void peek(bool *sync_rtx)
{
    const uint8_t entry = dualwatch_entry(&dw);

    if (entry >= DUAL_ENTRY_LIST) {
        const uint8_t i = entry - DUAL_ENTRY_LIST;
        if (!readListed(watched->index[i])) {
            watched->listen[i] = 0;
            dualwatch_home(&dw, getTick());
            setAway(false, sync_rtx);
            return;
        }
        state.dualChannel = &watched->channel;
        state.dualListed = watched->index[i] + 1U;
    } else {
        state.dualChannel = &state.dualOther.channel;
        state.dualListed = 0;
    }

    setAway(true, sync_rtx);
    // Also from one entry straight to the next
    *sync_rtx = true;
}

static void apply(const enum dualAction action, bool *sync_rtx)
{
    switch (action) {
        case DUAL_PEEK:
            peek(sync_rtx);
            break;
        case DUAL_HOLD:
            report(DUAL_EVENT_HOLD);
            break;
        case DUAL_HOME:
            if (state.dualAway && (state.dualEvent == DUAL_EVENT_HOLD))
                report(DUAL_EVENT_HOME);
            setAway(false, sync_rtx);
            break;
        case DUAL_HEARD:
            setAway(false, sync_rtx);
            report(DUAL_EVENT_ALERT);
            break;
        case DUAL_ALERT:
            setAway(false, sync_rtx);
            vp_beep(BEEP_FUNCTION_LATCH_ON, LONG_BEEP);
            alertAt = getTick();
            alertShown = true;
            if (state.dualListed != 0)
                snprintf(heardName, sizeof(heardName), "%.8s",
                         watched->channel.name);
            report(DUAL_EVENT_ALERT);
            break;
        default:
            break;
    }
}

/*
 * The dual watch settings, to restart the engine when one changes.
 */
static uint16_t currentSettingsKey(void)
{
    const uint8_t values[] = {
        state.settings.dualQuiet, state.settings.dualInterval,
        state.settings.dualMode,  state.settings.dualHang,
        state.settings.dualGuard, state.settings.dualAlert,
        state.settings.dualList,  state.settings.dualRound,
    };

    return crc_ccitt(values, sizeof(values));
}

/*
 * What the radio can hear on a channel of the list, 0 to leave it out.
 */
static uint16_t listedTime(const uint16_t index)
{
    const channel_t *channel = &watched->channel;

    if (scanSkip_get(index) || scanSkip_excluded(index) || !readListed(index)
        || !watchable(channel)
        || ((channel->rx_frequency == state.channel.rx_frequency)
            && (channel->mode == state.channel.mode)))
        return 0;

    return scan_channelListenSetting(&state.settings, channel);
}

static void freeList(void)
{
    free(watched);
    watched = NULL;
    state.dualChannel = &state.dualOther.channel;
}

/*
 * Read the list the settings name. A frame of its own for the numbers.
 */
static void __attribute__((noinline)) readList(void)
{
    uint32_t members[DUAL_LIST_MAX];

    if (state.settings.dualList == 0)
        return;

    const int count = scanList_read(state.settings.dualList, members,
                                    DUAL_LIST_MAX);
    if (count <= 0)
        return;

    watched = malloc(sizeof(*watched));
    if (watched == NULL)
        return;

    watched->count = (uint8_t)count;
    for (int i = 0; i < count; i++) {
        watched->index[i] = (uint16_t)members[i];
        watched->listen[i] = listedTime(watched->index[i]);
    }
}

static void start(void)
{
    struct dualwatch_config cfg;
    const channel_t *other = &state.dualOther.channel;
    uint16_t otherListen = 0;

    if (watchable(other))
        otherListen = dualwatch_listenTime(&state.settings, other,
                                           &state.channel);

    dualwatch_configFromSettings(&state.settings, &cfg);
    dualwatch_start(&dw, &cfg,
                    scan_channelListenSetting(&state.settings, &state.channel),
                    otherListen, getTick());
    homeCrc = crc_ccitt(&state.channel, sizeof(state.channel));
    otherCrc = crc_ccitt(other, sizeof(*other));
    settingsKey = currentSettingsKey();
    startedAt = getTick();
    listRead = false;
    running = true;
}

static void stop(bool *sync_rtx)
{
    if (running) {
        dualwatch_home(&dw, getTick());
        running = false;
    }

    apply(DUAL_HOME, sync_rtx);
    freeList();
}

static void swapBytes(void *a, void *b, const size_t len)
{
    uint8_t *x = a;
    uint8_t *y = b;

    for (size_t i = 0; i < len; i++) {
        const uint8_t t = x[i];
        x[i] = y[i];
        y[i] = t;
    }
}

/*
 * Show the other side: park the side shown in state.dualOther and bring the
 * parked one into the fields the UI works on. Done in place: two channels
 * would not fit the UI thread's stack.
 */
static void swapSides(bool *sync_rtx)
{
    struct dualSide *other = &state.dualOther;

    // Each side keeps its own channel
    state_ownChannel();
    const bool shownMem = (state.ui_screen == MAIN_MEM);
    const uint16_t index = state.channel_index;
    const uint16_t bank = state.bank;
    const bool bankEnabled = state.bank_enabled;

    stop(sync_rtx);

    // The VFO of the side shown is state.channel while it shows the VFO
    if (shownMem == false)
        state.vfo_channel = state.channel;

    swapBytes(&state.channel, &other->channel, sizeof(state.channel));
    swapBytes(&state.vfo_channel, &other->vfo, sizeof(state.vfo_channel));
    state.channel_index = other->index;
    state.bank = other->bank;
    state.bank_enabled = other->bankEnabled;
    state.ui_screen = other->mem ? MAIN_MEM : MAIN_VFO;
    other->index = index;
    other->bank = bank;
    other->bankEnabled = bankEnabled ? 1 : 0;
    other->mem = shownMem ? 1 : 0;
    state.dualSideB ^= 1;

    report(DUAL_EVENT_SIDE);
    *sync_rtx = true;
}

static void handleRequest(bool *sync_rtx)
{
    if ((state.dualRequest == DUAL_REQUEST_NONE) || !mainScreen()
        || ui_scanRunning())
        return;

    const bool wantB = (state.dualRequest == DUAL_REQUEST_B);
    state.dualRequest = DUAL_REQUEST_NONE;
    if (wantB != (state.dualSideB != 0))
        swapSides(sync_rtx);
}

static bool changed(void)
{
    return (crc_ccitt(&state.channel, sizeof(state.channel)) != homeCrc)
        || (crc_ccitt(&state.dualOther.channel, sizeof(state.dualOther.channel))
            != otherCrc)
        || (currentSettingsKey() != settingsKey);
}

void ui_dualUpdate(bool editMode, bool *sync_rtx)
{
    handleRequest(sync_rtx);

    if (alertShown && ((getTick() - alertAt) >= ALERT_SHOW_MS))
        alertShown = false;

    // PTT while listening to the other side: answer there if wanted. Never on
    // a channel of the list, which nobody chose to transmit on.
    if (running && platform_getPttStatus()
        && (dualwatch_state(&dw) == DUAL_HOLDING)
        && (dualwatch_entry(&dw) == DUAL_ENTRY_OTHER)
        && (state.settings.dualPtt == DUAL_PTT_HEARD))
        swapSides(sync_rtx);

    bool wanted = state.settings.dualWatch || forced;
#ifdef CONFIG_PARROT
    // It listens and sends on the channel shown
    wanted = wanted && !gateway_isAway();
#endif
#ifdef CONFIG_APRS_AUTO
    // What it would hear is the frequency of the beacons
    wanted = wanted && !rtx_beaconAway();
#endif
    const bool active = wanted && mainScreen() && !editMode && !ui_scanRunning()
                     && !platform_getPttStatus() && !rtx_isTransmitting()
                     && watchable(&state.channel);
    if (active == false) {
        stop(sync_rtx);
        return;
    }

    if (running && changed())
        stop(sync_rtx);

    if (running == false)
        start();

    // Not at each step of the frequency: it takes some reads of the flash
    if (!listRead && ((getTick() - startedAt) >= LIST_DELAY_MS)) {
        listRead = true;
        readList();
        if (watched != NULL)
            dualwatch_setList(&dw, watched->listen, watched->count,
                              state.settings.dualRound);
    }

    apply(dualwatch_tick(&dw, getTick(), rtx_rxActivity()), sync_rtx);
}

void ui_dualForce(bool on)
{
    forced = on;
}

void ui_dualKey(bool *sync_rtx)
{
    if (running == false)
        return;

    alertShown = false;
    apply(dualwatch_home(&dw, getTick()), sync_rtx);
}

bool ui_dualMacroKey(kbd_msg_t msg, bool *sync_rtx)
{
    if ((mainScreen() == false) || msg.long_press)
        return false;

    if (msg.keys & KEY_STAR) {
        if (ui_scanRunning() == false)
            swapSides(sync_rtx);
        return true;
    }

    if (msg.keys & KEY_HASH) {
        state.settings.dualWatch ^= 1;
        report(DUAL_EVENT_SETTINGS);
        return true;
    }

    return false;
}

const channel_t *ui_dualVfoA(const channel_t *shownVfo)
{
    if (state.dualSideB) {
        state.settings.dualVfoB = *shownVfo;
        return &state.dualOther.vfo;
    }

    state.settings.dualVfoB = state.dualOther.vfo;
    return shownVfo;
}

/*
 * A channel of the list is listened to, or alerted.
 */
static bool listShown(void)
{
    return (last_state.dualListed != 0) && (watched != NULL)
        && (last_state.dualAway || alertShown);
}

/*
 * Short description of the side not shown: its frequency, or its channel. Or
 * the channel of the list that is listened to or was heard.
 */
static void describeOther(char *buf, const size_t len)
{
    const struct dualSide *other = &last_state.dualOther;

    if (listShown()) {
        snprintf(buf, len, "%u:%.8s", last_state.dualListed,
                 last_state.dualAway ? watched->channel.name : heardName);
        return;
    }

    if (other->mem) {
        snprintf(buf, len, "%u:%.8s", other->index + 1U, other->channel.name);
        return;
    }

    const uint32_t freq = other->channel.rx_frequency;
    if (converter_active(&last_state.settings)) {
        converter_label(buf, len, &last_state.settings, freq);
        return;
    }

    snprintf(buf, len, "%lu.%04lu", (unsigned long)(freq / 1000000),
             (unsigned long)((freq % 1000000) / 100));
}

bool ui_dualDrawTop(void)
{
    char other[16];
    const bool sideB = (last_state.dualSideB != 0);

    if (!last_state.settings.dualWatch && !sideB)
        return false;

    char mark = ' ';
    if (last_state.dualAway)
        mark = '>';
    else if (alertShown)
        mark = '!';

    describeOther(other, sizeof(other));
    point_t pos = { layout.top_pos.x, layout.top_pos.y - 2 };
    const color_t color = last_state.settings.dualWatch ?
                              theme_color(THEME_TEXT) :
                              theme_color(THEME_DIM);
    // A channel of the list is on no side
    if (listShown())
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color, "%c %c%s",
                  sideB ? 'B' : 'A', mark, other);
    else
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color, "%c %c%c %s",
                  sideB ? 'B' : 'A', mark, sideB ? 'A' : 'B', other);
    return true;
}

static uint8_t stepTime(const uint8_t value, const int dir,
                        const uint16_t stepMs, const uint16_t minMs,
                        const uint16_t maxMs)
{
    const int32_t ms = (int32_t)value * DUAL_SETTING_STEP_MS + dir * stepMs;

    if ((ms < minMs) || (ms > maxMs))
        return value;

    return ms / DUAL_SETTING_STEP_MS;
}

void ui_dualEditSetting(uint8_t item, kbd_msg_t msg)
{
    settings_t *s = &state.settings;
    int dir = 0;

    if ((msg.keys & KEY_UP) || (msg.keys & KEY_RIGHT)
        || (msg.keys & KNOB_RIGHT))
        dir = 1;
    else if ((msg.keys & KEY_DOWN) || (msg.keys & KEY_LEFT)
             || (msg.keys & KNOB_LEFT))
        dir = -1;

    if (dir == 0)
        return;

    switch (item) {
        case UI_DUAL_WATCH:
            s->dualWatch ^= 1;
            report(DUAL_EVENT_SETTINGS);
            break;
        case UI_DUAL_MODE:
            s->dualMode = (s->dualMode + MODE_COUNT + dir) % MODE_COUNT;
            break;
        case UI_DUAL_QUIET:
            s->dualQuiet = stepTime(s->dualQuiet, dir, QUIET_STEP_MS,
                                    DUAL_QUIET_MIN_MS, DUAL_QUIET_MAX_MS);
            break;
        case UI_DUAL_INTERVAL:
            s->dualInterval = stepTime(s->dualInterval, dir, INTERVAL_STEP_MS,
                                       DUAL_INTERVAL_MIN_MS,
                                       DUAL_INTERVAL_MAX_MS);
            break;
        case UI_DUAL_HANG:
            s->dualHang = stepTime(s->dualHang, dir, HANG_STEP_MS,
                                   DUAL_HANG_MIN_MS, DUAL_HANG_MAX_MS);
            break;
        case UI_DUAL_GUARD: {
            const int32_t ms = s->dualGuard * DUAL_GUARD_STEP_MS
                             + dir * GUARD_STEP_MS;
            if ((ms >= DUAL_GUARD_MIN_MS) && (ms <= DUAL_GUARD_MAX_MS))
                s->dualGuard = ms / DUAL_GUARD_STEP_MS;
            break;
        }
        case UI_DUAL_ALERT:
            s->dualAlert = (s->dualAlert + ALERT_COUNT + dir) % ALERT_COUNT;
            break;
        case UI_DUAL_PTT:
            s->dualPtt ^= 1;
            break;
        case UI_DUAL_LIST:
            s->dualList = (uint8_t)(s->dualList + dir);
            break;
        case UI_DUAL_ROUND:
            s->dualRound ^= 1;
            break;
        default:
            break;
    }
}

void ui_dualSettingValue(char *buf, uint8_t maxLen, uint8_t item,
                         const settings_t *settings)
{
    static const char *modeNames[] = { "Switch", "Stay" };
    static const char *alertNames[] = { "Once", "Every", "Never" };

    switch (item) {
        case UI_DUAL_WATCH:
            snprintf(buf, maxLen, "%s", settings->dualWatch ? "On" : "Off");
            break;
        case UI_DUAL_MODE:
            snprintf(buf, maxLen, "%s",
                     modeNames[settings->dualMode % ARRAY_SIZE(modeNames)]);
            break;
        case UI_DUAL_QUIET:
            snprintf(buf, maxLen, "%u.%us", settings->dualQuiet / 10,
                     settings->dualQuiet % 10);
            break;
        case UI_DUAL_INTERVAL:
            snprintf(buf, maxLen, "%u.%us", settings->dualInterval / 10,
                     settings->dualInterval % 10);
            break;
        case UI_DUAL_HANG:
            snprintf(buf, maxLen, "%u.%us", settings->dualHang / 10,
                     settings->dualHang % 10);
            break;
        case UI_DUAL_GUARD:
            snprintf(buf, maxLen, "%u ms",
                     settings->dualGuard * DUAL_GUARD_STEP_MS);
            break;
        case UI_DUAL_ALERT:
            snprintf(buf, maxLen, "%s",
                     alertNames[settings->dualAlert % ARRAY_SIZE(alertNames)]);
            break;
        case UI_DUAL_PTT:
            snprintf(buf, maxLen, "%s",
                     (settings->dualPtt == DUAL_PTT_HEARD) ? "Heard" : "Shown");
            break;
        case UI_DUAL_LIST:
            if (settings->dualList == 0)
                snprintf(buf, maxLen, "Off");
            else
                snprintf(buf, maxLen, "%u", settings->dualList);
            break;
        case UI_DUAL_ROUND:
            snprintf(buf, maxLen, "%s",
                     (settings->dualRound == DUAL_ROUND_ALL) ? "All" : "One");
            break;
        default:
            buf[0] = '\0';
            break;
    }
}

#endif // CONFIG_DUAL_WATCH
