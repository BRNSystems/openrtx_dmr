/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_FIELD_TOOLS

#include "core/converter.h"
#include "core/gateway.h"
#include "core/graphics.h"
#include "core/sat_track.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/text_wrap.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

#define ROW_SIZE 32          ///< Bytes of a text of a row.
#define CLOCK_YEAR_MIN 25    ///< A clock before 2025 was never set.
#define JUMP_STEPS 10        ///< Steps of a setting for * and #.
#define LONG_RANGE_STEPS 100 ///< From here on they work.
#define TEXT_LINES 4         ///< Of _ui_fieldText().

static int optionsEnter(void);
static bool optionsKey(const kbd_msg_t msg, bool *home);
static int optionHelp(void);
static void optionsDraw(void);

static const struct fieldTool optionsTool = {
    .name = "Settings",
    .enter = optionsEnter,
    .key = optionsKey,
    .draw = optionsDraw,
};

static const struct fieldTool *const tools[] = {
#ifdef CONFIG_MISSED_CALLS
    &ui_missedTool,
#endif
#ifdef CONFIG_OVER_REPORT
    &ui_overReportTool,
#endif
#ifdef CONFIG_SATELLITES
    &ui_satellitesTool,
#endif
#ifdef CONFIG_RADAR
    &ui_radarTool,
#endif
#ifdef CONFIG_MAP
    &ui_mapTool,
#endif
    &ui_placeTool,      &ui_fixedTool,
#ifdef CONFIG_BATTERY_LOG
    &ui_batteryTool,
#endif
#ifdef CONFIG_QR_CODE
    &ui_qrTool,
#endif
#ifdef CONFIG_AUDIO_SPECTRUM
    &ui_spectrumTool,   &ui_audioScopeTool, &ui_toneTool,
#endif
#ifdef CONFIG_CONVERTER
    &ui_converterTool,
#endif
#ifdef CONFIG_MORSE_TRAINER
    &ui_morseTool,
#endif
#ifdef CONFIG_TOTP
    &ui_totpTool,
#endif
#ifdef CONFIG_PARROT
    &ui_relayTool,
#endif
#ifdef CONFIG_LONE_WORKER
    &ui_loneTool,
#endif
#ifdef CONFIG_EMCOM
    &ui_paceTool,       &ui_scheduleTool,   &ui_rollTool,
#endif
#ifdef CONFIG_PROFILES
    &ui_profileTool,
#endif
#ifdef CONFIG_SHORTCUTS
    &ui_shortcutTool,
#endif
#ifdef CONFIG_ZONE_PLACES
    &ui_zonePlaceTool,
#endif
    &optionsTool,
};

static const uint16_t options[] = {
#ifdef CONFIG_MISSED_CALLS
    SETTING_REC_MISSED,
#endif
#ifdef CONFIG_OVER_REPORT
    SETTING_OVER_REPORT,
#endif
    SETTING_GPS_FIXED,
    SETTING_GPS_FIXED_SEND,
#ifdef CONFIG_CONVERTER
    SETTING_CONVERTER_ON,    SETTING_CONVERTER_TX,
#endif
#ifdef CONFIG_RX_FILTER
    SETTING_RX_BASS,         SETTING_RX_MID,
    SETTING_RX_TREBLE,       SETTING_RX_NOTCH,
    SETTING_RX_NOTCH_HZ,
#endif
#ifdef CONFIG_SATELLITES
    SETTING_SAT_DOPPLER,     SETTING_SAT_MIN_ELEVATION,
    SETTING_SAT_PICTURE,
#endif
#ifdef CONFIG_RADAR
    SETTING_RADAR_COURSE_UP,
#endif
#ifdef CONFIG_MORSE_TRAINER
    SETTING_CW_TRAIN_SPEED,  SETTING_CW_TRAIN_LESSON,
#endif
#ifdef CONFIG_BATTERY_LOG
    SETTING_BATTERY_LOG,
#endif
#ifdef CONFIG_QR_CODE
    SETTING_QR_CONTENT,
#endif
#ifdef CONFIG_AUDIO_SPECTRUM
    SETTING_SPECTRUM_PEAKS,
#endif
#ifdef CONFIG_EMCOM
    SETTING_SCHEDULE_ALERT,  SETTING_SCHEDULE_TUNE,
    SETTING_ROLL_QUIET,
#endif
#ifdef CONFIG_SHORTCUTS
    SETTING_SHORTCUTS,
#endif
#ifdef CONFIG_ZONE_PLACES
    SETTING_ZONE_AUTO,
#endif
};

static const struct fieldTool *openTool; ///< NULL for the menu.
static bool direct;                      ///< Opened without the menu.
static uint8_t menu;                     ///< Selected in the menu.
static uint8_t option;                   ///< Selected in the options.
static int64_t beforeJump;               ///< Of the option, before '#'.
static bool txBlocked;                   ///< By the converter, last seen.
static bool txHeld;                      ///< After power-on, last seen.

int _ui_fieldEnter(void)
{
    openTool = NULL;
    direct = false;
    return 0;
}

int _ui_fieldOpen(const struct fieldTool *tool)
{
    const int ret = tool->enter();

    if (ret < 0)
        return ret;

    openTool = tool;
    direct = true;
    return 0;
}

const struct fieldTool *_ui_fieldTool(const size_t index)
{
    return (index < ARRAY_SIZE(tools)) ? tools[index] : NULL;
}

static void closeTool(void)
{
    if ((openTool != NULL) && (openTool->leave != NULL))
        openTool->leave();
    openTool = NULL;
}

void _ui_fieldExit(void)
{
    closeTool();
}

uint8_t _ui_fieldMove(const uint8_t selected, const size_t count,
                      const kbd_msg_t msg)
{
    if (msg.keys & (KEY_UP | KNOB_LEFT))
        return (uint8_t)((selected + count - 1U) % count);
    if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
        return (uint8_t)((selected + 1U) % count);

    return selected;
}

bool _ui_fieldKey(const kbd_msg_t msg, bool *home)
{
    if (openTool != NULL) {
        if (openTool->key(msg, home))
            return true;
        closeTool();
        return !direct;
    }

    if (msg.keys & KEY_ESC)
        return false;

    menu = _ui_fieldMove(menu, ARRAY_SIZE(tools), msg);
    if ((msg.keys & KEY_ENTER) && (tools[menu]->enter() == 0))
        openTool = tools[menu];
    return true;
}

int _ui_fieldHelp(void)
{
    if (openTool == &optionsTool)
        return optionHelp();
    if (openTool != NULL)
        return -ENOENT;

    const char *name = tools[menu]->name;
    const char *text = _ui_menuHelpText(TOOLS, name);

    return (text != NULL) ? _ui_helpShowText(name, text) : -ENOENT;
}

bool _ui_fieldTick(bool *sync_rtx)
{
    bool redraw = false;

#ifdef CONFIG_SATELLITES
    _ui_satellitesFollow(sync_rtx);
#endif
    // The radio learns that TX is refused, whoever changed the settings
    const bool blocked = converter_txBlocked(&state.settings);
    if (blocked != txBlocked) {
        txBlocked = blocked;
        *sync_rtx = true;
    }
    const bool isHeld = state_txHeld();
    if (isHeld != txHeld) {
        txHeld = isHeld;
        *sync_rtx = true;
    }
#ifdef CONFIG_MISSED_CALLS
    redraw = _ui_missedTick();
#endif
#ifdef CONFIG_OVER_REPORT
    if (_ui_overReportTick())
        redraw = true;
#endif
#ifdef CONFIG_SHORTCUTS
    if (_ui_shortcutTick())
        redraw = true;
#endif
    if ((openTool != NULL) && (openTool->tick != NULL) && openTool->tick())
        redraw = true;

    return redraw;
}

#ifdef CONFIG_SAFE_START
/*
 * The seconds left of the safe power-on, and what is held.
 */
static bool drawHold(void)
{
    static const char *const names[SAFE_START_MODES] = {
        [SAFE_START_OFF] = "",
        [SAFE_START_NO_TX] = "Own TX off",
        [SAFE_START_QUIET] = "Quiet",
        [SAFE_START_BOTH] = "Safe",
    };
    const uint8_t mode = last_state.settings.safeStart;

    if ((last_state.holdLeft == 0) || (mode >= SAFE_START_MODES))
        return false;

    gfx_print(layout.top_pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_WARNING), "%s %u s", names[mode],
              last_state.holdLeft);
    return true;
}
#endif

bool _ui_fieldDrawTop(void)
{
#ifdef CONFIG_SAFE_START
    if (drawHold())
        return true;
#endif
#ifdef CONFIG_EMCOM
    if (_ui_scheduleDrawTop())
        return true;
#endif
#ifdef CONFIG_MISSED_CALLS
    if (_ui_missedDrawTop())
        return true;
#endif
#ifdef CONFIG_SATELLITES
    return _ui_satellitesDrawTop();
#else
    return false;
#endif
}

/*
 * A message its mode has not begun with: the UI goes back to another mode
 * after it. Not inlined: the copy of the status is large.
 */
static bool __attribute__((noinline)) messageWaits(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    return (state.smsTxRequest != SMS_TX_REQUEST_NONE)
        || (status.smsTxRequest != SMS_TX_REQUEST_NONE);
}

bool _ui_fieldRadioFree(void)
{
    if (messageWaits())
        return false;
#ifdef CONFIG_PARROT
    if (gateway_isAway())
        return false;
#endif
#ifdef CONFIG_SATELLITES
    if (satTrack_running())
        return false;
#endif
#ifdef CONFIG_DMR_ROAM
    if (ui_roaming())
        return false;
#endif
#ifdef CONFIG_DUAL_WATCH
    if (state.dualAway)
        return false;
#endif
    return true;
}

/*
 * Options: the settings of the tools
 */

static int optionsEnter(void)
{
    option = 0;
    return 0;
}

/*
 * Many steps at once, for a setting with a long range.
 */
static void optionJump(const bool up)
{
    const struct settingInfo *info = settings_info(options[option]);

    settings_getNumber(&state.settings, options[option], &beforeJump);
    if ((info->max - info->min) < (info->step * LONG_RANGE_STEPS))
        return;

    for (size_t i = 0; i < JUMP_STEPS; i++)
        _ui_settingsListChange(options[option], up);
}

/*
 * The press of # that opens the help has made a jump already: take it back.
 */
static int optionHelp(void)
{
    char label[ROW_SIZE];

    settings_setNumber(&state.settings, options[option], beforeJump);
    _ui_settingsListLabel(label, sizeof(label), options[option]);
    return _ui_helpShowSetting(NULL, label);
}

static bool optionsKey(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    option = _ui_fieldMove(option, ARRAY_SIZE(options), msg);
    if (msg.keys & (KEY_ENTER | KEY_RIGHT))
        _ui_settingsListChange(options[option], true);
    else if (msg.keys & KEY_LEFT)
        _ui_settingsListChange(options[option], false);
    else if (msg.keys & (KEY_STAR | KEY_HASH))
        optionJump((msg.keys & KEY_HASH) != 0);

    return true;
}

static void optionRow(const size_t index, char *left, char *right,
                      const size_t size)
{
    _ui_settingsListLabel(left, (uint8_t)size, options[index]);
    _ui_settingsListValue(right, (uint8_t)size, options[index]);
}

static void optionsDraw(void)
{
    _ui_fieldList(optionsTool.name, ARRAY_SIZE(options), option, optionRow);
}

/*
 * Drawing
 */

void _ui_fieldTitle(const char *title)
{
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", title);
}

void _ui_fieldList(const char *title, const size_t count, const size_t selected,
                   fieldRow_t row)
{
    const size_t rows = _ui_menuRows();
    const size_t first = (selected < rows) ? 0 : (selected - rows + 1U);
    point_t pos = layout.line1_pos;
    char left[ROW_SIZE];
    char right[ROW_SIZE];

    _ui_fieldTitle(title);
    for (size_t i = first; (i < count) && (i < (first + rows)); i++) {
        left[0] = '\0';
        right[0] = '\0';
        row(i, left, right, ROW_SIZE);
        _ui_toolsRow(pos, i == selected, left, right);
        pos.y += layout.menu_h;
    }
}

void _ui_fieldMessage(const char *title, const char *message)
{
    _ui_fieldTitle(title);
    _ui_printFitted(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", message);
}

static uint16_t charWidth(const char c)
{
    const char buf[2] = { c, '\0' };

    return gfx_getTextWidth(layout.menu_font, buf);
}

void _ui_fieldText(const char *text)
{
    struct textLine lines[TEXT_LINES];
    point_t pos = layout.line1_pos;
    size_t count = text_wrap(text, _ui_lineWidth(), charWidth, lines,
                             TEXT_LINES);

    if (count > TEXT_LINES)
        count = TEXT_LINES;
    for (size_t i = 0; i < count; i++) {
        pos.y += layout.menu_h;
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), "%.*s", (int)lines[i].len,
                  lines[i].start);
    }
}

void _ui_fieldHint(const char *hint)
{
    _ui_printFitted(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", hint);
}

uint32_t _ui_fieldClock(const datetime_t *time)
{
    return (time->year < CLOCK_YEAR_MIN) ? 0 : datetime_toSeconds(time);
}

void _ui_fieldTime(char *buf, const size_t size, const uint32_t time)
{
    const datetime_t local = utcToLocalTime(datetime_fromSeconds(time),
                                            last_state.settings.utc_timezone);

    snprintf(buf, size, "%02d:%02d", local.hour, local.minute);
}

static void menuRow(const size_t index, char *left, char *right,
                    const size_t size)
{
    (void)right;
    snprintf(left, size, "%s", tools[index]->name);
}

void _ui_drawField(void)
{
    if (openTool != NULL)
        openTool->draw();
    else
        _ui_fieldList("More tools", ARRAY_SIZE(tools), menu, menuRow);
}

#endif // CONFIG_FIELD_TOOLS
