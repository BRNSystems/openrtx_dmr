/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/http_rows.h"
#include "core/net_board.h"
#include "core/net_talk.h"
#include "core/state.h"
#include "protocols/data/sms_history.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DECIMAL 10
#define AIR_LINES 8    ///< Lines of the chat in an answer by radio.
#define WHO_SIZE 176   ///< For netTalk_who().
#define NUMBER_SIZE 12 ///< Of a number in a form.

/// Rows of the chat page before the lines.
enum chatRow {
    CHAT_WHO = 0,
    CHAT_FORM,
    CHAT_AGAIN,
    CHAT_LINES,
};

/*
 * The name in the query, if it can be one: then who asks is there.
 */
static bool visit(const struct httpPage *page, char *name)
{
    return (httpRow_query(page, "a", name, NET_ROOM_NAME) > 0)
        && netTalk_visit(name, page->now);
}

/*
 * How to write, for who has a name, or how to get one.
 */
static void putChatForm(const struct httpPage *page, struct httpText *t)
{
    char name[NET_ROOM_NAME];

    if (page->writes == false) {
        http_put(t, "<p>Reading only.");
        return;
    }
    if (visit(page, name) == false) {
        http_put(t, "<form><input name=\"a\" maxlength=\"16\" "
                    "placeholder=\"Name\"> <button>Enter</button></form>"
                    "<p>Letters and digits, a name nobody uses.");
        return;
    }

    // Letters and digits: they need no escaping
    http_printf(t,
                "<form method=\"post\" action=\"/radio/chat?a=%s\">"
                "<input type=\"hidden\" name=\"t\" value=\"%s\">%s: "
                "<input id=\"x\" name=\"x\" maxlength=\"%d\" "
                "autocomplete=\"off\"> <button>Send</button></form>",
                name, page->token, name, NET_TALK_LINE - 1);
}

bool httpGuests_chatRow(struct httpPage *page, const uint32_t index,
                        struct httpText *t)
{
    const struct netRoom *room;
    char who[WHO_SIZE];

    if (netTalk_getRoom(&room) == false) {
        if (index == 0)
            http_put(t, "<p>The room is closed: no memory now.");
        return false;
    }

    switch (index) {
        case CHAT_WHO:
            // number: the newest line of this page
            page->number = room->newest;
            visit(page, who);
            netTalk_who(who, sizeof(who), page->now);
            http_printf(t, "<p id=\"w\" data-n=\"%lu\">Here: %s",
                        (unsigned long)page->number, who);
            return true;
        case CHAT_FORM:
            putChatForm(page, t);
            return true;
        case CHAT_AGAIN:
            http_put(t, "<p><a href=\"\">Again</a><div id=\"l\">");
            return true;
        default:
            break;
    }

    const uint32_t back = index - CHAT_LINES;
    const char *line = (back < page->number) ?
                           netRoom_line(room, page->number - back) :
                           NULL;
    if ((line == NULL) || (page->air && (back >= AIR_LINES)))
        return false;

    http_put(t, "<p>");
    http_putEscaped(t, line);
    return true;
}

/*
 * The first line that is wanted: after the one the query has.
 */
static uint32_t firstLine(const struct httpPage *page,
                          const struct netRoom *room)
{
    char number[NUMBER_SIZE];

    httpRow_query(page, "n", number, sizeof(number));
    const uint32_t known = strtoul(number, NULL, DECIMAL);
    const uint32_t oldest = room->newest - room->count + 1;
    uint32_t first = ((known < oldest) || (known > room->newest)) ? oldest :
                                                                    (known + 1);

    if (page->air && ((first + AIR_LINES) <= room->newest))
        first = room->newest - AIR_LINES + 1;
    return first;
}

bool httpGuests_linesRow(struct httpPage *page, const uint32_t index,
                         struct httpText *t)
{
    const struct netRoom *room;
    char who[WHO_SIZE];

    if (netTalk_getRoom(&room) == false)
        return false;

    if (index == 0) {
        // cursor: the next line, number: the last one of this answer
        page->cursor = firstLine(page, room);
        page->number = room->newest;
        visit(page, who);
        netTalk_who(who, sizeof(who), page->now);
        http_printf(t, "%lu %s\n", (unsigned long)page->number, who);
        return true;
    }

    if (page->cursor > page->number)
        return false;
    // Lines can go meanwhile
    const char *line = netRoom_line(room, page->cursor++);
    if (line != NULL) {
        http_put(t, line);
        http_put(t, "\n");
    }
    return true;
}

int httpGuests_postLine(const struct httpPage *page, const char *form,
                        const size_t len)
{
    char name[NET_ROOM_NAME];
    char text[NET_TALK_LINE];

    if ((httpRow_query(page, "a", name, sizeof(name)) < 0)
        || (http_formValue(form, len, "x", text, sizeof(text)) < 0))
        return -EINVAL;

    return netTalk_write(name, text, page->owner == false, page->now);
}

/*
 * Message board
 */

static void putNote(const struct httpPage *page, const struct netNote *note,
                    struct httpText *t)
{
    http_put(t, "<p><b>");
    http_putEscaped(t, note->name);
    http_put(t, "</b> ");
    httpRow_minutes(t, note->minutes);
    if (note->flags & NET_NOTE_OWNER)
        http_put(t, " <i>owner</i>");
    http_put(t, "<br>");
    http_putEscaped(t, note->text);

    if (page->owner && page->writes) {
        httpRow_form(page, t);
        http_printf(t,
                    "<input type=\"hidden\" name=\"d\" value=\"%lu\">"
                    "<button>Delete</button></form>",
                    (unsigned long)note->number);
    }
}

bool httpGuests_boardRow(struct httpPage *page, const uint32_t index,
                         struct httpText *t)
{
    struct netNote note;

    if (index == 0) {
        if (page->writes == false) {
            http_put(t, "<p>Reading only.");
            return true;
        }
        httpRow_form(page, t);
        if (!page->owner && (state.settings.netPassword[0] != '\0'))
            http_put(t, "<a href=\"?l=1\">Log in</a> ");
        http_put(t, "<input name=\"name\" maxlength=\"16\" "
                    "placeholder=\"Name\"> <input name=\"text\" "
                    "maxlength=\"100\" size=\"50\" "
                    "placeholder=\"Text\"> <button>Write</button></form>");
        return true;
    }

    // cursor: the newest note of this page and those after it
    if (page->cursor == 0)
        page->cursor = netBoard_newest() + 1;
    if ((page->cursor <= index) || (index > NET_BOARD_NOTES)
        || (netBoard_read(page->cursor - index, &note) < 0))
        return false;

    // Not the deleted ones
    if (note.text[0] != '\0')
        putNote(page, &note, t);
    return true;
}

int httpGuests_postNote(const struct httpPage *page, const char *form,
                        const size_t len)
{
    const datetime_t clock = state.time;
    char number[NUMBER_SIZE];
    struct netNote note;

    if (http_formValue(form, len, "d", number, sizeof(number)) > 0)
        return page->owner ? netBoard_delete(strtoul(number, NULL, DECIMAL)) :
                             -EACCES;

    memset(&note, 0x00, sizeof(note));
    const int name = http_formValue(form, len, "name", note.name,
                                    sizeof(note.name));
    const int text = http_formValue(form, len, "text", note.text,
                                    sizeof(note.text));
    if ((name == -EINVAL) || (text < 0))
        return -EINVAL;

    http_clean(note.name, sizeof(note.name) - 1);
    http_clean(note.text, sizeof(note.text) - 1);
    note.flags = page->owner ? NET_NOTE_OWNER : 0;
    note.minutes = sms_history_minutes(2000 + clock.year, clock.month,
                                       clock.date, clock.hour, clock.minute);
    return netBoard_add(&note, page->now);
}
