/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_NET_CLIENTS

#include "core/fs.h"
#include "core/net_socket.h"
#include "core/net_term.h"
#include "core/state.h"
#include "core/text_wrap.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"
#include "ui/ui_netclient.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define FIELDS 3
#define FIELD_SIZE 64
#define LINE_SIZE 160
#define LINES (NET_TEXT_ROWS_MAX + 1) ///< Wrapped at once.
#define TYPING_TEXT FIELDS            ///< Not one of the fields.
#define KEY_HASH_INDEX 11

/// Lines of the files, and rows of the form.
enum terminalField { FIELD_HOST = 0, FIELD_KIND };
enum ircField { FIELD_SERVER = 0, FIELD_NICK, FIELD_CHANNEL };

#define TERMINAL_FILE "/config/terminal.txt"
#define IRC_FILE "/config/irc.txt"

static const char *const kindNames[] = {
    [NET_TERM_TELNET] = "Telnet",
    [NET_TERM_TCP] = "TCP",
    [NET_TERM_UDP] = "UDP",
    [NET_TERM_ROOM] = "Own chat",
};

/**
 * The screen, on the heap while it is open.
 */
struct terminalUi {
    const char *note;
    uint16_t back;  ///< Lines scrolled up from the end.
    uint8_t row;    ///< Chosen in the form.
    uint8_t typing; ///< Field typed, or TYPING_TEXT.
    bool isIrc;
    bool connected; ///< The form was left.
    char fields[FIELDS][FIELD_SIZE];
};

static struct terminalUi *tu;

/*
 * The form
 */

static uint8_t fieldCount(void)
{
    return tu->isIrc ? 3 : 2;
}

static const char *fileName(void)
{
    return tu->isIrc ? IRC_FILE : TERMINAL_FILE;
}

/*
 * The fields, a line each.
 */
static void readFields(void)
{
    struct fsFile *file;
    char text[FIELDS * FIELD_SIZE];

    if (fs_open(&file, fileName(), FS_O_READ) < 0)
        return;
    const int len = fs_read(file, text, sizeof(text) - 1);
    fs_close(file);
    text[(len > 0) ? len : 0] = '\0';

    const char *p = text;
    for (uint8_t i = 0; i < fieldCount(); i++) {
        const size_t size = strcspn(p, "\r\n");
        const size_t part = (size < FIELD_SIZE) ? size : (FIELD_SIZE - 1);
        for (size_t k = 0; k < part; k++)
            tu->fields[i][k] = ((p[k] >= ' ') && (p[k] <= '~')) ? p[k] : '?';
        p += size;
        p += (*p == '\r') ? 1 : 0;
        p += (*p == '\n') ? 1 : 0;
    }
}

static void writeFields(void)
{
    struct fsFile *file;

    fs_mkdir("/config");
    if (fs_open(&file, fileName(), FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) < 0)
        return;
    for (uint8_t i = 0; i < fieldCount(); i++) {
        fs_write(file, tu->fields[i], strlen(tu->fields[i]));
        fs_write(file, "\n", 1);
    }
    fs_close(file);
}

static uint8_t kindOf(void)
{
    if (tu->isIrc)
        return NET_TERM_IRC;
    for (uint8_t i = 0; i < ARRAY_SIZE(kindNames); i++) {
        if (strcmp(tu->fields[FIELD_KIND], kindNames[i]) == 0)
            return i;
    }

    return NET_TERM_TELNET;
}

int _ui_terminalEnter(const bool isIrc)
{
    tu = (struct terminalUi *)calloc(1, sizeof(*tu));
    if (tu == NULL)
        return -ENOMEM;

    tu->isIrc = isIrc;
    readFields();
    tu->row = 1;
    if (isIrc && (tu->fields[FIELD_NICK][0] == '\0'))
        strncpy(tu->fields[FIELD_NICK], state.settings.callsign,
                sizeof(state.settings.callsign) - 1);
    return 0;
}

static void disconnect(void)
{
    netTerm_close();
    _ui_netWayStop();
    tu->connected = false;
}

void _ui_terminalExit(void)
{
    if (tu == NULL)
        return;

    disconnect();
    _ui_netLineClose();
    free(tu);
    tu = NULL;
}

static void connectTo(void)
{
    struct netTermTarget target = {
        .host = tu->fields[FIELD_HOST],
        .nick = tu->fields[FIELD_NICK],
        .channel = tu->fields[FIELD_CHANNEL],
        .kind = kindOf(),
    };

    tu->note = _ui_netWayStart(&target.link);
    if (tu->note != NULL)
        return;
    const int ret = netTerm_open(&target);
    if (ret != 0) {
        tu->note = netSocket_problem(ret);
        _ui_netWayStop();
        return;
    }
    tu->connected = true;
    tu->back = 0;
}

/*
 * Keys
 */

static void type(const uint8_t what, const char *title, const char *text,
                 const size_t size, const bool digits)
{
    tu->typing = what;
    if (_ui_netLineOpen(title, text, size, digits) == false)
        tu->note = "No memory";
}

static const char *fieldName(const uint8_t field)
{
    static const char *const names[] = { "Host", "Kind" };
    static const char *const ircNames[] = { "Server", "Nick", "Channel" };

    return tu->isIrc ? ircNames[field] : names[field];
}

static void typed(const char *text)
{
    if (tu->typing != TYPING_TEXT) {
        char *field = tu->fields[tu->typing];
        strncpy(field, text, FIELD_SIZE - 1);
        writeFields();
        _ui_netLineClose();
        return;
    }

    // It stays to be sent again if there was no place
    if (netTerm_say(text)) {
        tu->back = 0;
        _ui_netLineClose();
    } else {
        tu->note = "Not sent yet";
    }
}

static void lineKey(const kbd_msg_t msg)
{
    const uint8_t result = _ui_netLineKey(msg);

    if (result == NET_LINE_DONE)
        typed(_ui_netLineText());
    else if (result == NET_LINE_LEFT)
        _ui_netLineClose();
}

static void enterForm(void)
{
    const uint8_t field = tu->row - 1;

    if (tu->row == 0) {
        _ui_netWayStep();
    } else if (tu->row > fieldCount()) {
        connectTo();
    } else if (!tu->isIrc && (field == FIELD_KIND)) {
        const uint8_t kind = (kindOf() + 1) % ARRAY_SIZE(kindNames);
        strncpy(tu->fields[field], kindNames[kind], FIELD_SIZE - 1);
        writeFields();
    } else {
        type(field, fieldName(field), tu->fields[field], FIELD_SIZE,
             field == FIELD_HOST);
    }
}

static bool formKey(const kbd_msg_t msg)
{
    const uint8_t rows = fieldCount() + 2;

    if ((msg.keys & KEY_ESC) != 0)
        return false;
    if (msg.long_press)
        return true;

    if ((msg.keys & (KEY_UP | KNOB_LEFT)) != 0)
        tu->row = (tu->row + rows - 1) % rows;
    else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0)
        tu->row = (tu->row + 1) % rows;
    else if ((msg.keys & KEY_ENTER) != 0)
        enterForm();

    return true;
}

static void openKey(const kbd_msg_t msg)
{
    struct netTermView view;

    netTerm_view(&view);
    if ((msg.keys & KEY_ESC) != 0) {
        if (msg.long_press || view.over)
            disconnect();
        else
            tu->note = "Hold Esc to end";
        return;
    }
    if (msg.long_press)
        return;

    if ((msg.keys & (KEY_UP | KNOB_LEFT)) != 0) {
        tu->back++; // As far as there are lines, once it is drawn
    } else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0) {
        tu->back -= (tu->back > 0) ? 1 : 0;
    } else if (view.open
               && (((msg.keys & KEY_ENTER) != 0) || input_isCharPressed(msg))) {
        type(TYPING_TEXT, view.password ? "Password" : "Send", "", LINE_SIZE,
             false);
        // The key that began it is typed
        if (input_isCharPressed(msg) && _ui_netLineIsOpen()
            && (input_getPressedChar(msg) < KEY_HASH_INDEX))
            _ui_netLineKey(msg);
    }
}

bool _ui_terminalKey(const kbd_msg_t msg)
{
    tu->note = NULL;
    if (_ui_netLineIsOpen())
        lineKey(msg);
    else if (tu->connected)
        openKey(msg);
    else
        return formKey(msg);

    return true;
}

bool _ui_terminalTick(void)
{
    if ((tu == NULL) || !tu->connected)
        return false;

    return netTerm_poll((uint32_t)getTick());
}

/*
 * Drawing
 */

static void drawForm(void)
{
    const uint8_t fields = fieldCount();
    point_t pos = layout.line1_pos;

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color((tu->note != NULL) ? THEME_WARNING :
                                                     THEME_TEXT),
                    _ui_lineWidth(), "%s",
                    (tu->note != NULL) ? tu->note :
                    tu->isIrc          ? "IRC" :
                                         "Terminal");
    for (uint8_t i = 0; i < (fields + 2); i++) {
        const char *name = "Connect";
        const char *value = "";
        if (i == 0) {
            name = "Network";
            value = _ui_netWayName();
        } else if (i <= fields) {
            name = fieldName(i - 1);
            value = (!tu->isIrc && ((i - 1) == FIELD_KIND)) ?
                        kindNames[kindOf()] :
                        tu->fields[i - 1];
        }
        _ui_toolsRow(pos, i == tu->row, name, value);
        pos.y += layout.menu_h;
    }
}

/*
 * The last lines of the text, or those before by the lines scrolled.
 */
static void drawText(const char *text)
{
    struct textLine lines[LINES];
    const uint16_t width = _ui_lineWidth();
    const uint8_t rows = _ui_netTextRows();
    size_t count = text_wrap(text, width, _ui_netCharWidth, NULL, 0);
    const size_t most = (count > rows) ? (count - rows) : 0;

    if (tu->back > most)
        tu->back = most;
    size_t skip = most - tu->back;
    const char *at = text;
    while (skip > 0) {
        const size_t step = (skip < (LINES - 1)) ? skip : (LINES - 1);
        text_wrap(at, width, _ui_netCharWidth, lines, LINES);
        at = lines[step].start;
        skip -= step;
    }

    count = text_wrap(at, width, _ui_netCharWidth, lines, LINES);
    for (uint8_t i = 0; (i < count) && (i < rows); i++)
        gfx_print(_ui_netTextPos(i), layout.message_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), "%.*s", (int)lines[i].len,
                  lines[i].start);
}

static void drawOpen(void)
{
    struct netTermView view;

    netTerm_view(&view);
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s",
                    (kindOf() == NET_TERM_ROOM) ? kindNames[NET_TERM_ROOM] :
                    tu->isIrc                   ? tu->fields[FIELD_CHANNEL] :
                                                  tu->fields[FIELD_HOST]);
    drawText(view.text);

    const char *note = view.note;
    if (tu->note != NULL)
        note = tu->note;
    else if (view.limited)
        note = "Waits: TX time used up";
    else if (view.password)
        note = "Enter: password";
    _ui_printFitted(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                    theme_color((view.over || view.limited) ? THEME_WARNING :
                                                              THEME_TEXT),
                    _ui_lineWidth(), "%s", note);
}

void _ui_drawTerminal(void)
{
    if (_ui_netLineIsOpen())
        _ui_drawNetLine();
    else if (tu->connected)
        drawOpen();
    else
        drawForm();
}

#endif // CONFIG_NET_CLIENTS
