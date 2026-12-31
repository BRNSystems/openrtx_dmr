/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTML_TEXT_H
#define HTML_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A web page as text, read once as it comes: a small part of what the HTML
 * Living Standard, 13.2.5, says (docs/specs/net-clients.md, Browser). It keeps
 * a window of the text with the links and form fields in it; what is before
 * the window is only counted. No heap, no network.
 *
 * The text is ASCII with lines ending in '\n'. A line may start with
 * HTML_HEADING. A byte from HTML_ITEM on starts an item, whose number is the
 * rest, and HTML_ITEM_END ends it.
 */

#define HTML_TEXT_SIZE 2048  ///< The window, with the NUL.
#define HTML_STORE_SIZE 1200 ///< Texts of the items.
#define HTML_TAG_SIZE 320    ///< The rest of a longer tag is lost.
#define HTML_TITLE_SIZE 32
#define HTML_ITEMS 24
#define HTML_FORMS 4
#define HTML_FIELDS 4      ///< Fields to type in, in one window.
#define HTML_FIELD_SIZE 41 ///< What is typed, with the NUL.

#define HTML_HEADING '\x01'
#define HTML_ITEM_END '\x02'
#define HTML_ITEM 0x80
#define HTML_NO_ITEM 0xFF

/**
 * What an item is.
 */
enum htmlItemKind {
    HTML_LINK = 0,
    HTML_FIELD,  ///< Text to type.
    HTML_BUTTON, ///< Sends the form.
    HTML_HIDDEN, ///< Sent with the form, not in the text.
};

struct htmlItem {
    uint16_t name;  ///< Offset in store: the address, or name of the field.
    uint16_t value; ///< Offset in store: value of the field.
    uint8_t kind;   ///< enum htmlItemKind.
    uint8_t form;   ///< Index in forms, HTML_FORMS for none.
    uint8_t field;  ///< Index in typed, with HTML_FIELD.
};

struct htmlForm {
    uint16_t action; ///< Offset in store: where to send it.
    bool post;
    bool other;      ///< It has fields that are not known here: cannot be sent.
};

/**
 * A page, or the window of it, and what is needed to read it.
 */
struct htmlText {
    uint32_t from; ///< Where the window starts in the text.
    uint32_t next; ///< Where the next one does, 0 at the end of the page.
    uint32_t pos;  ///< Length of the text so far.
    uint32_t code; ///< Character being decoded.
    uint16_t len;
    uint16_t stored;
    uint16_t tagLen;
    uint8_t itemCount;
    uint8_t formCount;
    uint8_t fieldCount;
    uint8_t state;   ///< enum readerState in html_text.c.
    uint8_t gap;     ///< enum gap in html_text.c.
    uint8_t form;    ///< Form being read, HTML_FORMS for none.
    uint8_t item;    ///< Item being read, HTML_ITEMS for one not kept, or
                     ///< HTML_NO_ITEM.
    uint8_t matched; ///< Characters that match the end looked for.
    uint8_t more;    ///< Bytes of the character still to come.
    uint8_t titleLen;
    char quote;
    bool plain;   ///< Not HTML.
    bool pre;     ///< Spaces and lines as they are.
    bool marked;  ///< The item has its mark in the text.
    bool heading; ///< The next line is one.
    bool full;    ///< The window is: the rest is not needed.
    bool lost;    ///< Something of the page had no place.
    struct htmlItem items[HTML_ITEMS];
    struct htmlForm forms[HTML_FORMS];
    char typed[HTML_FIELDS][HTML_FIELD_SIZE];
    char title[HTML_TITLE_SIZE];
    char text[HTML_TEXT_SIZE];
    char store[HTML_STORE_SIZE];
    char tag[HTML_TAG_SIZE];
};

/**
 * Start with a page.
 *
 * @param h: the page.
 * @param plain: it is a plain text.
 * @param from: next of the window before, 0 for the first.
 */
void htmlText_init(struct htmlText *h, const bool plain, const uint32_t from);

/**
 * Read a piece of the page.
 *
 * @param h: the page.
 * @param data: the piece.
 * @param len: its length.
 * @return false if the window is full.
 */
bool htmlText_read(struct htmlText *h, const uint8_t *data, const size_t len);

/**
 * Write what a form sends, as a query or the body of a POST.
 *
 * @param h: the page.
 * @param button: number of the item pressed, a field or a button of a form.
 * @param out: the text, NUL terminated.
 * @param size: size of out.
 * @return 0, -ENOTSUP if it has other fields or is no form, -EMSGSIZE.
 */
int htmlText_submit(const struct htmlText *h, const uint8_t button, char *out,
                    const size_t size);

/**
 * A letter without its accents, for the fonts of the radio.
 *
 * @param code: the Unicode character.
 * @return the letter in ASCII, NUL if it is none of Latin-1 or Latin
 * Extended-A.
 */
char htmlText_fold(const uint32_t code);

#ifdef __cplusplus
}
#endif

#endif // HTML_TEXT_H
