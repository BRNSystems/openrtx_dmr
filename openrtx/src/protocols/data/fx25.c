/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/fx25.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include "core/reed_solomon.h"
#include "core/utils.h"

#define FIRST_ROOT 1U ///< First root of the generator, as an exponent.
#define FLAG 0x7EU

/**
 * A tag and the block behind it.
 */
struct format {
    uint64_t tag;   ///< Lowest bit first on the air.
    uint8_t data;   ///< Bytes for the AX.25 frame.
    uint8_t parity; ///< Bytes of parity.
};

// "AX.25 + FEC = FX.25", J. Langner, table of the correlation tags 01 to 0B
static const struct format formats[] = {
    { 0xB74DB7DF8A532F3EULL, 239U, 16U }, { 0x26FF60A600CC8FDEULL, 128U, 16U },
    { 0xC7DC0508F3D9B09EULL, 64U, 16U },  { 0x8F056EB4369660EEULL, 32U, 16U },
    { 0x6E260B1AC5835FAEULL, 223U, 32U }, { 0xFF94DC634F1CFF4EULL, 128U, 32U },
    { 0x1EB7B9CDBC09C00EULL, 64U, 32U },  { 0xDBF869BD2DBB1776ULL, 32U, 32U },
    { 0x3ADB0C13DEAE2836ULL, 191U, 64U }, { 0xAB69DB6A543188D6ULL, 128U, 64U },
    { 0x4A4ABEC4A724B796ULL, 64U, 64U },
};

/*
 * Formats to send with, shortest first: a longer block has more parity as
 * long as there is room. The choice of the same paper.
 */
static const uint8_t sendOrder[] = { 3U, 2U, 5U, 8U, 4U, 0U };

int fx25_findTag(const uint64_t bits)
{
    for (size_t i = 0U; i < ARRAY_SIZE(formats); i++) {
        const uint64_t wrong = bits ^ formats[i].tag;
        const int low = __builtin_popcount((uint32_t)wrong);
        if (low > FX25_TAG_ERRORS)
            continue;
        if ((low + __builtin_popcount((uint32_t)(wrong >> 32)))
            <= FX25_TAG_ERRORS)
            return (int)i;
    }

    return -ENOENT;
}

/*
 * A short block has its zeros between the data and the parity.
 */
static size_t gapLength(const struct format *format)
{
    return RS_BLOCK_MAX - format->data - format->parity;
}

size_t fx25_blockLength(const int format)
{
    return (size_t)formats[format].data + formats[format].parity;
}

int fx25_decode(const int format, uint8_t *block)
{
    const int corrected = rs_decode(block, fx25_blockLength(format),
                                    formats[format].parity, FIRST_ROOT,
                                    gapLength(&formats[format]));

    return (corrected < 0) ? corrected : formats[format].data;
}

int fx25_encode(const uint8_t *frame, const size_t bits, uint8_t *output,
                const size_t capacity)
{
    const struct format *format = NULL;
    for (size_t i = 0U; (i < ARRAY_SIZE(sendOrder)) && (format == NULL); i++) {
        if (bits <= ((size_t)formats[sendOrder[i]].data * 8U))
            format = &formats[sendOrder[i]];
    }
    if (format == NULL)
        return -EMSGSIZE;

    const size_t length = FX25_TAG_BYTES + format->data + format->parity + 1U;
    if (length > capacity)
        return -EMSGSIZE;

    for (size_t i = 0U; i < FX25_TAG_BYTES; i++)
        output[i] = (uint8_t)(format->tag >> (8U * i));

    // The frame, then flags to the end, which go on at its last bit
    uint8_t *data = &output[FX25_TAG_BYTES];
    memset(data, 0, format->data);
    for (size_t i = 0U; i < ((size_t)format->data * 8U); i++) {
        const bool bit = (i < bits) ? ((frame[i / 8U] >> (i % 8U)) & 1U) != 0U :
                                      ((FLAG >> ((i - bits) % 8U)) & 1U) != 0U;
        if (bit)
            data[i / 8U] |= (uint8_t)(1U << (i % 8U));
    }

    rs_encode(data, format->data, &data[format->data], format->parity,
              FIRST_ROOT, gapLength(format));
    output[length - 1U] = FLAG;

    return (int)length;
}
