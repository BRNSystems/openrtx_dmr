/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_NET_CLIENTS

#include "core/browser.h"
#include "core/http_client.h"
#include "core/net_services.h"
#include "core/text_wrap.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"
#include "ui/ui_netclient.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KEY_STAR_INDEX 10 ///< input_getPressedChar() of '*'.
#define KEY_HASH_INDEX 11
#define ROW_WAY 0
#define ROW_ADDRESS 1
#define ROW_MARKS 2                   ///< First bookmark.
#define LINES (NET_TEXT_ROWS_MAX + 1) ///< Wrapped at once.
#define SEGMENT_SIZE 48               ///< Text printed at once.
#define FIELD_CHARS 6                 ///< Dots of a field, html_text.c.
#define NO_MARK UINT16_MAX

/**
 * What is typed.
 */
enum typing { TYPE_ADDRESS = 0, TYPE_FIELD, TYPE_USER, TYPE_PASSWORD };

/**
 * The screen, on the heap while it is open.
 */
struct browserUi {
    const char *note; ///< Something to say, before that of the page.
    uint16_t top;     ///< Offset of the first line shown.
    uint16_t bottom;  ///< Offset behind the last one, once it is drawn.
    uint16_t mark;    ///< Offset of the item chosen, NO_MARK for none.
    uint8_t row;      ///< Chosen in the start list.
    uint8_t marks;    ///< Bookmarks.
    uint8_t typing;   ///< enum typing.
    uint8_t item;     ///< Field typed in.
    bool started;     ///< The start list was left for a page.
    bool wasLoading;
    char user[HTTP_LOGIN_SIZE];
    char names[BOOKMARKS_MAX][BOOKMARK_NAME_SIZE];
};

static struct browserUi *bu;

static void readMarks(void)
{
    char url[URL_SIZE];

    bu->marks = 0;
    while ((bu->marks < BOOKMARKS_MAX)
           && bookmarks_get(bu->marks, url, bu->names[bu->marks]))
        bu->marks++;
}

int _ui_browserEnter(void)
{
    bu = (struct browserUi *)calloc(1, sizeof(*bu));
    if (bu == NULL)
        return -ENOMEM;

    bu->mark = NO_MARK;
    bu->row = ROW_ADDRESS;
    readMarks();
    return 0;
}

static void closePage(void)
{
    if (bu->started) {
        browser_close();
        _ui_netWayStop();
    }
    bu->started = false;
}

void _ui_browserExit(void)
{
    if (bu == NULL)
        return;

    closePage();
    _ui_netLineClose();
    memset(bu, 0x00, sizeof(*bu));
    free(bu);
    bu = NULL;
}

/*
 * The page
 */

/*
 * The lines from an offset on; how many there are up to the end of the text.
 */
static size_t wrap(const char *text, const uint16_t from,
                   struct textLine *lines)
{
    return text_wrap(text + from, _ui_lineWidth(), _ui_netCharWidth, lines,
                     LINES);
}

/*
 * Where the line before one starts: lines are counted from the start of
 * their paragraph.
 */
static uint16_t lineBefore(const char *text, const uint16_t from)
{
    struct textLine lines[LINES];

    if (from == 0)
        return 0;

    uint16_t at = from - 1;
    while ((at > 0) && (text[at - 1] != '\n'))
        at--;
    for (;;) {
        const uint16_t first = at;
        const size_t count = wrap(text, first, lines);
        for (size_t i = 0; (i < count) && (i < LINES); i++) {
            const uint16_t start = lines[i].start - text;
            if (start >= from)
                return at;
            at = start;
        }
        if ((count <= LINES) || (at == first))
            return at;
    }
}

/*
 * Where the text on the screen ends.
 */
static uint16_t pageEnd(const struct htmlText *page)
{
    struct textLine lines[LINES];
    const uint8_t rows = _ui_netTextRows();

    if (wrap(page->text, bu->top, lines) <= rows)
        return page->len;

    return lines[rows].start - page->text;
}

static void scrollDown(const struct htmlText *page)
{
    struct textLine lines[LINES];
    const uint8_t rows = _ui_netTextRows();
    const size_t count = wrap(page->text, bu->top, lines);
    size_t step = rows / 2;

    if (count <= rows)
        return;
    if (step > (count - rows))
        step = count - rows;
    bu->top = lines[step].start - page->text;
}

static bool isItem(const struct htmlText *page, const char ch)
{
    return ((uint8_t)ch >= HTML_ITEM)
        && (((uint8_t)ch - HTML_ITEM) < page->itemCount);
}

/*
 * The item of a mark, HTML_NO_ITEM without one.
 */
static uint8_t itemAt(const struct htmlText *page, const uint16_t mark)
{
    return (mark == NO_MARK) ? HTML_NO_ITEM :
                               ((uint8_t)page->text[mark] - HTML_ITEM);
}

/*
 * Choose the next item on the screen, or show more of the page.
 */
static void moveDown(const struct htmlText *page)
{
    const char *text = page->text;
    const uint16_t end = pageEnd(page);
    uint16_t at = ((bu->mark == NO_MARK) || (bu->mark < bu->top)) ?
                      bu->top :
                      (bu->mark + 1);

    for (; at < end; at++) {
        if (isItem(page, text[at])) {
            bu->mark = at;
            return;
        }
    }
    scrollDown(page);
    if ((bu->mark != NO_MARK) && (bu->mark < bu->top))
        bu->mark = NO_MARK;
}

static void moveUp(const struct htmlText *page)
{
    const char *text = page->text;
    uint16_t at = (bu->mark == NO_MARK) ? pageEnd(page) : bu->mark;

    while (at > bu->top) {
        at--;
        if (isItem(page, text[at])) {
            bu->mark = at;
            return;
        }
    }
    for (uint8_t i = 0; i < (_ui_netTextRows() / 2); i++)
        bu->top = lineBefore(text, bu->top);
    if ((bu->mark != NO_MARK) && (bu->mark >= pageEnd(page)))
        bu->mark = NO_MARK;
}

static void openAddress(const char *address)
{
    uint8_t link;

    if (bu->started == false) {
        bu->note = _ui_netWayStart(&link);
        if (bu->note != NULL)
            return;
        if (browser_open(link) != 0) {
            _ui_netWayStop();
            bu->note = "No memory";
            return;
        }
        bu->started = true;
    }
    browser_go(address);
}

static void openMark(const uint8_t index)
{
    char url[URL_SIZE];
    char name[BOOKMARK_NAME_SIZE];

    if (bookmarks_get(index, url, name))
        openAddress(url);
}

static void type(const uint8_t what, const char *text, const size_t size,
                 const bool digits)
{
    static const char *const titles[] = {
        [TYPE_ADDRESS] = "Address",
        [TYPE_FIELD] = "Field",
        [TYPE_USER] = "User",
        [TYPE_PASSWORD] = "Password",
    };

    bu->typing = what;
    if (_ui_netLineOpen(titles[what], text, size, digits) == false)
        bu->note = "No memory";
}

static void typed(const char *text)
{
    switch (bu->typing) {
        case TYPE_USER:
            sniprintf(bu->user, sizeof(bu->user), "%s", text);
            type(TYPE_PASSWORD, "", HTTP_LOGIN_SIZE, false);
            return;
        case TYPE_PASSWORD:
            browser_login(bu->user, text);
            break;
        case TYPE_FIELD: {
            char *field = browser_field(bu->item);
            if (field != NULL)
                sniprintf(field, HTML_FIELD_SIZE, "%s", text);
            break;
        }
        case TYPE_ADDRESS:
        default:
            openAddress(text);
            break;
    }
    _ui_netLineClose();
}

static void lineKey(const kbd_msg_t msg)
{
    const uint8_t result = _ui_netLineKey(msg);

    if (result == NET_LINE_DONE)
        typed(_ui_netLineText());
    else if (result == NET_LINE_LEFT)
        _ui_netLineClose();
}

static void choose(const struct htmlText *page)
{
    const uint8_t item = itemAt(page, bu->mark);

    if (item == HTML_NO_ITEM)
        return;
    bu->item = item;
    const char *field = browser_field(item);
    if (field != NULL)
        type(TYPE_FIELD, field, HTML_FIELD_SIZE, false);
    else
        browser_follow(item);
}

static void pageCharKey(const struct browserView *view, const uint8_t key)
{
    switch (key) {
        case 0:
            browser_again(true);
            break;
        case 1:
            browser_again(false);
            break;
        case KEY_STAR_INDEX:
            type(TYPE_ADDRESS, "", URL_SIZE, false);
            break;
        case KEY_HASH_INDEX:
            if (view->url[0] == '\0')
                break;
            bu->note = (bookmarks_add(view->url, view->page->title) == 0) ?
                           "Bookmark added" :
                           "Not added";
            readMarks();
            break;
        default:
            break;
    }
}

static void pageKey(const kbd_msg_t msg)
{
    struct browserView view;

    browser_view(&view);
    if ((msg.keys & KEY_ESC) != 0) {
        if (msg.long_press
            || (!view.canGoBack && (view.state != BROWSER_LOADING)))
            closePage();
        else if (view.state == BROWSER_LOADING)
            browser_stop();
        else
            browser_back();
        return;
    }
    if (msg.long_press || (view.state == BROWSER_LOADING))
        return;

    if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0)
        moveDown(view.page);
    else if ((msg.keys & (KEY_UP | KNOB_LEFT)) != 0)
        moveUp(view.page);
    else if (((msg.keys & KEY_ENTER) != 0) && (view.state == BROWSER_LOGIN))
        type(TYPE_USER, "radio", HTTP_LOGIN_SIZE, false);
    else if ((msg.keys & KEY_ENTER) != 0)
        choose(view.page);
    else if (input_isCharPressed(msg))
        pageCharKey(&view, input_getPressedChar(msg));
}

static bool startKey(const kbd_msg_t msg)
{
    const uint8_t rows = ROW_MARKS + bu->marks;

    if ((msg.keys & KEY_ESC) != 0)
        return false;
    if (msg.long_press)
        return true;

    if ((msg.keys & (KEY_UP | KNOB_LEFT)) != 0) {
        bu->row = (bu->row + rows - 1) % rows;
    } else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0) {
        bu->row = (bu->row + 1) % rows;
    } else if ((msg.keys & KEY_ENTER) != 0) {
        if (bu->row == ROW_WAY)
            _ui_netWayStep();
        else if (bu->row == ROW_ADDRESS)
            type(TYPE_ADDRESS, "", URL_SIZE, true);
        else
            openMark(bu->row - ROW_MARKS);
    } else if (input_isCharPressed(msg) && (bu->row >= ROW_MARKS)
               && (input_getPressedChar(msg) == KEY_STAR_INDEX)) {
        bookmarks_remove(bu->row - ROW_MARKS);
        readMarks();
        bu->row = ROW_ADDRESS;
    }

    return true;
}

bool _ui_browserKey(const kbd_msg_t msg)
{
    bu->note = NULL;
    if (_ui_netLineIsOpen())
        lineKey(msg);
    else if (bu->started)
        pageKey(msg);
    else
        return startKey(msg);

    return true;
}

bool _ui_browserTick(void)
{
    struct browserView view;

    if ((bu == NULL) || !bu->started)
        return false;

    const bool changed = browser_poll((uint32_t)getTick());
    browser_view(&view);
    const bool loading = (view.state == BROWSER_LOADING);
    if (loading && !bu->wasLoading) {
        bu->top = 0;
        bu->mark = NO_MARK;
    }
    bu->wasLoading = loading;
    return changed;
}

/*
 * Drawing
 */

static void drawStart(void)
{
    const uint8_t count = ROW_MARKS + bu->marks;
    const uint8_t rows = _ui_menuRows();
    const uint8_t first = (bu->row < rows) ? 0 : (bu->row - rows + 1);
    point_t pos = layout.line1_pos;

    _ui_printFitted(
        layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
        theme_color((bu->note != NULL) ? THEME_WARNING : THEME_TEXT),
        _ui_lineWidth(), "%s", (bu->note != NULL) ? bu->note : "Web pages");
    for (uint8_t i = first; (i < count) && (i < (first + rows)); i++) {
        const char *name = (i == ROW_WAY)     ? "Network" :
                           (i == ROW_ADDRESS) ? "Address..." :
                                                bu->names[i - ROW_MARKS];
        _ui_toolsRow(pos, i == bu->row, name,
                     (i == ROW_WAY) ? _ui_netWayName() : "");
        pos.y += layout.menu_h;
    }
}

/**
 * A line being printed in pieces of one colour.
 */
struct pen {
    const struct htmlText *page;
    point_t pos;
    uint8_t item; ///< Item the text belongs to, HTML_NO_ITEM for none.
    bool chosen;
    bool heading;
    size_t len;
    char text[SEGMENT_SIZE];
};

static void printPiece(struct pen *pen)
{
    uint8_t role = pen->heading ? THEME_GOOD : THEME_TEXT;

    if (pen->len == 0)
        return;
    pen->text[pen->len] = '\0';
    pen->len = 0;
    const uint16_t width = gfx_getTextWidth(layout.message_font, pen->text);
    if (pen->item != HTML_NO_ITEM)
        role = THEME_ACCENT;
    if (pen->chosen) {
        const int16_t height = gfx_getFontHeight(layout.message_font) + 2;
        const point_t rect = { pen->pos.x, (int16_t)(pen->pos.y - height + 3) };
        gfx_drawRect(rect, width, height, theme_color(THEME_HIGHLIGHT), true);
        role = THEME_BACKGROUND;
    }
    gfx_print(pen->pos, layout.message_font, TEXT_ALIGN_LEFT, theme_color(role),
              "%s", pen->text);
    pen->pos.x += width;
}

/*
 * What is typed in a field, in the place of its dots.
 */
static char fieldChar(const struct pen *pen, const char *at)
{
    const struct htmlItem *item = &pen->page->items[pen->item];
    size_t index = 0;

    if ((item->kind != HTML_FIELD) || (*at != '.'))
        return *at;
    while ((index < FIELD_CHARS) && (at[-1 - (int)index] == '.'))
        index++;
    const char *typed = pen->page->typed[item->field];
    if (index >= strlen(typed))
        return '.';
    return ((typed[index] < ' ') || (typed[index] > '~')) ? '?' : typed[index];
}

static void printLine(struct pen *pen, const struct textLine *line)
{
    const char *text = pen->page->text;

    for (size_t i = 0; i < line->len; i++) {
        const char *at = line->start + i;
        if (isItem(pen->page, *at) || (*at == HTML_ITEM_END)
            || (*at == HTML_HEADING)) {
            printPiece(pen);
            pen->heading |= (*at == HTML_HEADING);
            if (*at == HTML_HEADING)
                continue;
            pen->item = isItem(pen->page, *at) ? ((uint8_t)*at - HTML_ITEM) :
                                                 HTML_NO_ITEM;
            pen->chosen = ((at - text) == bu->mark);
            continue;
        }
        if (pen->len == (SEGMENT_SIZE - 1))
            printPiece(pen);
        pen->text[pen->len++] = (pen->item != HTML_NO_ITEM) ?
                                    fieldChar(pen, at) :
                                    *at;
    }
    printPiece(pen);
    if (line->start[line->len] == '\n')
        pen->heading = false;
}

/*
 * Whether a line is in an item or a heading that began above.
 */
static void findStart(struct pen *pen, const uint16_t from)
{
    const char *text = pen->page->text;

    for (uint16_t at = from; at > 0; at--) {
        const char ch = text[at - 1];
        if (ch == HTML_ITEM_END)
            break;
        if (isItem(pen->page, ch)) {
            pen->item = (uint8_t)ch - HTML_ITEM;
            pen->chosen = ((at - 1) == bu->mark);
            break;
        }
    }
    for (uint16_t at = from; (at > 0) && (text[at - 1] != '\n'); at--)
        pen->heading |= (text[at - 1] == HTML_HEADING);
}

static void drawText(const struct htmlText *page)
{
    struct textLine lines[LINES];
    struct pen pen = { .page = page, .item = HTML_NO_ITEM };
    const uint8_t rows = _ui_netTextRows();
    const size_t count = wrap(page->text, bu->top, lines);

    findStart(&pen, bu->top);
    for (uint8_t i = 0; (i < count) && (i < rows); i++) {
        pen.pos = _ui_netTextPos(i);
        printLine(&pen, &lines[i]);
    }
}

/*
 * The bottom line: something to say, where the link chosen leads, or what
 * else there is.
 */
static void drawBottom(const struct browserView *view)
{
    const uint8_t item = itemAt(view->page, bu->mark);
    const char *text = (bu->note != NULL) ? bu->note : view->note;

    if ((text == NULL) && (item != HTML_NO_ITEM)) {
        const struct htmlItem *chosen = &view->page->items[item];
        text = (chosen->kind == HTML_LINK) ?
                   (view->page->store + chosen->name) :
               (chosen->kind == HTML_FIELD) ? "Enter: type" :
                                              "Enter: send";
    }
    if ((text == NULL) && (view->page->next != 0))
        text = "0: next part";
    if (text == NULL)
        text = view->url;

    if ((text == view->note) && (view->status >= 400))
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_WARNING), "%s %u", text, view->status);
    else
        _ui_printFitted(layout.bottom_pos, layout.bottom_font,
                        TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                        _ui_lineWidth(), "%s", text);
}

static void drawPage(void)
{
    struct browserView view;

    browser_view(&view);
    const char *title = (view.page->title[0] != '\0') ? view.page->title :
                                                        view.url;
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", title);

    if (view.state == BROWSER_LOGIN) {
        _ui_printFitted(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_TEXT), _ui_lineWidth(), "%s",
                        (view.note != NULL) ? view.note : "Needs a password");
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Enter: user, password");
        return;
    }
    if ((view.state == BROWSER_FAILED) || (view.state == BROWSER_EMPTY)) {
        const char *note = (bu->note != NULL) ? bu->note : view.note;
        _ui_printFitted(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_WARNING), _ui_lineWidth(), "%s",
                        (note != NULL) ? note : "");
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "1 again  * address");
        return;
    }

    drawText(view.page);
    if (view.state == BROWSER_LOADING)
        _ui_printFitted(layout.bottom_pos, layout.bottom_font,
                        TEXT_ALIGN_CENTER, theme_color(THEME_WARNING),
                        _ui_lineWidth(),
                        view.limited ? "Waits: TX time used up" :
                                       "Loading %lu B, Esc stops",
                        (unsigned long)view.bytes);
    else
        drawBottom(&view);
}

void _ui_drawBrowser(void)
{
    if (_ui_netLineIsOpen())
        _ui_drawNetLine();
    else if (bu->started)
        drawPage();
    else
        drawStart();
}

#endif // CONFIG_NET_CLIENTS
