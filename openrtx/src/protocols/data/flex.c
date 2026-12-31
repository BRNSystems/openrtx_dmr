/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/flex.h"

#include <string.h>

#include "protocols/data/bch31.h"

/*
 * Tables and pages: MC68175 Technical Data Sheet, revision 1, appendix A.
 */
#define INFO_MASK 0x1FFFFFU ///< The 21 bits of information of a word.
#define INFO_BITS 21U
#define CHAR_BITS 7U
#define DIGIT_BITS 4U
#define FIRST_FRAGMENT 3U ///< Number of the first part of a message.
#define ETX 0x03
#define PRINTABLE 0x20
#define MORE "..." ///< The rest came before or comes later.
#define MORE_LENGTH 3U

// Ranges of address words (table A-20)
#define LONG1_LAST 0x008000U
#define SHORT_LAST 0x1E0000U
#define LONG3_FIRST 0x1E0001U
#define LONG4_LAST 0x1F0000U
#define LONG2_FIRST 0x1F7FFFU
#define IDLE_WORD 0x1FFFFFU

// Capcodes (page A-30)
#define SHORT_OFFSET 32768U
#define LONG_STEP 32768U
#define LONG_OFFSET 2068480U
#define LONG2_OFFSET 2097151U
#define LONG3_OFFSET 1933312U
#define LONG23_OFFSET 1867776U
#define LONG23_FIRST 2064383U
#define LONG23_BASE 2068479U
#define LONG23_LAST 0x1E7F80U ///< Above are capcodes that nobody may have.

static const char DIGITS[] = "0123456789?U -][";

/*
 * Bits of a word.
 */
static uint32_t field(const uint32_t word, const size_t first,
                      const size_t count)
{
    return (word >> first) & ((1U << count) - 1U);
}

static uint32_t reverse(uint32_t word)
{
    uint32_t out = 0;

    for (size_t i = 0; i < 32U; i++) {
        out = (out << 1) | (word & 1U);
        word >>= 1;
    }

    return out;
}

int flex_correct(uint32_t *word)
{
    // The code is that of POCSAG, which has the first bit highest
    uint32_t code = reverse(*word);
    const int errors = bch31_correct(&code);

    *word = (errors < 0) ? FLEX_WORD_BAD : (reverse(code) & INFO_MASK);
    return errors;
}

bool flex_sumRight(const uint32_t word)
{
    uint32_t sum = 0;

    if (word & FLEX_WORD_BAD)
        return false;
    for (size_t bit = 0; bit < INFO_BITS; bit += DIGIT_BITS)
        sum += (word >> bit) & 0x0FU;

    return (sum & 0x0FU) == 0x0FU;
}

static bool isLong(const uint32_t address)
{
    return (address <= LONG1_LAST) || (address >= LONG2_FIRST);
}

/*
 * Capcode of a long address.
 *
 * @return 0 for words that do not belong together.
 */
static uint32_t longCapcode(const uint32_t first, const uint32_t second)
{
    const bool third = (second >= LONG3_FIRST) && (second <= LONG4_LAST);

    if (first <= LONG1_LAST) {
        if ((second >= LONG2_FIRST) && (second < IDLE_WORD))
            return LONG_OFFSET + first + ((LONG2_OFFSET - second) * LONG_STEP);
        if (third)
            return LONG_OFFSET + first + ((second - LONG3_OFFSET) * LONG_STEP);
    } else if (third && (second <= LONG23_LAST)) {
        return LONG23_BASE + (first - LONG23_FIRST)
             + ((second - LONG23_OFFSET) * LONG_STEP);
    }

    return 0;
}

/**
 * Where the text of a page is.
 */
struct textPlace {
    const uint32_t *words; ///< Words with it.
    uint8_t count;         ///< Number of them.
    uint8_t charBits;      ///< Bits of a character.
    uint8_t skipBits;      ///< Bits before the first one.
    bool before;           ///< A part of it came earlier.
    bool after;            ///< Another part follows later.
};

/*
 * Character of a text, -1 past its end.
 */
static int charAt(const struct textPlace *place, const size_t index)
{
    const size_t start = place->skipBits + (index * place->charBits);
    uint32_t value = 0;

    if ((start + place->charBits) > (place->count * INFO_BITS))
        return -1;

    // Digits go on from one word to the next
    for (size_t i = 0; i < place->charBits; i++) {
        const size_t bit = start + i;
        const uint32_t word = place->words[bit / INFO_BITS];
        if (word & FLEX_WORD_BAD)
            return '?';
        value |= ((word >> (bit % INFO_BITS)) & 1U) << i;
    }

    return (place->charBits == DIGIT_BITS) ? DIGITS[value] : (int)value;
}

/*
 * Copy the text from a character on.
 *
 * @param skip: characters copied before.
 * @return characters copied by now, 0 when the text is at its end.
 */
static uint8_t copyText(const struct textPlace *place, const uint8_t skip,
                        char text[FLEX_TEXT_SIZE])
{
    // Room for the mark of a text that goes on
    const size_t limit = FLEX_TEXT_SIZE - 1U - MORE_LENGTH;
    size_t length = 0;
    size_t index = skip;
    int c;

    text[0] = '\0';
    if (place->before || (skip > 0U)) {
        strcpy(text, MORE);
        length = MORE_LENGTH;
    }

    for (c = charAt(place, index); (c >= 0) && (length < limit);
         c = charAt(place, index)) {
        // Fill, only at the end; other control characters are not shown
        if (c >= PRINTABLE) {
            text[length] = (char)c;
            length++;
        } else if ((c == '\n') || (c == '\r')) {
            text[length] = ' ';
            length++;
        }
        index++;
    }

    // Only fill is left: nothing goes on
    size_t rest = index;
    while (((c = charAt(place, rest)) == ETX) || (c == 0) || (c == ' '))
        rest++;
    const bool more = (c >= 0);

    text[length] = '\0';
    while ((length > 0U) && (text[length - 1U] == ' ') && !more) {
        length--;
        text[length] = '\0';
    }
    if (more || place->after)
        strcpy(text + length, MORE);

    return more ? (uint8_t)index : 0U;
}

/*
 * Find the text that a vector points to.
 *
 * @param vector: the vector word.
 * @param second: the word after it if the address is a long one, else NULL;
 * it is the first one of the message then (page A-6).
 * @param joined: room for the words of a message that starts there.
 * @return false if there is no text, as of a tone, or of kinds not shown.
 */
static bool findText(const uint32_t *words, const uint32_t vector,
                     const uint32_t *second, uint32_t joined[FLEX_BLOCK_WORDS],
                     struct textPlace *place)
{
    const uint8_t type = field(vector, 4, 3);
    const uint8_t start = field(vector, 7, 7);
    const bool numeric = (type == FLEX_NUMERIC)
                      || (type == FLEX_NUMERIC_SPECIAL)
                      || (type == FLEX_NUMERIC_NUMBERED);
    uint32_t header = (second != NULL) ? *second : FLEX_WORD_BAD;
    size_t count = numeric ? (field(vector, 14, 3) + 1U) : field(vector, 14, 7);

    memset(place, 0, sizeof(*place));
    // With a long address one word of the message is beside the vector
    const size_t there = (second != NULL) ? (count - 1U) : count;
    if ((count == 0U) || ((start + there) > FLEX_WORDS))
        return false;

    if (numeric) {
        if (second != NULL)
            joined[0] = *second;
        memcpy(&joined[count - there], &words[start], there * sizeof(words[0]));
        place->words = joined;
        place->count = count;
        place->charBits = DIGIT_BITS;
        // Two bits of a check, then six of a number and two flags
        place->skipBits = (type == FLEX_NUMERIC_NUMBERED) ? 10U : 2U;
        return true;
    }
    if (type != FLEX_ALPHANUMERIC)
        return false;

    place->words = &words[start];
    place->count = there;
    if (second == NULL) {
        if (count < 2U)
            return false;
        header = words[start];
        place->words++;
        place->count--;
    }
    place->charBits = CHAR_BITS;
    if (!(header & FLEX_WORD_BAD)) {
        place->after = (field(header, 10, 1) != 0U);
        place->before = (field(header, 11, 2) != FIRST_FRAGMENT);
    }
    // The first part starts with a signature
    place->skipBits = place->before ? 0U : CHAR_BITS;
    return true;
}

/*
 * Read the text of a page.
 *
 * @return characters read by now if there are more, else 0.
 */
static uint8_t readText(const uint32_t *words, const uint8_t vectorAt,
                        const bool isLongOne, const uint8_t skip,
                        struct flexPage *page)
{
    const uint32_t vector = words[vectorAt];
    const uint32_t *second = isLongOne ? &words[vectorAt + 1U] : NULL;
    uint32_t joined[FLEX_BLOCK_WORDS];
    struct textPlace place;

    page->type = field(vector, 4, 3);
    if ((page->type == FLEX_SHORT) && (field(vector, 7, 2) == 0U)) {
        // Three digits in the vector itself (table B-27)
        for (size_t i = 0; i < 3U; i++)
            page->text[i] = DIGITS[field(vector, 9U + (4U * i), 4)];
        page->text[3] = '\0';
        return 0;
    }

    if (findText(words, vector, second, joined, &place))
        return copyText(&place, skip, page->text);

    strcpy(page->text, (page->type == FLEX_SHORT) ? "(tone)" : "(data)");
    return 0;
}

bool flex_nextPage(const uint32_t *words, struct flexCursor *cursor,
                   struct flexPage *page)
{
    const uint32_t info = words[0];
    if (!flex_sumRight(info))
        return false;

    const uint8_t first = field(info, 8, 2) + 1U;
    const uint8_t vectors = field(info, 10, 6);
    if (cursor->address == 0U)
        cursor->address = first;

    while (cursor->address < vectors) {
        const uint8_t at = cursor->address;
        const uint8_t vectorAt = vectors + (at - first);
        const uint32_t address = words[at];
        const uint8_t skip = cursor->skip;

        cursor->address++;
        cursor->skip = 0;
        if ((address & FLEX_WORD_BAD) || (address == 0U)
            || (address == IDLE_WORD))
            continue;

        const bool two = isLong(address);
        if (two) {
            cursor->address++;
            page->capcode = (cursor->address <= vectors) ?
                                longCapcode(address, words[at + 1U]) :
                                0U;
        } else {
            page->capcode = (address <= SHORT_LAST) ? (address - SHORT_OFFSET) :
                                                      0U;
        }

        // Pages of services and of temporary groups are not for a person
        if ((page->capcode == 0U) || ((vectorAt + 1U) >= FLEX_WORDS)
            || !flex_sumRight(words[vectorAt]))
            continue;

        cursor->skip = readText(words, vectorAt, two, skip, page);
        if (cursor->skip > 0U)
            cursor->address = at;
        return true;
    }

    return false;
}
