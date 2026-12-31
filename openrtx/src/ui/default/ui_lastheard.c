/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/cps.h"
#include "core/dmr_call.h"
#include "core/eventlog.h"
#include "core/graphics.h"
#include "core/m17_address.h"
#include "core/state.h"
#include "core/userdb.h"
#include "core/voicePromptUtils.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

static struct eventRecord *heard; ///< The list, on the heap while shown.
static size_t heardCount;         ///< Entries of the list.

#ifdef CONFIG_CHANNEL_TOOLS
/**
 * What can be done with a station.
 */
enum stationAction {
    STATION_CALL = 0,
    STATION_MESSAGE,
    STATION_ALERT,
    STATION_SAVE,
    STATION_ACTIONS,
};

static const char *const actionNames[STATION_ACTIONS] = {
    [STATION_CALL] = "Call",
    [STATION_MESSAGE] = "Message",
    [STATION_ALERT] = "Call alert (TX)",
    [STATION_SAVE] = "Save contact",
};

/**
 * The actions open for a station.
 */
static struct {
    const char *message;                  ///< Refusal, until the next key.
    char station[EVENTLOG_PARTY_LEN + 1]; ///< Its ID or callsign.
    uint8_t mode;                         ///< enum opmode it was heard in.
    uint8_t row;                          ///< Its row in the list.
    uint8_t count;                 ///< Actions, 0 while the list is shown.
    uint8_t list[STATION_ACTIONS]; ///< enum stationAction of each row.
} act;
#endif

static const char *modeName(const uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return "FM";
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return "DMR";
        case OPMODE_M17:
            return "M17";
        case OPMODE_YSF:
            return "YSF";
        case OPMODE_APRS:
            return "APRS";
        case OPMODE_NXDN:
            return "NXDN";
        case OPMODE_DSTAR:
            return "D-STAR";
        case OPMODE_P25:
            return "P25";
        default:
            return "?";
    }
}

int _ui_lastHeardEnter(void)
{
    // A screen left without its exit (low battery) frees the list here
    free(heard);
    heard = malloc(EVENTLOG_HEARD_MAX * sizeof(struct eventRecord));
    if (heard == NULL)
        return -ENOMEM;

    heardCount = eventlog_lastHeard(heard, EVENTLOG_HEARD_MAX);
#ifdef CONFIG_CHANNEL_TOOLS
    act.count = 0;
#endif
    return 0;
}

void _ui_lastHeardExit(void)
{
    free(heard);
    heard = NULL;
    heardCount = 0;
}

static int getEntry(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= heardCount)
        return -1;

    // The source is NUL padded, not terminated when it fills the field
    sniprintf(buf, max_len, "%.*s", EVENTLOG_PARTY_LEN, heard[index].src);
    return 0;
}

static int getValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= heardCount)
        return -1;

    const struct eventRecord *rec = &heard[index];
    const uint32_t t = rec->time;

    if (t == 0)
        sniprintf(buf, max_len, "%s --:--", modeName(rec->mode));
    else
        sniprintf(buf, max_len, "%s %02lu:%02lu", modeName(rec->mode),
                  (unsigned long)((t >> 12) & 0x1F),
                  (unsigned long)((t >> 6) & 0x3F));
    return 0;
}

#ifdef CONFIG_CHANNEL_TOOLS
static void addAction(const uint8_t action)
{
    act.list[act.count++] = action;
}

/*
 * Open the actions for the station of a row, if its mode has any.
 */
static void openActions(ui_state_t *ui_state)
{
    const struct eventRecord *rec = &heard[ui_state->menu_selected];
#ifdef CONFIG_DMR
    const bool dmr = rtx_isDmrMode(rec->mode);
#else
    const bool dmr = false;
#endif

    snprintf(act.station, sizeof(act.station), "%.*s", EVENTLOG_PARTY_LEN,
             rec->src);
    act.mode = rec->mode;
    act.row = ui_state->menu_selected;
    act.count = 0;
    act.message = NULL;
    if (dmr || (rec->mode == OPMODE_M17))
        addAction(STATION_CALL);
    if (dmr || (rec->mode == OPMODE_M17) || (rec->mode == OPMODE_APRS))
        addAction(STATION_MESSAGE);
    if (dmr)
        addAction(STATION_ALERT);
    if (dmr || (rec->mode == OPMODE_M17))
        addAction(STATION_SAVE);

    if (act.count > 0)
        ui_state->menu_selected = 0;
}

static void closeActions(ui_state_t *ui_state)
{
    act.count = 0;
    ui_state->menu_selected = act.row;
}

/*
 * Make the station the call target of the channel in use, which has to be in
 * its mode. False if it is not.
 */
static bool setTarget(bool *sync_rtx)
{
    if (act.mode == OPMODE_M17) {
        if (state.channel.mode != OPMODE_M17) {
            act.message = "Needs an M17 channel";
            return false;
        }

        memset(state.settings.m17_dest, 0, sizeof(state.settings.m17_dest));
        snprintf(state.settings.m17_dest, sizeof(state.settings.m17_dest), "%s",
                 act.station);
        *sync_rtx = true;
        return true;
    }

    const struct dmrCallTarget target = {
        .id = strtoul(act.station, NULL, 10),
        .privateCall = true,
    };
    if (!rtx_isDmrMode(state.channel.mode)
        || (dmrCall_setQuick(&state.channel, &target) < 0)) {
        act.message = "Needs a DMR channel";
        return false;
    }

    *sync_rtx = true;
    return true;
}

/*
 * The editor on the station as a contact.
 */
static void saveContact(ui_state_t *ui_state)
{
    contact_t ct;
    int ret = 0;

    memset(&ct, 0, sizeof(ct));
    snprintf(ct.name, sizeof(ct.name), "%s", act.station);
    if (act.mode == OPMODE_M17) {
        ct.mode = OPMODE_M17;
        ret = m17addr_encode(act.station, ct.info.m17.address);
    } else {
        struct userdbEntry user;

        ct.mode = OPMODE_DMR;
        ct.info.dmr.id = strtoul(act.station, NULL, 10);
        ct.info.dmr.contactType = PRIVATE;
        if ((userdb_lookup(ct.info.dmr.id, &user) == 0)
            && (user.callsign[0] != '\0'))
            snprintf(ct.name, sizeof(ct.name), "%s", user.callsign);
    }

    if (ret == 0)
        ret = _ui_cpsSaveContact(ui_state, &ct);
    if (ret < 0)
        act.message = "Cannot save it";
}

static void runAction(ui_state_t *ui_state, bool *sync_rtx)
{
    uint8_t transport = SMS_TRANSPORT_DMR;

    switch (act.list[ui_state->menu_selected]) {
        case STATION_CALL:
            if (!setTarget(sync_rtx))
                return;
            break;
        case STATION_MESSAGE:
            if (act.mode == OPMODE_M17)
                transport = SMS_TRANSPORT_M17;
            else if (act.mode == OPMODE_APRS)
                transport = SMS_TRANSPORT_APRS;
            _ui_lastHeardExit();
            _ui_msgComposeTo(ui_state, transport, act.station);
            return;
#ifdef CONFIG_DMR
        case STATION_ALERT:
            if (state.channel.rx_only) {
                act.message = "Channel is RX only";
                return;
            }
            if (!setTarget(sync_rtx))
                return;
            _ui_dmrSignalRequest(KEY_ACTION_DMR_ALERT, sync_rtx);
            break;
#endif
        default:
            saveContact(ui_state);
            return;
    }

    // Called from the main screen, which shows the target
    _ui_lastHeardExit();
    ui_state->menu_selected = 0;
    state.ui_screen = ui_state->last_main_state;
}

static int actionName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= act.count)
        return -1;

    snprintf(buf, max_len, "%s", actionNames[act.list[index]]);
    return 0;
}

static void drawActions(const ui_state_t *ui_state)
{
    const uint32_t freq = heard[act.row].frequency & ~EVENTLOG_CONVERTER;
    const char *note = act.message;

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", act.station);
    _ui_drawMenuList(ui_state->menu_selected, actionName);

    if ((note == NULL) && (freq != state.channel.rx_frequency))
        note = "Other frequency";
    if (note != NULL)
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_WARNING), "%s", note);
}
#endif // CONFIG_CHANNEL_TOOLS

bool _ui_lastHeardKey(ui_state_t *ui_state, const kbd_msg_t msg, bool *sync_rtx)
{
    uint8_t rows = (uint8_t)heardCount;
#ifdef CONFIG_CHANNEL_TOOLS
    const bool open = act.count > 0;

    act.message = NULL;
    if (open)
        rows = act.count;

    if (msg.keys & KEY_ENTER) {
        if (open)
            runAction(ui_state, sync_rtx);
        else if (heardCount > 0)
            openActions(ui_state);
        return false;
    }
    if (open && (msg.keys & KEY_ESC)) {
        closeActions(ui_state);
        return false;
    }
#else
    (void)sync_rtx;
#endif

    if (msg.keys & KEY_ESC)
        return true;
    if (rows == 0)
        return false;

    if (msg.keys & (KEY_UP | KNOB_LEFT))
        ui_state->menu_selected = (ui_state->menu_selected == 0) ?
                                      (rows - 1U) :
                                      (ui_state->menu_selected - 1U);
    else if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
        ui_state->menu_selected = (ui_state->menu_selected + 1U) % rows;
    else
        return false;

    vp_playMenuBeepIfNeeded(ui_state->menu_selected == 0);
    return false;
}

void _ui_drawLastHeard(ui_state_t *ui_state)
{
    gfx_clearScreen();
#ifdef CONFIG_CHANNEL_TOOLS
    if (act.count > 0) {
        drawActions(ui_state);
        return;
    }
#endif
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Last heard");

    if (heardCount == 0) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Nobody yet");
        return;
    }

    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, getEntry,
                          getValue);
}
