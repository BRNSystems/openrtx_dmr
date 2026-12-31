/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_APRS_AUTO

#include "core/aprs_beacon.h"
#include "core/converter.h"
#include "core/graphics.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include <stdio.h>
#include <string.h>

/*
 * Settings > APRS > Beacons, docs/specs/aprs-beacons.md.
 */

#define MS_PER_S 1000U
#define S_PER_MIN 60U
#define HZ_PER_MHZ 1000000U
#define HZ_PER_STEP 10U    ///< Last of the five decimals shown.
#define DECIMALS_MIN 3U    ///< Zeros after these are not shown.
#define ROW_STATUS 0U      ///< The first row, no setting.
#define TIME_SIZE 12U      ///< "4294967 min", with the NUL.
#define FREQUENCY_SIZE 10U ///< "433.80000" typed, with the NUL.
#define TYPED_SHOWN 14U    ///< Characters of a comment shown while typed.

static const uint16_t rows[] = {
    SETTING_APRS_BEACON,    SETTING_APRS_SMART,   SETTING_APRS_SLOW,
    SETTING_APRS_FAST,      SETTING_APRS_MOVE,    SETTING_APRS_DECAY,
    SETTING_APRS_SYMBOL,    SETTING_APRS_COMMENT, SETTING_APRS_DATA,
    SETTING_APRS_FREQUENCY, SETTING_APRS_POWER,   SETTING_APRS_WIDE,
};

static const char *const holds[] = {
    [APRS_HOLD_NONE] = "",
    [APRS_HOLD_OFF] = "Off",
    [APRS_HOLD_MODE] = "APRS mode only",
    [APRS_HOLD_CALLSIGN] = "No callsign",
    [APRS_HOLD_POSITION] = "No GPS fix",
    [APRS_HOLD_TX] = "TX not allowed",
    [APRS_HOLD_FREQUENCY] = "Not in a band",
    [APRS_HOLD_RADIO] = "Radio in use",
    [APRS_HOLD_CHANNEL] = "Channel busy",
    [APRS_HOLD_AWAY] = "Sending",
};

static const char *const paces[] = {
    [APRS_PACE_NONE] = "",     [APRS_PACE_SET] = "as set",
    [APRS_PACE_SLOW] = "slow", [APRS_PACE_SPEED] = "by speed",
    [APRS_PACE_FAST] = "fast", [APRS_PACE_STANDING] = "standing",
};

static const char *const reasons[] = {
    [APRS_REASON_NONE] = "",     [APRS_REASON_FIRST] = "first",
    [APRS_REASON_TIME] = "time", [APRS_REASON_MOVE] = "moved",
    [APRS_REASON_TURN] = "turn", [APRS_REASON_AGAIN] = "again",
    [APRS_REASON_PTT] = "PTT",   [APRS_REASON_SOS] = "SOS",
};

const uint8_t ui_aprsBeaconRows = ARRAY_SIZE(rows) + 1;

static const ui_state_t *shownState; ///< Of the screen being drawn.

static uint16_t settingOf(const uint8_t row)
{
    return rows[row - 1];
}

static void printTime(char *buf, const size_t size, const uint32_t ms)
{
    const uint32_t s = ms / MS_PER_S;

    if (s < (2U * S_PER_MIN))
        snprintf(buf, size, "%lu s", (unsigned long)s);
    else
        snprintf(buf, size, "%lu min", (unsigned long)(s / S_PER_MIN));
}

/*
 * What the next beacon waits for, or the time to it.
 */
static void printNext(char *buf, const size_t size,
                      const struct aprsBeaconStatus *status)
{
    char time[TIME_SIZE];

    if (status->hold != APRS_HOLD_NONE) {
        snprintf(buf, size, "%s", holds[status->hold]);
    } else if (status->waitMs == APRS_BEACON_NEVER) {
        snprintf(buf, size, "When moved");
    } else {
        printTime(time, sizeof(time), status->waitMs);
        snprintf(buf, size, "In %s", time);
    }
}

static void printFrequency(char *buf, const size_t size, const uint32_t hz)
{
    if (hz == 0) {
        snprintf(buf, size, "Off");
        return;
    }

    int used = snprintf(buf, size, "%lu.%05lu",
                        (unsigned long)(hz / HZ_PER_MHZ),
                        (unsigned long)((hz % HZ_PER_MHZ) / HZ_PER_STEP));
    if ((used < 0) || ((size_t)used >= size))
        return;

    const char *point = strchr(buf, '.');
    while ((buf[used - 1] == '0')
           && ((size_t)(&buf[used - 1] - point) > DECIMALS_MIN))
        buf[--used] = '\0';
}

static void printSymbol(char *buf, const size_t size, const char *symbol)
{
    const char *name = aprsBeacon_symbolName(symbol);

    snprintf(buf, size, "%s %s", (name != NULL) ? name : "Other", symbol);
}

int _ui_aprsBeaconName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ui_aprsBeaconRows)
        return -1;

    if (index == ROW_STATUS)
        snprintf(buf, max_len, "Status");
    else
        _ui_settingsListLabel(buf, max_len, settingOf(index));

    return 0;
}

static int rowValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ui_aprsBeaconRows)
        return -1;

    if (index == ROW_STATUS) {
        struct aprsBeaconStatus status;
        rtx_getBeaconStatus(&status);
        printNext(buf, max_len, &status);
        return 0;
    }

    const settings_t *s = &last_state.settings;
    const uint16_t id = settingOf(index);
    const char *typed = shownState->new_meta_text;
    const bool typing = shownState->edit_mode
                     && (index == shownState->menu_selected);
    switch (id) {
        case SETTING_APRS_SYMBOL:
            printSymbol(buf, max_len, s->aprsSymbol);
            break;
        case SETTING_APRS_COMMENT:
            if (typing) {
                const size_t length = strlen(typed);
                if (length > TYPED_SHOWN)
                    typed += length - TYPED_SHOWN;
                snprintf(buf, max_len, "%s", typed);
            } else {
                snprintf(buf, max_len, "%s", s->aprsComment);
            }
            break;
        case SETTING_APRS_FREQUENCY:
            if (typing)
                snprintf(buf, max_len, "%s_", typed);
            else
                printFrequency(buf, max_len, s->aprsFrequency);
            break;
        default:
            return _ui_settingsListValue(buf, max_len, id);
    }

    return 0;
}

static void drawStatus(void)
{
    struct aprsBeaconStatus status;
    char time[TIME_SIZE];
    char next[24];

    rtx_getBeaconStatus(&status);
    printNext(next, sizeof(next), &status);
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Next: %s", next);

    if (status.due != APRS_REASON_NONE) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Due: %s", reasons[status.due]);
    } else if ((status.hold != APRS_HOLD_OFF)
               && (status.intervalMs != APRS_BEACON_NEVER)) {
        printTime(time, sizeof(time), status.intervalMs);
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Every %s, %s", time,
                  paces[status.pace]);
    }

    if (!status.sent) {
        gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "None sent yet");
        return;
    }
    printTime(time, sizeof(time), status.ageMs);
    gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Last: %s ago", time);
    gfx_print(layout.line4_pos, layout.line4_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Why: %s", reasons[status.last]);
}

void _ui_drawAprsBeacon(ui_state_t *ui_state)
{
    const bool edit = ui_state->edit_mode;
    const uint8_t row = ui_state->menu_selected;
    const uint16_t id = (row == ROW_STATUS) ? SETTING_COUNT : settingOf(row);
    const char *title = "Beacons";

    if (edit && (id == SETTING_APRS_SYMBOL))
        title = "* table  # code";
    else if (edit && (id == SETTING_APRS_FREQUENCY))
        title = "MHz: * point";

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", title);
    if (edit && (row == ROW_STATUS)) {
        drawStatus();
        return;
    }

    shownState = ui_state;
    _ui_drawMenuListValue(ui_state, row, _ui_aprsBeaconName, rowValue);
}

void _ui_aprsBeaconOpen(ui_state_t *ui_state)
{
    const uint8_t row = ui_state->menu_selected;
    char *typed = ui_state->new_meta_text;

    ui_state->edit_mode = true;
    if (row == ROW_STATUS)
        return;
    if (settingOf(row) == SETTING_APRS_COMMENT)
        _ui_textInputReset(typed, sizeof(ui_state->new_meta_text));
    else if (settingOf(row) == SETTING_APRS_FREQUENCY)
        typed[0] = '\0';
}

static void symbolKey(const kbd_msg_t msg)
{
    char *symbol = state.settings.aprsSymbol;

    if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
        aprsBeacon_symbolStep(symbol, true);
    else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
        aprsBeacon_symbolStep(symbol, false);
    else if (msg.keys & (KEY_STAR | KEY_HASH))
        aprsBeacon_symbolTurn(symbol, (msg.keys & KEY_HASH) != 0);
}

static void commentKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    char *typed = ui_state->new_meta_text;

    if (msg.keys & KEY_ENTER) {
        _ui_textInputConfirm(typed);
        // The cursor alone is nothing typed
        const size_t length = (strcmp(typed, "_") == 0) ? 0 : strlen(typed);
        settings_setData(&state.settings, SETTING_APRS_COMMENT,
                         (const uint8_t *)typed, length);
        ui_state->edit_mode = false;
    } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        _ui_textInputDel(typed);
    } else if (input_isCharPressed(msg)) {
        _ui_textInputKeypad(typed, sizeof(state.settings.aprsComment) - 1, msg,
                            false);
    }
}

/*
 * Kept only if it is empty, for off, or inside a band; else it stays as typed.
 */
static void saveFrequency(ui_state_t *ui_state)
{
    const char *typed = ui_state->new_meta_text;
    int32_t steps = 0;

    if ((typed[0] != '\0') && (converter_parse(typed, &steps) < 0))
        return;
    if (settings_setNumber(&state.settings, SETTING_APRS_FREQUENCY,
                           (int64_t)steps * CONVERTER_UNIT_HZ)
        == 0)
        ui_state->edit_mode = false;
}

static void frequencyKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    char *typed = ui_state->new_meta_text;
    const size_t length = strlen(typed);
    char character;

    if (msg.keys & KEY_ENTER) {
        saveFrequency(ui_state);
        return;
    }
    if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        if (length != 0)
            typed[length - 1] = '\0';
        return;
    }

    if ((msg.keys & KEY_STAR) && (strchr(typed, '.') == NULL))
        character = '.';
    else if (input_isNumberPressed(msg))
        character = (char)('0' + input_getPressedNumber(msg));
    else
        return;

    if (length < (FREQUENCY_SIZE - 1)) {
        typed[length] = character;
        typed[length + 1] = '\0';
    }
}

void _ui_aprsBeaconKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    const uint8_t row = ui_state->menu_selected;
    const uint16_t id = (row == ROW_STATUS) ? SETTING_COUNT : settingOf(row);
    const bool typing = (id == SETTING_APRS_COMMENT)
                     || (id == SETTING_APRS_FREQUENCY);

    if ((msg.keys & KEY_ESC) || ((msg.keys & KEY_ENTER) && !typing)) {
        ui_state->edit_mode = false;
        return;
    }

    switch (id) {
        case SETTING_COUNT:
            break;
        case SETTING_APRS_SYMBOL:
            symbolKey(msg);
            break;
        case SETTING_APRS_COMMENT:
            commentKey(ui_state, msg);
            break;
        case SETTING_APRS_FREQUENCY:
            frequencyKey(ui_state, msg);
            break;
        default:
            if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
                _ui_settingsListChange(id, true);
            else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
                _ui_settingsListChange(id, false);
            break;
    }
}

#endif // CONFIG_APRS_AUTO
