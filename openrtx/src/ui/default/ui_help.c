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
#include "core/voicePromptUtils.h"
#include "ui/ui_default.h"
#include "ui/ui_strings.h"
#ifdef CONFIG_SETTINGS_FILE
#include "core/settings_help.h"
#endif

/*
 * A page of text over the current screen: the help of a menu entry or the
 * key map. Up and Down scroll it, F1 reads it aloud or stops that, Esc
 * closes it. Its text and lines are on the heap while it is open.
 */

#define HELP_TEXT_SIZE 2048
#define HELP_LINES_MAX 128
#define HELP_TITLE_SIZE 32
#define CHOICE_SEPARATOR '|'

struct helpPage {
    size_t count; ///< Lines, at most HELP_LINES_MAX.
    size_t top;   ///< First line shown.
    struct textLine lines[HELP_LINES_MAX];
    char *text;   ///< The help, in speech after the title.
    char speech[HELP_TITLE_SIZE + HELP_TEXT_SIZE]; ///< Title, '\n', help.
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
#ifdef CONFIG_CHANNEL_TOOLS
                             "   or a channel number\n"
#endif
#ifdef CONFIG_SHORTCUTS
                             "0-9 held: its shortcut\n"
#endif
                             "*: scan\n"
                             "#: tone (FM),\n"
                             "   M17 destination (M17)\n"
                             "F1: messages, or with voice on\n"
                             "   repeat the voice prompt\n"
                             "F1 held: messages\n"
                             "F1 can be set in Accessibility\n"
                             "\n"
                             "MONI held with\n"
                             "1: tone or colour code select\n"
                             "2/3: tone or colour code down/up\n"
                             "4: FM bandwidth\n"
                             "5: mode\n"
                             "6: TX power\n"
#ifdef CONFIG_SCREEN_BRIGHTNESS
                             "7/8: brightness\n"
#else
                             "7/8: squelch down/up\n"
                             "7 held: squelch from the noise\n"
#endif
                             "9: key lock\n"
#ifdef CONFIG_CHANNEL_DIR
                             "0: repeater shift (VFO),\n"
                             "   direct, reverse (channel)\n"
#else
                             "0: repeater shift\n"
#endif
                             "*: A/B side, #: dual watch\n"
                             "Up/Down: squelch\n"
#ifdef CONFIG_CHANNEL_TOOLS
                             "Enter: save as a channel\n"
#endif
#ifdef CONFIG_SCREENSHOT
                             "F1: save a screenshot\n"
#endif
                             "\n"
                             "Menus\n"
                             "Up/Down: move\n"
                             "Enter: open or edit\n"
                             "Esc: back\n"
                             "# held: help on the entry\n"
#ifdef CONFIG_CHANNEL_TOOLS
                             "0 in Channels, Contacts, Banks:\n"
                             "   search by name\n"
                             "2 in Channels: add the one on now\n"
#endif
                             "F1 in the help: read it aloud"
#ifdef CONFIG_GPS_SKY
                             "\n\n"
                             "GPS\n"
                             "1: mark, 2: waypoints\n"
                             "3: trip, 4: repeaters\n"
                             "5: satellites"
#endif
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

static int openPage(const char *title)
{
    if (page == NULL)
        page = malloc(sizeof(struct helpPage));
    if (page == NULL)
        return -ENOMEM;

    // The page that was open may be read aloud
    vp_flush();
    memset(page, 0, sizeof(struct helpPage));
    snprintf(page->speech, HELP_TITLE_SIZE - 1, "%s", title);
    page->text = page->speech + strlen(page->speech);
    *page->text++ = '\n';
    return 0;
}

static void readPage(void)
{
#ifdef CONFIG_VOICE_WORDS
    vp_flush();
    vp_readText(page->speech);
#endif
}

/*
 * Lay the text out, and read it aloud at the voice levels that read
 * screens by themselves.
 */
static void showPage(void)
{
    const uint16_t width = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;

    page->count = text_wrap(page->text, width, charWidth, page->lines,
                            HELP_LINES_MAX);
    if (page->count > HELP_LINES_MAX)
        page->count = HELP_LINES_MAX;

    if (state.settings.vpLevel >= vpMedium)
        readPage();
}

#ifdef CONFIG_SETTINGS_FILE
/*
 * The help of a setting: its text, then its choices one per line.
 */
static void settingText(const uint16_t id)
{
    size_t len = settings_help(id, HELP_TEXT, NULL, 0);

    if (len > 0)
        settings_help(id, HELP_TEXT, page->text, HELP_TEXT_SIZE);
    if (settings_help(id, HELP_CHOICES, NULL, 0) == 0)
        return;

    // The longest help is HELP_SIZE: it all fits
    len += (size_t)snprintf(page->text + len, HELP_TEXT_SIZE - len, "\n\n%s:\n",
                            currentLanguage->choices);
    settings_help(id, HELP_CHOICES, page->text + len, HELP_TEXT_SIZE - len);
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
    if (page != NULL)
        vp_flush();

    free(page);
    page = NULL;
}

int _ui_helpShowSetting(const char *menu, const char *label)
{
    const int ret = openPage(label);
    if (ret < 0)
        return ret;

    snprintf(page->text, HELP_TEXT_SIZE, "%s", currentLanguage->noHelp);
#ifdef CONFIG_SETTINGS_FILE
    const int id = settings_helpFind(menu, label);
    if (id >= 0)
        settingText((uint16_t)id);
#else
    (void)menu;
#endif
    showPage();
    return 0;
}

int _ui_helpShowText(const char *title, const char *text)
{
    const int ret = openPage(title);
    if (ret < 0)
        return ret;

    snprintf(page->text, HELP_TEXT_SIZE, "%s", text);
    showPage();
    return 0;
}

const char *_ui_helpText(void)
{
    return (page != NULL) ? page->speech : NULL;
}

int _ui_helpShowKeys(void)
{
    const int ret = openPage(currentLanguage->keyMap);
    if (ret < 0)
        return ret;

    snprintf(page->text, HELP_TEXT_SIZE, "%s", keyMap);
    showPage();
    return 0;
}

void _ui_helpKey(const kbd_msg_t msg)
{
    const size_t shown = visibleLines();
    const size_t last = (page->count > shown) ? (page->count - shown) : 0;

    if (msg.keys & KEY_ESC) {
        _ui_helpClose();
    } else if ((msg.keys & KEY_F1) && !msg.long_press) {
        if (vp_isPlaying())
            vp_flush();
        else
            readPage();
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
              theme_color(THEME_TEXT), "%.*s",
              (int)(page->text - page->speech - 1), page->speech);

    for (size_t i = page->top; (i < page->count) && (i < (page->top + shown));
         i++) {
        const struct textLine *line = &page->lines[i];
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), "%.*s", (int)line->len, line->start);
        pos.y += layout.menu_h;
    }
}
