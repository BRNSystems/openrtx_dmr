/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/ncm.h"

#include <string.h>

#define BLOCK_SIGNATURE 0x484D434EU ///< "NCMH", NCM 3.2.1.
#define TABLE_SIGNATURE 0x304D434EU ///< "NCM0", no CRC, NCM 3.3.1.
#define BLOCK_HEADER_BYTES 12
#define TABLE_HEADER_BYTES 8
#define ENTRY_BYTES 4
#define TABLE_BYTES_MIN 16 ///< Header, an entry and the end entry.
#define TABLES_MAX 8       ///< Tables read in one block.
#define ALIGNMENT 4        ///< Of tables and frames, NCM 6.2.1.
#define FORMAT_16BIT 0x01  ///< bmNtbFormatsSupported: 16-bit blocks.

static uint16_t getLe16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static uint32_t getLe32(const uint8_t *p)
{
    return getLe16(p) | ((uint32_t)getLe16(p + 2) << 16);
}

static void putLe16(uint8_t *p, const uint16_t value)
{
    p[0] = value & 0xFF;
    p[1] = value >> 8;
}

static void putLe32(uint8_t *p, const uint32_t value)
{
    putLe16(p, value & 0xFFFF);
    putLe16(p + 2, value >> 16);
}

/*
 * Go to the table at an offset of the block.
 */
static bool openTable(struct ncmReader *reader, const size_t offset)
{
    const uint8_t *table = reader->block + offset;

    reader->entry = 0;
    reader->next = 0;
    if ((reader->tables == 0) || (offset < BLOCK_HEADER_BYTES)
        || ((offset + TABLE_BYTES_MIN) > reader->len)
        || (getLe32(table) != TABLE_SIGNATURE))
        return false;

    const size_t len = getLe16(table + 4);
    if ((len < TABLE_BYTES_MIN) || ((offset + len) > reader->len))
        return false;

    reader->tables--;
    reader->entry = offset + TABLE_HEADER_BYTES;
    reader->end = offset + len;
    reader->next = getLe16(table + 6);
    return true;
}

bool ncm_open(struct ncmReader *reader, const uint8_t *block, const size_t len)
{
    memset(reader, 0x00, sizeof(*reader));
    if ((len < BLOCK_HEADER_BYTES) || (getLe32(block) != BLOCK_SIGNATURE)
        || (getLe16(block + 4) != BLOCK_HEADER_BYTES))
        return false;

    // A block length of 0 means up to the end of the transfer
    const size_t blockLen = getLe16(block + 8);
    if (blockLen > len)
        return false;

    reader->block = block;
    reader->len = (blockLen != 0) ? blockLen : len;
    reader->tables = TABLES_MAX;
    return openTable(reader, getLe16(block + 10));
}

const uint8_t *ncm_next(struct ncmReader *reader, size_t *len)
{
    while (reader->entry != 0) {
        size_t index = 0;
        size_t size = 0;

        if ((reader->entry + ENTRY_BYTES) <= reader->end) {
            index = getLe16(reader->block + reader->entry);
            size = getLe16(reader->block + reader->entry + 2);
            reader->entry += ENTRY_BYTES;
        }

        // An entry of zeros ends the table
        if ((index == 0) || (size == 0)) {
            openTable(reader, reader->next);
            continue;
        }

        if ((index >= BLOCK_HEADER_BYTES) && ((index + size) <= reader->len)) {
            *len = size;
            return reader->block + index;
        }
    }

    return NULL;
}

size_t ncm_close(uint8_t *block, const size_t frameLen, const uint16_t sequence)
{
    uint8_t *table = block + BLOCK_HEADER_BYTES;
    const size_t len = NCM_FRAME_OFFSET + frameLen;

    memset(block, 0x00, NCM_FRAME_OFFSET);
    putLe32(block, BLOCK_SIGNATURE);
    putLe16(block + 4, BLOCK_HEADER_BYTES);
    putLe16(block + 6, sequence);
    putLe16(block + 8, len);
    putLe16(block + 10, BLOCK_HEADER_BYTES);

    putLe32(table, TABLE_SIGNATURE);
    putLe16(table + 4, TABLE_BYTES_MIN);
    putLe16(table + 8, NCM_FRAME_OFFSET);
    putLe16(table + 10, frameLen);

    return len;
}

void ncm_parameters(uint8_t *out)
{
    memset(out, 0x00, NCM_PARAMETER_BYTES);
    putLe16(out, NCM_PARAMETER_BYTES);
    putLe16(out + 2, FORMAT_16BIT);

    // To the PC, then from it: size, divisor, remainder, alignment
    putLe32(out + 4, NCM_BLOCK_MAX);
    putLe16(out + 8, ALIGNMENT);
    putLe16(out + 12, ALIGNMENT);
    putLe32(out + 16, NCM_BLOCK_MAX);
    putLe16(out + 20, ALIGNMENT);
    putLe16(out + 24, ALIGNMENT);
    // out + 26: any number of frames in a block
}
