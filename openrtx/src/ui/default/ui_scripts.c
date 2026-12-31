/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SCRIPT

#include "core/fs.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/script_run.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/text_wrap.h"
#include "core/utils.h"
#include "core/voicePrompts.h"
#include "ui/ui_default.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > Scripts: the scripts of the radio, their logs and what they may
 * do; and over any screen the text and the beeps they ask for.
 */

#define LIST_MAX 16   ///< Scripts shown.
#define TAIL_SIZE 256 ///< Bytes of a log shown, NUL included.
#define PATH_SIZE 48
#define VALUE_CHARS 16
#define KHZ_DIGITS 6
#define HZ_PER_KHZ 1000U
#define KEY_STAR_INDEX 10 ///< input_getPressedChar() of '*'.
#define KEY_HASH_INDEX 11
#define UI_TICK_MS 25
#define NOTICE_LINES 2

enum scriptsView {
    VIEW_LIST = 0,
    VIEW_LOG,
    VIEW_SETTINGS,
};

static const uint16_t settingIds[] = {
    SETTING_SCRIPT_BOOT,     SETTING_SCRIPT_TX,     SETTING_SCRIPT_TX_TIME,
    SETTING_SCRIPT_TX_SHARE, SETTING_SCRIPT_TX_LOW, SETTING_SCRIPT_TX_HIGH,
};

static const char *const settingNames[] = {
    "At power-on", "May transmit", "Longest TX", "Share", "From MHz", "To MHz",
};

/**
 * The scripts screen, on the heap while it is open.
 */
struct scriptsScreen {
    struct scriptInfo list[LIST_MAX];
    char message[SCRIPT_MESSAGE_SIZE];
    char log[TAIL_SIZE];
    char digits[KHZ_DIGITS + 1]; ///< Frequency being typed, kHz.
    uint8_t count;               ///< Scripts in the list.
    uint8_t selected;            ///< Row of the list; after it the settings.
    uint8_t setting;             ///< Row of the settings.
    uint8_t view;                ///< enum scriptsView.
    uint8_t seen;                ///< Count of the last message.
    bool editing;
};

static struct scriptsScreen *sc;
static uint8_t noticeSeen; ///< Count of the notice on the screen, 0: none.

static void loadList(void)
{
    sc->count = 0;
    while ((sc->count < LIST_MAX)
           && (script_list(sc->count, &sc->list[sc->count]) == 0))
        sc->count++;
    if (sc->selected > sc->count)
        sc->selected = sc->count;
}

/*
 * The end of the log, from the start of a line.
 */
static void loadLog(const char *name)
{
    char path[PATH_SIZE];
    struct fsFile *file;
    int len = 0;

    sc->log[0] = '\0';
    sniprintf(path, sizeof(path), SCRIPT_LOG_DIR "/%s.log", name);
    if (fs_open(&file, path, FS_O_READ) < 0)
        return;

    const int size = fs_size(file);
    if (size >= TAIL_SIZE)
        fs_seek(file, size - (TAIL_SIZE - 1));
    len = fs_read(file, sc->log, TAIL_SIZE - 1);
    fs_close(file);
    sc->log[(len > 0) ? len : 0] = '\0';

    const char *line = strchr(sc->log, '\n');
    if ((size >= TAIL_SIZE) && (line != NULL))
        memmove(sc->log, line + 1, strlen(line + 1) + 1);
}

int _ui_scriptsEnter(void)
{
    const int ret = script_open();
    if (ret < 0)
        return ret;

    free(sc);
    sc = calloc(1, sizeof(*sc));
    if (sc == NULL) {
        script_close();
        return -ENOMEM;
    }

    sc->seen = script_message(sc->message, sizeof(sc->message));
    sc->message[0] = '\0';
    loadList();
    return 0;
}

void _ui_scriptsExit(void)
{
    if (sc == NULL)
        return;

    free(sc);
    sc = NULL;
    script_close();
}

static void ask(const uint8_t what)
{
    if (script_request(what, sc->list[sc->selected].name) < 0)
        strcpy(sc->message, "Busy, try again");
}

static uint8_t moved(const uint8_t selected, const uint8_t rows,
                     const kbd_msg_t msg)
{
    if ((msg.keys & (KEY_UP | KNOB_LEFT)) != 0)
        return (selected + rows - 1) % rows;
    if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0)
        return (selected + 1) % rows;

    return selected;
}

static bool listKey(const kbd_msg_t msg)
{
    const bool script = (sc->selected < sc->count);

    if ((msg.keys & KEY_ESC) != 0)
        return false;

    sc->selected = moved(sc->selected, sc->count + 1, msg);
    if ((msg.keys & KEY_ENTER) != 0) {
        if (!script)
            sc->view = VIEW_SETTINGS;
        else
            ask(sc->list[sc->selected].running ? SCRIPT_ASK_STOP :
                                                 SCRIPT_ASK_START);
    } else if (script && input_isCharPressed(msg)) {
        const uint8_t key = input_getPressedChar(msg);
        if (key == KEY_STAR_INDEX)
            ask(SCRIPT_ASK_TOGGLE);
        if (key == KEY_HASH_INDEX) {
            loadLog(sc->list[sc->selected].name);
            sc->view = VIEW_LOG;
        }
    }

    return true;
}

static bool isFrequency(const uint16_t id)
{
    return (id == SETTING_SCRIPT_TX_LOW) || (id == SETTING_SCRIPT_TX_HIGH);
}

static void editKey(const kbd_msg_t msg)
{
    const size_t len = strlen(sc->digits);

    if ((msg.keys & KEY_ESC) != 0) {
        if (len == 0)
            sc->editing = false;
        else
            sc->digits[len - 1] = '\0';
    } else if ((msg.keys & KEY_ENTER) != 0) {
        if (len == KHZ_DIGITS)
            settings_setNumber(&state.settings, settingIds[sc->setting],
                               (int64_t)strtoul(sc->digits, NULL, 10)
                                   * HZ_PER_KHZ);
        sc->editing = false;
    } else if (input_isCharPressed(msg) && (len < KHZ_DIGITS)) {
        const uint8_t key = input_getPressedChar(msg);
        if (key < KEY_STAR_INDEX) {
            sc->digits[len] = '0' + key;
            sc->digits[len + 1] = '\0';
        }
    }
}

static void settingsKey(const kbd_msg_t msg)
{
    const uint16_t id = settingIds[sc->setting];

    if (sc->editing) {
        editKey(msg);
        return;
    }
    if ((msg.keys & KEY_ESC) != 0) {
        sc->view = VIEW_LIST;
        return;
    }

    sc->setting = moved(sc->setting, ARRAY_SIZE(settingIds), msg);
    if (isFrequency(id)) {
        if ((msg.keys & KEY_ENTER) != 0) {
            sc->digits[0] = '\0';
            sc->editing = true;
        }
    } else if ((msg.keys & (KEY_ENTER | KEY_RIGHT)) != 0) {
        _ui_settingsListChange(id, true);
    } else if ((msg.keys & KEY_LEFT) != 0) {
        _ui_settingsListChange(id, false);
    }
}

bool _ui_scriptsKey(const kbd_msg_t msg)
{
    if (msg.long_press) {
        if ((msg.keys == KEY_HASH) && (sc->view == VIEW_SETTINGS)
            && (sc->editing == false))
            _ui_helpShowSetting("Scripts", settingNames[sc->setting]);
        return true;
    }

    sc->message[0] = '\0';
    switch (sc->view) {
        case VIEW_LIST:
            return listKey(msg);
        case VIEW_LOG:
            if ((msg.keys & KEY_ESC) != 0)
                sc->view = VIEW_LIST;
            break;
        default:
            settingsKey(msg);
            break;
    }

    return true;
}

bool _ui_scriptsTick(void)
{
    uint16_t hz;
    uint16_t ms;
    bool redraw = false;

    if (script_takeBeep(&hz, &ms))
        vp_tone(hz, DIV_ROUND_UP(ms, UI_TICK_MS));

    if (sc != NULL) {
        char message[SCRIPT_MESSAGE_SIZE];
        const uint8_t count = script_message(message, sizeof(message));
        if (count != sc->seen) {
            sc->seen = count;
            strcpy(sc->message, message);
            loadList();
            redraw = true;
        }
    }

    return redraw;
}

bool _ui_scriptsNoticeChanged(bool *up)
{
    char text[SCRIPT_TEXT_SIZE];
    const uint8_t count = script_notice(text, sizeof(text));

    *up = (count != 0);
    if (count == noticeSeen)
        return false;

    noticeSeen = count;
    return true;
}

/*
 * Drawing
 */

static void drawTitle(const char *title)
{
    const bool message = (sc->message[0] != '\0');

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(message ? THEME_WARNING : THEME_TEXT),
                    _ui_lineWidth(), "%s", message ? sc->message : title);
}

/*
 * The first row shown, so that the selected one is.
 */
static uint8_t firstRow(const uint8_t selected)
{
    const uint8_t rows = _ui_menuRows();

    return (selected < rows) ? 0 : (selected - rows + 1);
}

static void drawList(void)
{
    const uint8_t first = firstRow(sc->selected);
    point_t pos = layout.line1_pos;

    drawTitle(script_crashed() ? "Off after a crash" : "Scripts");
    for (uint8_t i = first; (i <= sc->count) && (i < first + _ui_menuRows());
         i++) {
        const struct scriptInfo *info = &sc->list[i];
        char value[VALUE_CHARS] = "";
        if (i < sc->count)
            sniprintf(value, sizeof(value), "%s%s", info->autostart ? "* " : "",
                      info->running ? "On" : "Off");
        _ui_toolsRow(pos, i == sc->selected,
                     (i < sc->count) ? info->name : "Settings", value);
        pos.y += layout.menu_h;
    }
}

static void drawLog(void)
{
    const int16_t top = (int16_t)(layout.top_h + 1);
    const point_t start = {
        (int16_t)layout.horizontal_pad,
        (int16_t)(top + gfx_getFontHeight(layout.message_font)),
    };

    drawTitle(sc->list[sc->selected].name);
    gfx_printBufferClipped(start, layout.message_font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT),
                           (sc->log[0] != '\0') ? sc->log : "No log",
                           CONFIG_SCREEN_WIDTH - layout.horizontal_pad, top,
                           CONFIG_SCREEN_HEIGHT);
}

static void settingValue(char *buf, const uint8_t row)
{
    const uint16_t id = settingIds[row];
    int64_t hz = 0;

    if (isFrequency(id) == false) {
        _ui_settingsListValue(buf, VALUE_CHARS, id);
        return;
    }
    if (sc->editing && (row == sc->setting)) {
        sniprintf(buf, VALUE_CHARS, "%s_", sc->digits);
        return;
    }

    settings_getNumber(&last_state.settings, id, &hz);
    const uint32_t khz = (uint32_t)hz / HZ_PER_KHZ;
    sniprintf(buf, VALUE_CHARS, "%lu.%03lu", (unsigned long)(khz / 1000U),
              (unsigned long)(khz % 1000U));
}

static void drawSettings(void)
{
    const uint8_t first = firstRow(sc->setting);
    point_t pos = layout.line1_pos;

    drawTitle(sc->editing ? "kHz, 6 digits" : "Scripts");
    for (uint8_t i = first;
         (i < ARRAY_SIZE(settingIds)) && (i < first + _ui_menuRows()); i++) {
        char value[VALUE_CHARS] = "";
        settingValue(value, i);
        _ui_toolsRow(pos, i == sc->setting, settingNames[i], value);
        pos.y += layout.menu_h;
    }
}

void _ui_drawScripts(void)
{
    if (sc->view == VIEW_LIST)
        drawList();
    else if (sc->view == VIEW_LOG)
        drawLog();
    else
        drawSettings();
}

static uint16_t charWidth(const char c)
{
    const char buf[2] = { c, '\0' };

    return gfx_getTextWidth(layout.message_font, buf);
}

void _ui_drawNoticeBox(const char *text)
{
    struct textLine lines[NOTICE_LINES];

    size_t count = text_wrap(text, _ui_lineWidth(), charWidth, lines,
                             NOTICE_LINES);
    if (count > NOTICE_LINES)
        count = NOTICE_LINES;

    const uint16_t pitch = gfx_getFontHeight(layout.message_font) + 2;
    const uint16_t height = NOTICE_LINES * pitch + 6;
    const point_t corner = { 0, (int16_t)(CONFIG_SCREEN_HEIGHT - height) };
    point_t pos = {
        (int16_t)layout.horizontal_pad,
        (int16_t)(corner.y + pitch),
    };

    gfx_drawRect(corner, CONFIG_SCREEN_WIDTH, height,
                 theme_color(THEME_BACKGROUND), true);
    gfx_drawRect(corner, CONFIG_SCREEN_WIDTH, height,
                 theme_color(THEME_HIGHLIGHT), false);
    for (size_t i = 0; i < count; i++) {
        gfx_print(pos, layout.message_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), "%.*s", (int)lines[i].len,
                  lines[i].start);
        pos.y += pitch;
    }
}

void _ui_drawScriptsNotice(void)
{
    char text[SCRIPT_TEXT_SIZE];

    if (script_notice(text, sizeof(text)) != 0)
        _ui_drawNoticeBox(text);
}

#endif // CONFIG_SCRIPT
