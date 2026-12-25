/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Talker alias layout, docs/specs/dmr-extras.md 2: after the FLCO and FID
 * octets the header carries the format (2 bits), the length in characters
 * (5 bits) and 49 bits of text; the three blocks 56 bits each. The 7-bit
 * text starts at the header's last bit and runs on bit by bit; the 8 and
 * 16-bit formats start at the next octet. The layout is that of
 * RadioFoundry docs/spec/dmr-voice.md section 3 at 4f755642, which names it
 * TS 102 361-2 7.1.1 and 7.2 as well: verify on air.
 */

#include "protocols/data/dmr_alias.h"
#include <string.h>

#define FLCO_MASK 0x3F
#define FID_ETSI 0x00
#define PAYLOAD 2 ///< First data octet of an LC.
#define PART_BYTES 7
#define HEADER_FORMAT_SHIFT 6
#define HEADER_LENGTH_SHIFT 1
#define HEADER_LENGTH_MASK 0x1F
#define HEADER_TEXT_BITS 49 ///< Text bits in the header after its 7 bits.
#define HEADER_TEXT_BYTES 6 ///< Octets of 8-bit text in the header.
#define ALL_PARTS 0x0F
#define CHAR_UNKNOWN '?'
#define PRINTABLE_FIRST 0x20
#define PRINTABLE_LAST 0x7E

enum alias_flco {
    FLCO_HEADER = 4,
    FLCO_BLOCK1 = 5,
    FLCO_BLOCK3 = 7,
};

void dmrAlias_reset(struct dmrAliasRx *rx)
{
    memset(rx, 0x00, sizeof(*rx));
}

bool dmrAlias_isLc(const uint8_t *lc)
{
    const uint8_t flco = lc[0] & FLCO_MASK;

    return (lc[1] == FID_ETSI) && (flco >= FLCO_HEADER)
        && (flco <= FLCO_BLOCK3);
}

static char printable(const uint32_t code)
{
    if ((code < PRINTABLE_FIRST) || (code > PRINTABLE_LAST))
        return CHAR_UNKNOWN;

    return (char)code;
}

/*
 * Bit n of the 7-bit stream: the header's last bit, then its other octets,
 * then the blocks.
 */
static unsigned streamBit(const struct dmrAliasRx *rx, const size_t n)
{
    size_t byte;
    unsigned shift;

    if (n == 0)
        return rx->part[0][0] & 0x01;

    // After the first bit: octet 1 of the header, whole octets from there
    byte = 1 + (n - 1) / 8;
    shift = 7 - (n - 1) % 8;
    return (rx->part[byte / PART_BYTES][byte % PART_BYTES] >> shift) & 0x01;
}

/*
 * Octet n of the 8-bit text, from octet 1 of the header on.
 */
static uint8_t textByte(const struct dmrAliasRx *rx, const size_t n)
{
    const size_t byte = 1 + n;

    return rx->part[byte / PART_BYTES][byte % PART_BYTES];
}

/*
 * Bytes of text of the LCs received in a row from the header, for the 8 and
 * 16-bit formats, and bits for the 7-bit one.
 */
static size_t available(const struct dmrAliasRx *rx, const size_t perHeader,
                        const size_t perBlock)
{
    size_t count = 0;

    if ((rx->have & 0x01) == 0)
        return 0;

    count = perHeader;
    for (size_t i = 1; i < DMR_ALIAS_BLOCKS; i++) {
        if ((rx->have & (1U << i)) == 0)
            break;
        count += perBlock;
    }

    return count;
}

static size_t decode7(struct dmrAliasRx *rx)
{
    const size_t bits = available(rx, HEADER_TEXT_BITS, PART_BYTES * 8);
    size_t out = 0;

    for (size_t c = 0; (c < rx->length) && ((c + 1) * 7 <= bits); c++) {
        unsigned code = 0;

        for (size_t b = 0; b < 7; b++)
            code = (code << 1) | streamBit(rx, c * 7 + b);
        if (code == 0)
            break;
        rx->text[out++] = printable(code);
    }

    return out;
}

static size_t decode8(struct dmrAliasRx *rx)
{
    const size_t bytes = available(rx, HEADER_TEXT_BYTES, PART_BYTES);
    size_t out = 0;

    for (size_t i = 0; (out < rx->length) && (i < bytes); i++) {
        const uint8_t c = textByte(rx, i);

        if (c == 0)
            break;
        rx->text[out++] = printable(c);
    }

    return out;
}

static size_t decodeUtf8(struct dmrAliasRx *rx)
{
    const size_t bytes = available(rx, HEADER_TEXT_BYTES, PART_BYTES);
    size_t out = 0;

    for (size_t i = 0; (out < rx->length) && (i < bytes); i++) {
        const uint8_t c = textByte(rx, i);

        if (c == 0)
            break;
        if (c < 0x80) {
            rx->text[out++] = printable(c);
            continue;
        }

        // A multi-byte sequence is one unknown character
        rx->text[out++] = CHAR_UNKNOWN;
        while (((i + 1) < bytes) && ((textByte(rx, i + 1) & 0xC0) == 0x80))
            i++;
    }

    return out;
}

static size_t decodeUtf16(struct dmrAliasRx *rx)
{
    const size_t bytes = available(rx, HEADER_TEXT_BYTES, PART_BYTES);
    size_t out = 0;

    for (size_t i = 0; (out < rx->length) && ((i + 1) < bytes); i += 2) {
        const uint16_t unit = (textByte(rx, i) << 8) | textByte(rx, i + 1);

        if (unit == 0)
            break;
        rx->text[out++] = printable(unit);

        // A surrogate pair is one character
        if (((unit & 0xFC00) == 0xD800) && ((i + 3) < bytes))
            i += 2;
    }

    return out;
}

/*
 * Text of the LCs so far, and whether it is whole: all the announced
 * characters decoded, or a padding character found.
 */
static void decode(struct dmrAliasRx *rx)
{
    size_t out;

    switch (rx->format) {
        case DMR_ALIAS_7BIT:
            out = decode7(rx);
            break;
        case DMR_ALIAS_ISO8:
            out = decode8(rx);
            break;
        case DMR_ALIAS_UTF8:
            out = decodeUtf8(rx);
            break;
        default:
            out = decodeUtf16(rx);
            break;
    }

    memset(rx->text + out, 0x00, sizeof(rx->text) - out);
    rx->complete = (rx->have & 0x01)
                && ((out >= rx->length) || (rx->have == ALL_PARTS));
}

bool dmrAlias_rxLc(struct dmrAliasRx *rx, const uint8_t *lc)
{
    char before[sizeof(rx->text)];
    const uint8_t flco = lc[0] & FLCO_MASK;
    const unsigned index = flco - FLCO_HEADER;

    if (dmrAlias_isLc(lc) == false)
        return false;

    if (flco == FLCO_HEADER) {
        const uint8_t format = lc[PAYLOAD] >> HEADER_FORMAT_SHIFT;
        const uint8_t length = (lc[PAYLOAD] >> HEADER_LENGTH_SHIFT)
                             & HEADER_LENGTH_MASK;

        // Another alias: the parts of the old one do not belong to it. Blocks
        // that came before the first header are kept.
        if ((rx->have & 0x01)
            && ((format != rx->format) || (length != rx->length)))
            dmrAlias_reset(rx);
        rx->format = format;
        rx->length = length;
    }

    memcpy(before, rx->text, sizeof(before));
    memcpy(rx->part[index], lc + PAYLOAD, PART_BYTES);
    rx->have |= 1U << index;
    decode(rx);

    return memcmp(before, rx->text, sizeof(before)) != 0;
}

size_t dmrAlias_encode(const char *text, uint8_t (*lc)[DMR_LC_BYTES])
{
    uint8_t bytes[HEADER_TEXT_BYTES + 3 * PART_BYTES];
    size_t len = strlen(text);
    size_t count;

    if (len > DMR_ALIAS_ISO8_MAX)
        len = DMR_ALIAS_ISO8_MAX;
    if (len == 0)
        return 0;

    memset(bytes, 0x00, sizeof(bytes));
    memcpy(bytes, text, len);
    memset(lc, 0x00, DMR_ALIAS_BLOCKS * DMR_LC_BYTES);

    lc[0][0] = FLCO_HEADER;
    lc[0][PAYLOAD] = (DMR_ALIAS_ISO8 << HEADER_FORMAT_SHIFT)
                   | (len << HEADER_LENGTH_SHIFT);
    memcpy(&lc[0][PAYLOAD + 1], bytes, HEADER_TEXT_BYTES);

    count = 1;
    for (size_t used = HEADER_TEXT_BYTES; used < len; used += PART_BYTES) {
        lc[count][0] = FLCO_HEADER + count;
        memcpy(&lc[count][PAYLOAD], bytes + used, PART_BYTES);
        count++;
    }

    return count;
}
