/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/html_text.h"
#include "core/http.h"
#include "core/utils.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define NAME_SIZE 12  ///< Longest tag name looked at, with the NUL.
#define VALUE_SIZE 160
#define ENTITY_MAX 10 ///< Longest entity read, without & and ;.
#define DECIMAL 10
#define HEX 16
#define CODE_MAX 0x10FFFF
#define FOLD_FIRST 0xC0
#define FOLD_LAST 0x17F

enum readerState {
    READ_TEXT = 0,
    READ_ENTITY,
    READ_OPEN,    ///< After "<".
    READ_TAG,     ///< Its name and attributes, in tag.
    READ_COMMENT, ///< Up to "-->".
    READ_SKIP,    ///< Up to the end tag of what tag names.
    READ_TITLE,
};

/**
 * Space before the next character, the larger one counts.
 */
enum gap { GAP_NONE = 0, GAP_SPACE, GAP_LINE, GAP_PARAGRAPH };

/**
 * What a tag does.
 */
enum tagKind {
    TAG_OTHER = 0,
    TAG_LINE,
    TAG_PARAGRAPH,
    TAG_SPACE,
    TAG_HEADING,
    TAG_BULLET,
    TAG_RULE,
    TAG_PRE,
    TAG_SKIP,
    TAG_TITLE,
    TAG_LINK,
    TAG_IMAGE,
    TAG_FRAME,
    TAG_FORM,
    TAG_INPUT,
    TAG_BUTTON,
    TAG_AREA,
    TAG_SELECT,
};

static const struct {
    char name[NAME_SIZE];
    uint8_t kind;
} tags[] = {
    { "br", TAG_LINE },
    { "div", TAG_LINE },
    { "tr", TAG_LINE },
    { "ul", TAG_LINE },
    { "ol", TAG_LINE },
    { "dt", TAG_LINE },
    { "dd", TAG_LINE },
    { "dl", TAG_LINE },
    { "option", TAG_LINE },
    { "address", TAG_LINE },
    { "header", TAG_LINE },
    { "footer", TAG_LINE },
    { "nav", TAG_LINE },
    { "main", TAG_LINE },
    { "section", TAG_LINE },
    { "article", TAG_LINE },
    { "fieldset", TAG_LINE },
    { "figcaption", TAG_LINE },
    { "p", TAG_PARAGRAPH },
    { "table", TAG_PARAGRAPH },
    { "blockquote", TAG_PARAGRAPH },
    { "td", TAG_SPACE },
    { "th", TAG_SPACE },
    { "h1", TAG_HEADING },
    { "h2", TAG_HEADING },
    { "h3", TAG_HEADING },
    { "h4", TAG_HEADING },
    { "h5", TAG_HEADING },
    { "h6", TAG_HEADING },
    { "li", TAG_BULLET },
    { "hr", TAG_RULE },
    { "pre", TAG_PRE },
    { "script", TAG_SKIP },
    { "style", TAG_SKIP },
    { "template", TAG_SKIP },
    { "svg", TAG_SKIP },
    { "title", TAG_TITLE },
    { "a", TAG_LINK },
    { "img", TAG_IMAGE },
    { "iframe", TAG_FRAME },
    { "frame", TAG_FRAME },
    { "form", TAG_FORM },
    { "input", TAG_INPUT },
    { "button", TAG_BUTTON },
    { "textarea", TAG_AREA },
    { "select", TAG_SELECT },
};

/*
 * Writing
 */

/*
 * The window is full: it ends at the last line, so that the next one starts
 * with a whole one.
 */
static void closeWindow(struct htmlText *h)
{
    static const char ends[] = { '\n', ' ' };
    size_t cut = h->len;

    for (size_t i = 0; (i < ARRAY_SIZE(ends)) && (cut == h->len); i++) {
        for (size_t k = h->len; k > (h->len / 2U); k--) {
            if (h->text[k - 1] == ends[i]) {
                cut = k;
                break;
            }
        }
    }

    h->len = cut;
    h->text[cut] = '\0';
    h->next = h->from + cut;
    h->full = true;
}

static void put(struct htmlText *h, const char ch)
{
    if (h->full)
        return;
    if (h->pos >= h->from) {
        if (h->len >= (HTML_TEXT_SIZE - 1)) {
            closeWindow(h);
            return;
        }
        h->text[h->len++] = ch;
        h->text[h->len] = '\0';
    }
    h->pos++;
}

static void widen(struct htmlText *h, const uint8_t gap)
{
    if (h->gap < gap)
        h->gap = gap;
}

/*
 * What has to come before a character that is seen.
 */
static void prepare(struct htmlText *h)
{
    static const char *const gaps[] = { "", " ", "\n", "\n\n" };

    for (const char *p = gaps[h->gap]; (h->pos > 0) && (*p != '\0'); p++)
        put(h, *p);
    h->gap = GAP_NONE;
    if (h->heading)
        put(h, HTML_HEADING);
    h->heading = false;
    if ((h->item != HTML_NO_ITEM) && !h->marked) {
        // The length is the same with one not kept: windows are found by it
        put(h, (h->item < HTML_ITEMS) ? (char)(HTML_ITEM + h->item) :
                                        HTML_ITEM_END);
        h->marked = true;
    }
}

static void putSeen(struct htmlText *h, const char *text)
{
    prepare(h);
    while (*text != '\0')
        put(h, *text++);
}

/*
 * A character of the text, with its spaces as HTML has them.
 */
static void putAscii(struct htmlText *h, const char ch)
{
    const char text[] = { ch, '\0' };

    if ((ch == '\n') && (h->plain || h->pre)) {
        if (h->pos > 0)
            put(h, '\n');
        h->gap = GAP_NONE;
        return;
    }
    if (((uint8_t)ch > ' ')
        || ((h->plain || h->pre) && ((ch == ' ') || (ch == '\t')))) {
        putSeen(h, (ch == '\t') ? " " : text);
        return;
    }
    if ((h->plain == false) && (ch != '\0'))
        widen(h, GAP_SPACE);
}

char htmlText_fold(const uint32_t code)
{
    // U+00C0 to U+017F without their accents
    static const char folded[] =
        "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"
        "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLl"
        "NnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";

    return ((code >= FOLD_FIRST) && (code <= FOLD_LAST)) ?
               folded[code - FOLD_FIRST] :
               '\0';
}

/*
 * A Unicode character: the display has ASCII only.
 */
static void putCode(struct htmlText *h, const uint32_t code)
{
    static const struct {
        uint16_t first;
        uint16_t last;
        const char *text;
    } others[] = {
        { 0x007F, 0x009F, "" },    { 0x00A0, 0x00A0, " " },
        { 0x00A9, 0x00A9, "(c)" }, { 0x00AB, 0x00AB, "\"" },
        { 0x00AD, 0x00AD, "" },    { 0x00B0, 0x00B0, " deg" },
        { 0x00B7, 0x00B7, "*" },   { 0x00BB, 0x00BB, "\"" },
        { 0x200B, 0x200F, "" },    { 0x2010, 0x2015, "-" },
        { 0x2018, 0x201B, "'" },   { 0x201C, 0x201F, "\"" },
        { 0x2022, 0x2022, "*" },   { 0x2026, 0x2026, "..." },
        { 0x20AC, 0x20AC, "EUR" }, { 0x2190, 0x2190, "<-" },
        { 0x2192, 0x2192, "->" },  { 0xFEFF, 0xFEFF, "" },
    };

    if (code < 0x7F) {
        putAscii(h, code);
        return;
    }
    const char letter = htmlText_fold(code);
    if (letter != '\0') {
        putAscii(h, letter);
        return;
    }
    for (size_t i = 0; i < ARRAY_SIZE(others); i++) {
        if ((code >= others[i].first) && (code <= others[i].last)) {
            if (others[i].text[0] != '\0')
                putSeen(h, others[i].text);
            return;
        }
    }
    putSeen(h, "?");
}

/*
 * A byte of the text, UTF-8 (RFC 3629). What is none is taken as Latin-1.
 */
static void putByte(struct htmlText *h, const uint8_t byte)
{
    if (h->more > 0) {
        if ((byte & 0xC0) == 0x80) {
            h->code = (h->code << 6) | (byte & 0x3F);
            h->more--;
            if (h->more == 0)
                putCode(h, h->code);
            return;
        }
        h->more = 0;
    }

    if ((byte >= 0xC2) && (byte < 0xF5)) {
        h->more = (byte < 0xE0) ? 1 : ((byte < 0xF0) ? 2 : 3);
        h->code = byte & (0x3F >> h->more);
    } else {
        putCode(h, byte);
    }
}

static void putBytes(struct htmlText *h, const char *text)
{
    while (*text != '\0')
        putByte(h, *text++);
}

/*
 * Entities
 */

/*
 * The character of an entity, 0 if it is not known.
 */
static uint32_t entityCode(const char *name)
{
    static const struct {
        char name[7];
        uint16_t code;
    } names[] = {
        { "amp", '&' },      { "lt", '<' },        { "gt", '>' },
        { "quot", '"' },     { "apos", '\'' },     { "nbsp", 0xA0 },
        { "copy", 0xA9 },    { "laquo", 0xAB },    { "raquo", 0xBB },
        { "shy", 0xAD },     { "deg", 0xB0 },      { "middot", 0xB7 },
        { "ndash", 0x2013 }, { "mdash", 0x2014 },  { "lsquo", 0x2018 },
        { "rsquo", 0x2019 }, { "ldquo", 0x201C },  { "rdquo", 0x201D },
        { "bull", 0x2022 },  { "hellip", 0x2026 }, { "euro", 0x20AC },
        { "larr", 0x2190 },  { "rarr", 0x2192 },
    };
    char *end;

    if (name[0] == '#') {
        const bool hex = (name[1] == 'x') || (name[1] == 'X');
        const char *digits = name + (hex ? 2 : 1);
        if (strspn(digits, "0123456789abcdefABCDEF") == 0)
            return 0;
        const unsigned long code = strtoul(digits, &end, hex ? HEX : DECIMAL);
        return ((*end == '\0') && (code <= CODE_MAX)) ? code : 0;
    }
    for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
        if (strcmp(name, names[i].name) == 0)
            return names[i].code;
    }

    return 0;
}

/*
 * The text of an attribute, with its entities: only those of one byte, as an
 * address or a value has no use for the rest.
 */
static void decodeText(char *text)
{
    char *out = text;

    while (*text != '\0') {
        const size_t len = (*text == '&') ? strcspn(text, ";") : 0;
        if ((len > 1) && (len <= (ENTITY_MAX + 1)) && (text[len] == ';')) {
            char name[ENTITY_MAX + 1];
            memcpy(name, text + 1, len - 1);
            name[len - 1] = '\0';
            const uint32_t code = entityCode(name);
            if ((code != 0) && (code < 0x80)) {
                *out++ = code;
                text += len + 1;
                continue;
            }
        }
        *out++ = *text++;
    }
    *out = '\0';
}

/*
 * Tags
 */

static bool isSpace(const char ch)
{
    return (ch != '\0') && (strchr(" \t\r\n\f/", ch) != NULL);
}

/*
 * An attribute of the tag in h->tag.
 *
 * @return false if it has none of this name; one without value is "".
 */
static bool getAttribute(const struct htmlText *h, const char *name, char *out,
                         const size_t size)
{
    const char *p = h->tag + strcspn(h->tag, " \t\r\n\f/");

    out[0] = '\0';
    while (*p != '\0') {
        while (isSpace(*p))
            p++;
        const char *start = p;
        while ((*p != '\0') && (*p != '=') && !isSpace(*p))
            p++;
        const size_t len = p - start;
        const bool found = (len == strlen(name))
                        && (strncasecmp(start, name, len) == 0);
        while (isSpace(*p))
            p++;
        if (*p != '=') {
            if (found)
                return true;
            continue;
        }

        p++;
        while (isSpace(*p) && (*p != '/'))
            p++;
        const char quote = ((*p == '"') || (*p == '\'')) ? *p++ : '\0';
        const char stop[] = { quote, '\0' };
        const size_t value = strcspn(p, (quote != '\0') ? stop : " \t\r\n\f");
        if (found) {
            const size_t part = (value < size) ? value : (size - 1);
            memcpy(out, p, part);
            out[part] = '\0';
            decodeText(out);
            return true;
        }
        p += value;
        if ((quote != '\0') && (*p == quote))
            p++;
    }

    return false;
}

/*
 * Keep a text for an item, 0 if there is no place.
 */
static uint16_t store(struct htmlText *h, const char *text)
{
    const size_t len = strlen(text) + 1;

    if (len == 1)
        return 0;
    if (len > (size_t)(HTML_STORE_SIZE - h->stored)) {
        h->lost = true;
        return 0;
    }

    const uint16_t at = h->stored;
    memcpy(h->store + at, text, len);
    h->stored += len;
    return at;
}

/*
 * Forget the forms and the items: what is before the window is not used.
 */
static void forget(struct htmlText *h)
{
    h->stored = 1;
    h->itemCount = 0;
    h->formCount = 0;
    h->fieldCount = 0;
    h->form = HTML_FORMS;
}

static bool inWindow(const struct htmlText *h)
{
    return h->pos >= h->from;
}

/*
 * There is no place for something: the next window has it, unless this one is
 * empty still.
 */
static void leaveOut(struct htmlText *h)
{
    if (inWindow(h) && (h->len > 0))
        closeWindow(h);
    h->lost = true;
}

/*
 * An item for a tag, HTML_ITEMS if there is no place. Before the window only
 * those of a form are kept: its button may be inside.
 */
static uint8_t addItem(struct htmlText *h, const uint8_t kind, const char *name,
                       const char *value)
{
    if (!inWindow(h) && (h->form == HTML_FORMS))
        return HTML_ITEMS;
    if (h->itemCount == HTML_ITEMS) {
        leaveOut(h);
        return HTML_ITEMS;
    }

    const uint8_t index = h->itemCount++;
    struct htmlItem *item = &h->items[index];
    item->kind = kind;
    item->form = h->form;
    item->name = store(h, name);
    item->value = store(h, value);
    return index;
}

static void startItem(struct htmlText *h, const uint8_t item)
{
    h->item = item;
    h->marked = false;
}

static void endItem(struct htmlText *h, const char *unnamed)
{
    if (h->item == HTML_NO_ITEM)
        return;
    // Nothing seen, as with an icon: but it can be chosen
    if (h->marked == false)
        putSeen(h, unnamed);
    put(h, HTML_ITEM_END);
    h->item = HTML_NO_ITEM;
}

static void showItem(struct htmlText *h, const uint8_t item, const char *text)
{
    startItem(h, item);
    putSeen(h, "[");
    putBytes(h, text);
    putSeen(h, "]");
    endItem(h, "");
}

static void openLink(struct htmlText *h, const char *attribute)
{
    char target[VALUE_SIZE + 1];

    endItem(h, "[link]");
    if (getAttribute(h, attribute, target, sizeof(target)) == false)
        return;
    // Cut it would go elsewhere
    if (strlen(target) >= VALUE_SIZE) {
        h->lost = true;
        return;
    }
    startItem(h, addItem(h, HTML_LINK, target, ""));
}

static void openForm(struct htmlText *h)
{
    char text[VALUE_SIZE];

    if (inWindow(h) == false)
        forget(h);
    if (h->formCount == HTML_FORMS) {
        h->form = HTML_FORMS;
        h->lost = true;
        return;
    }

    struct htmlForm *form = &h->forms[h->formCount];
    h->form = h->formCount++;
    memset(form, 0x00, sizeof(*form));
    getAttribute(h, "method", text, sizeof(text));
    form->post = (strcasecmp(text, "post") == 0);
    getAttribute(h, "enctype", text, sizeof(text));
    form->other = (strncasecmp(text, "multipart", 9) == 0);
    getAttribute(h, "action", text, sizeof(text));
    form->action = store(h, text);
}

static void closeForm(struct htmlText *h)
{
    if (inWindow(h) == false)
        forget(h);
    h->form = HTML_FORMS;
}

static void addField(struct htmlText *h, const char *name, const char *value)
{
    static const char shown[] = "......";
    uint8_t item = HTML_ITEMS;

    if (h->fieldCount < HTML_FIELDS)
        item = addItem(h, HTML_FIELD, name, "");
    else
        leaveOut(h);
    if (item == HTML_ITEMS) {
        if (h->form < HTML_FORMS)
            h->forms[h->form].other = true;
        showItem(h, item, shown);
        return;
    }

    const size_t len = strlen(value);
    char *typed = h->typed[h->fieldCount];
    h->items[item].field = h->fieldCount++;
    typed[0] = '\0';
    // Not a part of it: that would be sent
    if (len < HTML_FIELD_SIZE)
        memcpy(typed, value, len + 1);
    showItem(h, item, shown);
}

static void openInput(struct htmlText *h)
{
    static const char *const typed[] = { "",         "text", "search", "number",
                                         "password", "url",  "email",  "tel" };
    char type[NAME_SIZE];
    char name[HTML_FIELD_SIZE];
    char value[VALUE_SIZE];

    getAttribute(h, "type", type, sizeof(type));
    getAttribute(h, "name", name, sizeof(name));
    getAttribute(h, "value", value, sizeof(value));

    for (size_t i = 0; i < ARRAY_SIZE(typed); i++) {
        if (strcasecmp(type, typed[i]) == 0) {
            addField(h, name, value);
            return;
        }
    }
    if (strcasecmp(type, "hidden") == 0) {
        addItem(h, HTML_HIDDEN, name, value);
    } else if (strcasecmp(type, "submit") == 0) {
        const char *shown = (value[0] != '\0') ? value : "Send";
        showItem(h, addItem(h, HTML_BUTTON, name, value), shown);
    } else if ((strcasecmp(type, "checkbox") == 0)
               || (strcasecmp(type, "radio") == 0)) {
        // As the page set it
        char checked[2];
        const bool on = getAttribute(h, "checked", checked, sizeof(checked));
        if (on)
            addItem(h, HTML_HIDDEN, name, (value[0] != '\0') ? value : "on");
        putSeen(h, on ? "(x)" : "( )");
    } else if ((h->form < HTML_FORMS) && (strcasecmp(type, "file") == 0)) {
        h->forms[h->form].other = true;
    }
}

static void openButton(struct htmlText *h)
{
    char name[HTML_FIELD_SIZE];
    char value[VALUE_SIZE];

    getAttribute(h, "name", name, sizeof(name));
    getAttribute(h, "value", value, sizeof(value));
    startItem(h, addItem(h, HTML_BUTTON, name, value));
    putSeen(h, "[");
}

static uint8_t kindOf(const char *name)
{
    for (size_t i = 0; i < ARRAY_SIZE(tags); i++) {
        if (strcasecmp(name, tags[i].name) == 0)
            return tags[i].kind;
    }

    return TAG_OTHER;
}

/*
 * What a tag and its end tag have in common: the space around it.
 */
static void leaveSpace(struct htmlText *h, const uint8_t kind)
{
    switch (kind) {
        case TAG_LINE:
        case TAG_BULLET:
        case TAG_RULE:
        case TAG_FORM:
            widen(h, GAP_LINE);
            break;
        case TAG_PARAGRAPH:
        case TAG_HEADING:
        case TAG_PRE:
            widen(h, GAP_PARAGRAPH);
            break;
        case TAG_SPACE:
            widen(h, GAP_SPACE);
            break;
        default:
            break;
    }
}

static void openTag(struct htmlText *h, const uint8_t kind)
{
    char text[VALUE_SIZE];

    leaveSpace(h, kind);
    switch (kind) {
        case TAG_HEADING:
            h->heading = true;
            break;
        case TAG_BULLET:
            putSeen(h, "- ");
            break;
        case TAG_RULE:
            putSeen(h, "----");
            widen(h, GAP_LINE);
            break;
        case TAG_PRE:
            h->pre = true;
            break;
        case TAG_SKIP:
            h->state = READ_SKIP;
            break;
        case TAG_TITLE:
            h->state = READ_TITLE;
            break;
        case TAG_LINK:
            openLink(h, "href");
            break;
        case TAG_FRAME:
            openLink(h, "src");
            endItem(h, "[frame]");
            break;
        case TAG_IMAGE:
            if (getAttribute(h, "alt", text, sizeof(text))
                && (text[0] != '\0')) {
                putSeen(h, "[");
                putBytes(h, text);
                putSeen(h, "]");
            }
            break;
        case TAG_FORM:
            openForm(h);
            break;
        case TAG_INPUT:
            openInput(h);
            break;
        case TAG_BUTTON:
            openButton(h);
            break;
        case TAG_AREA:
            getAttribute(h, "name", text, sizeof(text));
            addField(h, text, "");
            break;
        case TAG_SELECT:
            if (h->form < HTML_FORMS)
                h->forms[h->form].other = true;
            break;
        default:
            break;
    }
}

static void closeTag(struct htmlText *h, const uint8_t kind)
{
    leaveSpace(h, kind);
    switch (kind) {
        case TAG_HEADING:
            h->heading = false;
            break;
        case TAG_PRE:
            h->pre = false;
            break;
        case TAG_LINK:
            endItem(h, "[link]");
            break;
        case TAG_BUTTON:
            putSeen(h, "]");
            endItem(h, "");
            break;
        case TAG_FORM:
            closeForm(h);
            break;
        default:
            break;
    }
}

static void endTag(struct htmlText *h)
{
    const bool closing = (h->tag[0] == '/');
    const char *start = h->tag + (closing ? 1 : 0);
    const size_t len = strcspn(start, " \t\r\n\f/");
    char name[NAME_SIZE] = "";

    h->state = READ_TEXT;
    if (len < sizeof(name)) {
        memcpy(name, start, len);
        name[len] = '\0';
    }
    if (closing) {
        closeTag(h, kindOf(name));
        return;
    }

    openTag(h, kindOf(name));
    // Its end is looked for by the name
    if ((h->state == READ_SKIP) || (h->state == READ_TITLE)) {
        memcpy(h->tag, name, len + 1);
        h->matched = 0;
    }
}

/*
 * Reading
 */

static void readChar(struct htmlText *h, const char ch);

static void readTag(struct htmlText *h, const char ch)
{
    if (h->quote != '\0') {
        if (ch == h->quote)
            h->quote = '\0';
    } else if (((ch == '"') || (ch == '\'')) && (h->tagLen > 0)
               && (h->tag[h->tagLen - 1] == '=')) {
        h->quote = ch;
    } else if (ch == '>') {
        h->tag[h->tagLen] = '\0';
        endTag(h);
        return;
    }

    if ((h->tagLen < (HTML_TAG_SIZE - 1)) && (ch != '\0'))
        h->tag[h->tagLen++] = ch;
    if ((h->tagLen == 3) && (memcmp(h->tag, "!--", 3) == 0)) {
        h->state = READ_COMMENT;
        h->matched = 0;
    }
}

/*
 * After "<": it may be only a character.
 */
static void readOpen(struct htmlText *h, const char ch)
{
    const bool letter = ((ch | 0x20) >= 'a') && ((ch | 0x20) <= 'z');

    if (!letter && (ch != '/') && (ch != '!') && (ch != '?')) {
        h->state = READ_TEXT;
        putCode(h, '<');
        readChar(h, ch);
        return;
    }

    h->state = READ_TAG;
    h->tagLen = 0;
    h->quote = '\0';
    readTag(h, ch);
}

static void readComment(struct htmlText *h, const char ch)
{
    if (ch == '-')
        h->matched = (h->matched < 2) ? (h->matched + 1) : 2;
    else if ((ch == '>') && (h->matched == 2))
        h->state = READ_TEXT;
    else
        h->matched = 0;
}

/*
 * In a script, a style or the title: no tag counts but the end of it.
 *
 * @return true if the character belongs to the text inside.
 */
static bool readInside(struct htmlText *h, const char ch)
{
    const size_t len = strlen(h->tag);
    const uint8_t at = h->matched;
    bool same;

    if (at < 2)
        same = (ch == "</"[at]);
    else if (at < (len + 2))
        same = ((ch | 0x20) == (h->tag[at - 2] | 0x20));
    else
        same = true;

    if (same == false) {
        h->matched = (ch == '<') ? 1 : 0;
        return (at == 0) && (h->matched == 0);
    }
    if (at < (len + 2))
        h->matched++;
    else if (ch == '>')
        h->state = READ_TEXT;

    return false;
}

static void readTitle(struct htmlText *h, const char ch)
{
    if (readInside(h, ch) && (h->titleLen < (HTML_TITLE_SIZE - 1))
        && (ch >= ' ') && (ch < 0x7F))
        h->title[h->titleLen++] = ch;
}

static void readEntity(struct htmlText *h, const char ch)
{
    const bool more = ((ch >= '0') && (ch <= '9')) || (ch == '#')
                   || (((ch | 0x20) >= 'a') && ((ch | 0x20) <= 'z'));

    if (more && (h->tagLen < ENTITY_MAX)) {
        h->tag[h->tagLen++] = ch;
        return;
    }

    h->tag[h->tagLen] = '\0';
    h->state = READ_TEXT;
    const uint32_t code = entityCode(h->tag);
    if (code != 0) {
        putCode(h, code);
        if (ch == ';')
            return;
    } else {
        putCode(h, '&');
        putBytes(h, h->tag);
    }
    // What ended it is read as any other
    readChar(h, ch);
}

static void readChar(struct htmlText *h, const char ch)
{
    switch (h->state) {
        case READ_ENTITY:
            readEntity(h, ch);
            break;
        case READ_OPEN:
            readOpen(h, ch);
            break;
        case READ_TAG:
            readTag(h, ch);
            break;
        case READ_COMMENT:
            readComment(h, ch);
            break;
        case READ_SKIP:
            readInside(h, ch);
            break;
        case READ_TITLE:
            readTitle(h, ch);
            break;
        case READ_TEXT:
        default:
            if (!h->plain && (ch == '<')) {
                h->state = READ_OPEN;
            } else if (!h->plain && (ch == '&')) {
                h->state = READ_ENTITY;
                h->tagLen = 0;
            } else {
                putByte(h, ch);
            }
            break;
    }
}

void htmlText_init(struct htmlText *h, const bool plain, const uint32_t from)
{
    memset(h, 0x00, sizeof(*h));
    h->plain = plain;
    h->from = from;
    h->item = HTML_NO_ITEM;
    forget(h);
}

bool htmlText_read(struct htmlText *h, const uint8_t *data, const size_t len)
{
    for (size_t i = 0; (i < len) && !h->full; i++)
        readChar(h, data[i]);

    return h->full == false;
}

static void putPair(struct httpText *t, const char *name, const char *value)
{
    if (name[0] == '\0')
        return;
    if (t->len > 0)
        http_put(t, "&");
    http_putUrl(t, name);
    http_put(t, "=");
    http_putUrl(t, value);
}

int htmlText_submit(const struct htmlText *h, const uint8_t button, char *out,
                    const size_t size)
{
    struct httpText t = { .buf = out, .size = size - 1 };
    const uint8_t form = h->items[button].form;

    out[0] = '\0';
    if ((form == HTML_FORMS) || h->forms[form].other)
        return -ENOTSUP;

    for (uint8_t i = 0; i < h->itemCount; i++) {
        const struct htmlItem *item = &h->items[i];
        // Of the buttons only the one pressed
        if ((item->form != form) || (item->kind == HTML_LINK)
            || ((item->kind == HTML_BUTTON) && (i != button)))
            continue;
        putPair(&t, h->store + item->name,
                (item->kind == HTML_FIELD) ? h->typed[item->field] :
                                             (h->store + item->value));
    }
    if (t.full)
        return -EMSGSIZE;

    out[t.len] = '\0';
    return 0;
}
