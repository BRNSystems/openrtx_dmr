/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/qr.h"
#include "core/reed_solomon.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/*
 * ISO/IEC 18004:2015; the numbers of clauses and tables are those of that
 * edition.
 */

#define FINDER 7U       ///< Modules of a finder pattern.
#define TIMING 6U       ///< Row and column of the timing patterns.
#define FORMAT 8U       ///< Row and column of the format information.
#define ALIGN_RADIUS 2  ///< Of the alignment pattern.
#define MODE_BYTE 4U    ///< Table 2.
#define MODE_BITS 4U
#define HEADER_BYTES 2U ///< Mode, count and terminator: 16 bits.
#define ECC_MAX 28U     ///< Error correction codewords of a block.
#define MASKS 8U
#define FORMAT_BITS 15U
#define FORMAT_CHECK 10U ///< Bits of the BCH code.
#define FORMAT_POLY 0x537U
#define FORMAT_MASK 0x5412U

/// Weights of the mask evaluation, table 11.
#define PENALTY_RUN 3U
#define PENALTY_BLOCK 3U
#define PENALTY_FINDER 40U
#define PENALTY_BALANCE 10U
#define RUN_MIN 5U

/**
 * Codewords of a version, table 9.
 */
struct qrVersion {
    uint8_t total;          ///< Of the symbol.
    uint8_t ecc[QR_LEVELS]; ///< Error correction, per block.
    uint8_t blocks[QR_LEVELS];
};

static const struct qrVersion versions[QR_VERSIONS] = {
    { 26, { 7, 10, 13, 17 }, { 1, 1, 1, 1 } },
    { 44, { 10, 16, 22, 28 }, { 1, 1, 1, 1 } },
    { 70, { 15, 26, 18, 22 }, { 1, 1, 2, 2 } },
    { 100, { 20, 18, 26, 16 }, { 1, 2, 2, 4 } },
    { 134, { 26, 24, 18, 22 }, { 1, 2, 4, 4 } },
    { 172, { 18, 16, 24, 28 }, { 2, 4, 4, 4 } },
};

static size_t dataWords(const struct qrVersion *v, const uint8_t level)
{
    return v->total - ((size_t)v->ecc[level] * v->blocks[level]);
}

/*
 * Modules
 */

static bool getBit(const uint8_t *map, const size_t i)
{
    return ((map[i / 8U] >> (i % 8U)) & 1U) != 0;
}

static void setBit(uint8_t *map, const size_t i, const bool on)
{
    const uint8_t bit = (uint8_t)(1U << (i % 8U));

    if (on)
        map[i / 8U] |= bit;
    else
        map[i / 8U] &= (uint8_t)~bit;
}

bool qr_isDark(const struct qrCode *qr, const int x, const int y)
{
    if ((x < 0) || (y < 0) || (x >= qr->size) || (y >= qr->size))
        return false;

    return getBit(qr->dark, ((size_t)y * qr->size) + (size_t)x);
}

static void setFixed(struct qrCode *qr, const int x, const int y,
                     const bool dark)
{
    if ((x < 0) || (y < 0) || (x >= qr->size) || (y >= qr->size))
        return;

    const size_t i = ((size_t)y * qr->size) + (size_t)x;
    setBit(qr->dark, i, dark);
    setBit(qr->fixed, i, true);
}

/*
 * Squares in each other around a centre: all rings are dark but those in
 * light, a bit per distance.
 */
static void drawRings(struct qrCode *qr, const int cx, const int cy,
                      const int radius, const uint8_t light)
{
    for (int dy = -radius; dy <= radius; dy++) {
        for (int dx = -radius; dx <= radius; dx++) {
            const int ring = (abs(dx) > abs(dy)) ? abs(dx) : abs(dy);
            setFixed(qr, cx + dx, cy + dy, ((light >> ring) & 1U) == 0);
        }
    }
}

/*
 * The 15 bits of the format information, clause 7.9, at both places.
 */
static void drawFormat(struct qrCode *qr)
{
    static const uint8_t levelBits[QR_LEVELS] = { 1, 0, 3, 2 }; // Table 12
    const uint32_t data = ((uint32_t)levelBits[qr->level] << 3) | qr->mask;
    const int last = qr->size - 1;
    uint32_t rest = data << FORMAT_CHECK;

    for (int i = FORMAT_BITS - 1; i >= (int)FORMAT_CHECK; i--) {
        if ((rest >> i) & 1U)
            rest ^= FORMAT_POLY << (i - FORMAT_CHECK);
    }
    const uint32_t bits = ((data << FORMAT_CHECK) | rest) ^ FORMAT_MASK;

    for (int i = 0; i < (int)FORMAT_BITS; i++) {
        const bool dark = ((bits >> i) & 1U) != 0;
        const int skip = (i >= (int)TIMING) ? 1 : 0;

        // Down column 8 and left along row 8, over the timing patterns
        if (i < 8)
            setFixed(qr, FORMAT, i + skip, dark);
        else
            setFixed(qr, (i == 8) ? 7 : (14 - i), FORMAT, dark);

        // Left from the right edge, then down to the bottom one
        if (i < 8)
            setFixed(qr, last - i, FORMAT, dark);
        else
            setFixed(qr, FORMAT, last - 14 + i, dark);
    }

    // The module that is always dark
    setFixed(qr, FORMAT, last - (int)FINDER, true);
}

static void drawFixed(struct qrCode *qr)
{
    const int last = qr->size - 1;

    for (int i = 0; i <= last; i++) {
        setFixed(qr, i, TIMING, (i % 2) == 0);
        setFixed(qr, TIMING, i, (i % 2) == 0);
    }

    // The ring outside a finder pattern is its separator
    const int centre = FINDER / 2U;
    drawRings(qr, centre, centre, centre + 1, 0x14);
    drawRings(qr, last - centre, centre, centre + 1, 0x14);
    drawRings(qr, centre, last - centre, centre + 1, 0x14);

    // One alignment pattern in versions 2 to 6, annex E
    if (qr->size > 21)
        drawRings(qr, last - (int)TIMING, last - (int)TIMING, ALIGN_RADIUS,
                  0x02);

    drawFormat(qr);
}

/*
 * Codewords
 */

/*
 * Mode, count, text, terminator and padding, clause 7.4.
 */
static void makeData(uint8_t *data, const size_t size, const char *text,
                     const size_t len)
{
    size_t used = 0;

    data[used++] = (uint8_t)((MODE_BYTE << MODE_BITS) | (len >> MODE_BITS));
    for (size_t i = 0; i < len; i++) {
        const uint8_t before = (i == 0) ? (uint8_t)len : (uint8_t)text[i - 1];
        data[used++] = (uint8_t)((before << MODE_BITS)
                                 | ((uint8_t)text[i] >> MODE_BITS));
    }
    // The last half and the terminator, four zeros
    data[used++] = (uint8_t)((uint8_t)text[len - 1] << MODE_BITS);

    for (uint8_t pad = 0xEC; used < size; pad ^= 0xEC ^ 0x11)
        data[used++] = pad;
}

/*
 * Split the data in blocks, add the error correction and interleave them,
 * clauses 7.5 and 7.6. The last blocks may be a codeword longer.
 */
static void makeWords(struct qrCode *qr, const struct qrVersion *v,
                      const uint8_t *data)
{
    const size_t blocks = v->blocks[qr->level];
    const size_t ecc = v->ecc[qr->level];
    const size_t size = dataWords(v, qr->level);
    const size_t shortLen = size / blocks;
    const size_t shorts = blocks - (size % blocks);
    uint8_t parity[ECC_MAX];

    for (size_t b = 0; b < blocks; b++) {
        const size_t extra = (b > shorts) ? (b - shorts) : 0;
        const uint8_t *block = data + (b * shortLen) + extra;
        const size_t len = shortLen + ((b >= shorts) ? 1U : 0U);

        for (size_t i = 0; i < shortLen; i++)
            qr->words[(i * blocks) + b] = block[i];
        if (len > shortLen)
            qr->words[(shortLen * blocks) + b - shorts] = block[shortLen];

        rs_encode(block, len, parity, ecc, 0, 0);
        for (size_t i = 0; i < ecc; i++)
            qr->words[size + (i * blocks) + b] = parity[i];
    }
}

/*
 * Place the codewords, clause 7.7.3: in pairs of columns from the right, up
 * and down in turns, leaving out the column of the timing pattern.
 */
static void placeWords(struct qrCode *qr, const size_t count)
{
    const int last = qr->size - 1;
    size_t bit = 0;
    bool up = true;

    for (int right = last; right > 0; right -= 2) {
        if (right == (int)TIMING)
            right--;

        for (int step = 0; step <= last; step++) {
            const int y = up ? (last - step) : step;
            for (int x = right; x >= (right - 1); x--) {
                const size_t i = ((size_t)y * qr->size) + (size_t)x;
                if (getBit(qr->fixed, i))
                    continue;
                // The few modules left over at the end stay light
                const bool dark = (bit < (count * 8U))
                               && ((qr->words[bit / 8U] >> (7U - (bit % 8U)))
                                   & 1U);
                setBit(qr->dark, i, dark);
                bit++;
            }
        }
        up = !up;
    }
}

/*
 * Masks
 */

/*
 * Table 10, i the row and j the column.
 */
static bool isMasked(const uint8_t mask, const int i, const int j)
{
    switch (mask) {
        case 0:
            return ((i + j) % 2) == 0;
        case 1:
            return (i % 2) == 0;
        case 2:
            return (j % 3) == 0;
        case 3:
            return ((i + j) % 3) == 0;
        case 4:
            return (((i / 2) + (j / 3)) % 2) == 0;
        case 5:
            return (((i * j) % 2) + ((i * j) % 3)) == 0;
        case 6:
            return ((((i * j) % 2) + ((i * j) % 3)) % 2) == 0;
        default:
            return ((((i + j) % 2) + ((i * j) % 3)) % 2) == 0;
    }
}

/*
 * Put a mask on, or take it off again.
 */
static void applyMask(struct qrCode *qr, const uint8_t mask)
{
    for (int y = 0; y < qr->size; y++) {
        for (int x = 0; x < qr->size; x++) {
            const size_t i = ((size_t)y * qr->size) + (size_t)x;
            if (!getBit(qr->fixed, i) && isMasked(mask, y, x))
                setBit(qr->dark, i, !getBit(qr->dark, i));
        }
    }
}

/*
 * A row, or a column: long runs of one colour, and what looks like a finder
 * pattern, 1:1:3:1:1 with four light modules on one side. Outside the symbol
 * it is light.
 */
static uint32_t linePenalty(const struct qrCode *qr, const int line,
                            const bool column)
{
    uint32_t penalty = 0;
    uint32_t window = 0;
    uint8_t run = 0;
    bool before = false;

    for (int i = 0; i < (qr->size + QR_QUIET); i++) {
        const bool dark = column ? qr_isDark(qr, line, i) :
                                   qr_isDark(qr, i, line);

        window = ((window << 1) | (dark ? 1U : 0U)) & 0x7FFU;
        if ((window == 0x05DU) || (window == 0x5D0U))
            penalty += PENALTY_FINDER;
        if (i >= qr->size)
            continue;

        run = ((i > 0) && (dark == before)) ? (uint8_t)(run + 1U) : 1U;
        before = dark;
        if (run == RUN_MIN)
            penalty += PENALTY_RUN;
        else if (run > RUN_MIN)
            penalty++;
    }

    return penalty;
}

/*
 * How hard a symbol is to read, clause 7.8.3.
 */
static uint32_t symbolPenalty(const struct qrCode *qr)
{
    const int count = qr->size * qr->size;
    uint32_t penalty = 0;
    int dark = 0;

    for (int y = 0; y < qr->size; y++) {
        penalty += linePenalty(qr, y, false) + linePenalty(qr, y, true);
        for (int x = 0; x < qr->size; x++) {
            const bool color = qr_isDark(qr, x, y);
            dark += color ? 1 : 0;
            if ((x > 0) && (y > 0) && (qr_isDark(qr, x - 1, y) == color)
                && (qr_isDark(qr, x, y - 1) == color)
                && (qr_isDark(qr, x - 1, y - 1) == color))
                penalty += PENALTY_BLOCK;
        }
    }

    // For each 5 % away from one half
    const uint32_t away = (uint32_t)abs((dark * 20) - (count * 10));
    return penalty + ((away / (uint32_t)count) * PENALTY_BALANCE);
}

static void chooseMask(struct qrCode *qr)
{
    uint32_t least = UINT32_MAX;
    uint8_t best = 0;

    for (uint8_t mask = 0; mask < MASKS; mask++) {
        qr->mask = mask;
        drawFormat(qr);
        applyMask(qr, mask);
        const uint32_t penalty = symbolPenalty(qr);
        applyMask(qr, mask);
        if (penalty < least) {
            least = penalty;
            best = mask;
        }
    }

    qr->mask = best;
    drawFormat(qr);
    applyMask(qr, best);
}

int qr_encode(struct qrCode *qr, const char *text)
{
    const size_t len = strlen(text);
    const size_t need = len + HEADER_BYTES;
    uint8_t data[QR_TEXT_MAX + HEADER_BYTES];
    uint8_t version = 0;

    if ((len == 0) || (len > QR_TEXT_MAX))
        return -EMSGSIZE;

    while (dataWords(&versions[version], QR_LEVEL_L) < need)
        version++;

    const struct qrVersion *v = &versions[version];
    memset(qr, 0, sizeof(*qr));
    qr->size = (uint8_t)(17U + (4U * (version + 1U)));
    while (((qr->level + 1U) < QR_LEVELS)
           && (dataWords(v, (uint8_t)(qr->level + 1U)) >= need))
        qr->level++;

    makeData(data, dataWords(v, qr->level), text, len);
    makeWords(qr, v, data);
    drawFixed(qr);
    placeWords(qr, v->total);
    chooseMask(qr);

    return 0;
}
