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
#include "core/graphics.h"
#include "core/text_wrap.h"
#include "ui/ui_default.h"
#include "ui/ui_strings.h"
#ifdef CONFIG_SETTINGS_FILE
#include "core/settings_help.h"
#endif

/*
 * A page of text over the current screen: the help of a menu entry or the
 * key map. Up and Down scroll it, Esc closes it. Its text and lines are on
 * the heap while it is open.
 */

#define HELP_TEXT_SIZE 2048
#define HELP_LINES_MAX 128
#define HELP_TITLE_SIZE 32
#define CHOICE_SEPARATOR '|'

struct helpPage {
    size_t count; ///< Lines, at most HELP_LINES_MAX.
    size_t top;   ///< First line shown.
    struct textLine lines[HELP_LINES_MAX];
    char title[HELP_TITLE_SIZE];
    char text[HELP_TEXT_SIZE];
};

static struct helpPage *page;

/*
 * What the radio's keys do, from the key handling of ui.c.
 */
static const char keyMap[] = "Main screens\n"
                             "Enter: menu\n"
                             "Esc: VFO or channel mode\n"
                             "Up/Down: frequency step or next channel\n"
                             "0-9: type a frequency (VFO)\n"
                             "*: scan\n"
                             "#: M17 destination (M17)\n"
                             "F1: repeat the voice prompt\n"
                             "F1 held: messages, unless F1 is assigned\n"
                             "\n"
                             "MONI held with\n"
                             "1: tone or colour code select\n"
                             "2/3: tone or colour code down/up\n"
                             "4: FM bandwidth\n"
                             "5: mode\n"
                             "6: TX power\n"
                             "7/8: brightness or squelch\n"
                             "9: key lock\n"
                             "0: repeater shift\n"
                             "*: A/B side, #: dual watch\n"
                             "Up/Down: squelch\n"
                             "\n"
                             "Menus\n"
                             "Up/Down: move\n"
                             "Enter: open or edit\n"
                             "Esc: back\n"
                             "# held: help on the entry"
#ifdef CONFIG_BAND_SCOPE
                             "\n\n"
                             "Scope\n"
                             "Up/Down: move the marker\n"
                             "0: marker follows the strongest\n"
                             "Enter: centre on the marker\n"
                             "2: centre on the strongest\n"
                             "#: listen on the marker\n"
                             "*: clear the peaks\n"
                             "1/3: step down/up\n"
                             "4/6: fewer/more bins\n"
                             "5: next step and bins preset\n"
                             "7: waterfall on/off\n"
                             "Esc: back"
#endif
#ifdef CONFIG_VOICE_RECORDER
                             "\n\n"
                             "Recorder\n"
                             "Enter: record or stop\n"
                             "*: pause\n"
                             "#: play or stop\n"
                             "0: mic or radio source\n"
                             "5: send the recording (TX)\n"
                             "Up/Down: select a recording\n"
                             "Esc: back"
#endif
                             ;

static uint16_t charWidth(const char c)
{
    const char buf[2] = { c, '\0' };

    return gfx_getTextWidth(layout.menu_font, buf);
}

/*
 * Lines that fit under the title.
 */
static size_t visibleLines(void)
{
    const uint16_t first = layout.line1_pos.y;

    return (CONFIG_SCREEN_HEIGHT - 1 - first) / layout.menu_h + 1;
}

static int openPage(void)
{
    if (page == NULL)
        page = malloc(sizeof(struct helpPage));
    if (page == NULL)
        return -ENOMEM;

    memset(page, 0, sizeof(struct helpPage));
    return 0;
}

static void wrapPage(void)
{
    const uint16_t width = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;

    page->count = text_wrap(page->text, width, charWidth, page->lines,
                            HELP_LINES_MAX);
    if (page->count > HELP_LINES_MAX)
        page->count = HELP_LINES_MAX;
}

#ifdef CONFIG_SETTINGS_FILE
/*
 * The help of a setting: its text, then its choices one per line.
 */
static void settingText(const struct settingHelp *help)
{
    size_t len = 0;

    if (help->text != NULL)
        len = (size_t)snprintf(page->text, sizeof(page->text), "%s",
                               help->text);
    if ((help->choices == NULL) || (len >= sizeof(page->text)))
        return;

    snprintf(page->text + len, sizeof(page->text) - len, "\n\n%s:\n%s",
             currentLanguage->choices, help->choices);
    for (char *p = page->text + len; *p != '\0'; p++) {
        if (*p == CHOICE_SEPARATOR)
            *p = '\n';
    }
}
#endif

bool _ui_helpOpen(void)
{
    return page != NULL;
}

void _ui_helpClose(void)
{
    free(page);
    page = NULL;
}

int _ui_helpShowSetting(const char *menu, const char *label)
{
    const int ret = openPage();
    if (ret < 0)
        return ret;

    snprintf(page->title, sizeof(page->title), "%s", label);
    snprintf(page->text, sizeof(page->text), "%s", currentLanguage->noHelp);
#ifdef CONFIG_SETTINGS_FILE
    const int id = settings_helpFind(menu, label);
    if (id >= 0)
        settingText(settings_help(id));
#else
    (void)menu;
#endif
    wrapPage();
    return 0;
}

int _ui_helpShowKeys(void)
{
    const int ret = openPage();
    if (ret < 0)
        return ret;

    snprintf(page->title, sizeof(page->title), "%s", currentLanguage->keyMap);
    snprintf(page->text, sizeof(page->text), "%s", keyMap);
    wrapPage();
    return 0;
}

void _ui_helpKey(const kbd_msg_t msg)
{
    const size_t shown = visibleLines();
    const size_t last = (page->count > shown) ? (page->count - shown) : 0;

    if (msg.keys & KEY_ESC) {
        _ui_helpClose();
    } else if ((msg.keys & (KEY_UP | KNOB_LEFT)) && (page->top > 0)) {
        page->top--;
    } else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) && (page->top < last)) {
        page->top++;
    }
}

void _ui_drawHelp(void)
{
    const size_t shown = visibleLines();
    point_t pos = layout.line1_pos;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", page->title);

    for (size_t i = page->top; (i < page->count) && (i < (page->top + shown));
         i++) {
        const struct textLine *line = &page->lines[i];
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), "%.*s", (int)line->len, line->start);
        pos.y += layout.menu_h;
    }
}
