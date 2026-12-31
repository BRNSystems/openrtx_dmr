/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_NET_CLIENTS

#include "core/html_text.h"
#include "core/net_services.h"
#include "core/state.h"
#include "core/text_edit.h"
#include "core/url.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#ifdef CONFIG_USB_NET
#include "interfaces/usb_net.h"
#endif
#include "ui/ui_default.h"
#include "ui/ui_netclient.h"

#include <stdlib.h>
#include <string.h>

#define KEY_STAR_INDEX 10 ///< input_getPressedChar() of '*'.
#define KEY_HASH_INDEX 11
#define CURSOR_MARK '|'

/// Symbols of the keys, those of addresses and commands on '*'.
static const char *const lineSymbols[] = {
    " 0",
    ".,?!1'\"",
    "abc2ABC",
    "def3DEF",
    "ghi4GHI",
    "jkl5JKL",
    "mno6MNO",
    "pqrs7PQRS",
    "tuv8TUV",
    "wxyz9WXYZ",
    "/:-_?=&#@%+*;()<>[]{}~$^\\|",
};

/**
 * The line being typed, on the heap meanwhile.
 */
struct netLine {
    struct textEdit te;
    const char *title;
    bool digits;
    char buf[URL_SIZE];
    char window[URL_SIZE + 1]; ///< With the cursor mark.
};

static struct netLine *line;
static bool onUsb; ///< USB Network runs for a screen of ours.

/*
 * The way
 */

const char *_ui_netWayStart(uint8_t *link)
{
    if (state.settings.netWay == NET_WAY_AIR) {
        *link = NET_LINK_AIR;
        return NULL;
    }

#ifdef CONFIG_USB_NET
    if (!onUsb && (usbNet_start(state.settings.dmr_id) != 0))
        return "USB in use";
    onUsb = true;
    *link = NET_LINK_USB;
    return NULL;
#else
    return "No USB Network";
#endif
}

void _ui_netWayStop(void)
{
#ifdef CONFIG_USB_NET
    if (onUsb)
        usbNet_stop();
#endif
    onUsb = false;
}

bool _ui_netWayOnUsb(void)
{
    return onUsb;
}

void _ui_netWayStep(void)
{
    _ui_netWayStop();
    state.settings.netWay = (state.settings.netWay + 1) % NET_WAY_NUM;
}

const char *_ui_netWayName(void)
{
    return (state.settings.netWay == NET_WAY_AIR) ? "Radio (TX)" : "PC";
}

/*
 * Typing
 */

bool _ui_netLineOpen(const char *title, const char *text, const size_t size,
                     const bool digits)
{
    _ui_netLineClose();
    line = (struct netLine *)calloc(1, sizeof(*line));
    if (line == NULL)
        return false;

    const size_t len = strnlen(text, size - 1);
    memcpy(line->buf, text, len);
    textedit_init(&line->te, line->buf, len, size - 1);
    line->te.cursor = len;
    line->title = title;
    line->digits = digits;
    return true;
}

void _ui_netLineClose(void)
{
    // It may have been a password
    if (line != NULL)
        memset(line, 0x00, sizeof(*line));
    free(line);
    line = NULL;
}

bool _ui_netLineIsOpen(void)
{
    return line != NULL;
}

const char *_ui_netLineText(void)
{
    return line->buf;
}

static void typeChar(const uint8_t key)
{
    if (key == KEY_HASH_INDEX) {
        line->digits = !line->digits;
        textedit_commit(&line->te);
        return;
    }
    if (line->digits) {
        textedit_commit(&line->te);
        textedit_insert(&line->te,
                        (key == KEY_STAR_INDEX) ? '.' : (char)('0' + key));
        return;
    }
    textedit_tap(&line->te, key, lineSymbols[key], getTick(),
                 input_longPressMs());
}

uint8_t _ui_netLineKey(const kbd_msg_t msg)
{
    struct textEdit *te = &line->te;

    if ((msg.keys & KEY_ESC) != 0) {
        if (msg.long_press || (te->len == 0))
            return NET_LINE_LEFT;
        textedit_backspace(te);
        return NET_LINE_TYPING;
    }
    if (msg.long_press)
        return NET_LINE_TYPING;

    if ((msg.keys & KEY_ENTER) != 0)
        return NET_LINE_DONE;
    if ((msg.keys & (KEY_UP | KEY_LEFT | KNOB_LEFT)) != 0) {
        textedit_move(te, false);
    } else if ((msg.keys & (KEY_DOWN | KEY_RIGHT | KNOB_RIGHT)) != 0) {
        textedit_move(te, true);
    } else if (input_isCharPressed(msg)) {
        const uint8_t key = input_getPressedChar(msg);
        if (key <= KEY_HASH_INDEX)
            typeChar(key);
    }

    return NET_LINE_TYPING;
}

void _ui_drawNetLine(void)
{
    const struct textEdit *te = &line->te;
    const int16_t top = (int16_t)(layout.top_h + 1);
    const int16_t bottom = (int16_t)(CONFIG_SCREEN_HEIGHT - layout.bottom_h);
    const int16_t x = (int16_t)layout.horizontal_pad;
    const uint16_t maxX = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;

    memcpy(line->window, te->buf, te->cursor);
    line->window[te->cursor] = CURSOR_MARK;
    memcpy(line->window + te->cursor + 1, te->buf + te->cursor,
           te->len - te->cursor + 1);
    // What a page has filled in may be anything
    for (char *p = line->window; *p != '\0'; p++) {
        if ((*p < ' ') || (*p > '~'))
            *p = '?';
    }

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s  %s",
                    line->title, line->digits ? "123" : "abc");
    const int16_t scroll =
        gfx_scrollOffsetForCursor(layout.message_font, line->window, te->cursor,
                                  (uint16_t)x, maxX, bottom - top);
    const point_t start = {
        x,
        (int16_t)(top + gfx_getFontHeight(layout.message_font) - scroll),
    };
    gfx_printBufferClipped(start, layout.message_font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT), line->window, maxX, top,
                           bottom);
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "# abc/123, Esc del");
}

/*
 * Texts
 */

uint16_t _ui_netCharWidth(const char c)
{
    const char text[] = { c, '\0' };

    if ((c == HTML_HEADING) || (c == HTML_ITEM_END)
        || ((uint8_t)c >= HTML_ITEM))
        return 0;

    return gfx_getTextWidth(layout.message_font, text);
}

static uint8_t lineHeight(void)
{
    return gfx_getFontHeight(layout.message_font) + 2;
}

uint8_t _ui_netTextRows(void)
{
    const uint8_t rows =
        (CONFIG_SCREEN_HEIGHT - layout.bottom_h - layout.top_h - 2)
        / lineHeight();

    return (rows < NET_TEXT_ROWS_MAX) ? rows : NET_TEXT_ROWS_MAX;
}

point_t _ui_netTextPos(const uint8_t row)
{
    const point_t pos = {
        (int16_t)layout.horizontal_pad,
        (int16_t)(layout.top_h + ((row + 1) * lineHeight())),
    };

    return pos;
}

#endif // CONFIG_NET_CLIENTS
