/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/userdb.h"
#include "core/crc.h"
#include "core/fs.h"
#include "core/utils.h"
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define USERDB_MAGIC 0x4244554FU ///< "OUDB", little endian.
#define USERDB_VERSION 1
#define RECORD_SIZE 24           ///< ID u24, callsign, name.
#define ID_SIZE 3
#define SCAN_BYTES 1024          ///< Read at once when all are read.
#define ID_MAX 0xFFFFFFU

/**
 * Header of the database file, little endian as both kinds of target.
 */
struct userdbHeader {
    uint32_t magic;      ///< USERDB_MAGIC.
    uint16_t version;    ///< USERDB_VERSION.
    uint16_t recordSize; ///< Bytes of a record, at least RECORD_SIZE.
    uint32_t count;      ///< Records, ascending by ID.
    uint16_t crc;        ///< CRC-16/CCITT of the fields above.
    uint16_t reserved;   ///< 0.
};

BUILD_ASSERT(sizeof(struct userdbHeader) == 16, userdbHeaderSize);
BUILD_ASSERT(RECORD_SIZE == (ID_SIZE + USERDB_CALL_SIZE + USERDB_NAME_SIZE),
             userdbRecordSize);

/**
 * The last answer, for a screen that asks again at every redraw.
 */
static struct {
    struct userdbEntry entry; ///< The user, when found.
    uint32_t generation;      ///< fs_generation() when asked.
    uint32_t id;              ///< ID asked.
    int ret;                  ///< Answer.
    bool valid;               ///< An answer is remembered.
} last;

static bool headerValid(const struct userdbHeader *header, const int fileSize)
{
    const size_t crcBytes = offsetof(struct userdbHeader, crc);

    if ((header->magic != USERDB_MAGIC) || (header->version != USERDB_VERSION)
        || (header->recordSize < RECORD_SIZE)
        || (crc_ccitt(header, crcBytes) != header->crc)
        || (fileSize < (int)sizeof(*header)))
        return false;

    const uint32_t records = ((uint32_t)fileSize - sizeof(*header))
                           / header->recordSize;
    const uint32_t expected = sizeof(*header) + (records * header->recordSize);

    return (records == header->count) && (expected == (uint32_t)fileSize);
}

static void entryOf(const uint8_t *record, struct userdbEntry *entry)
{
    const uint8_t *call = record + ID_SIZE;
    const uint8_t *name = call + USERDB_CALL_SIZE;

    entry->id = record[0] | (record[1] << 8) | ((uint32_t)record[2] << 16);
    memcpy(entry->callsign, call, USERDB_CALL_SIZE);
    entry->callsign[USERDB_CALL_SIZE] = '\0';
    memcpy(entry->name, name, USERDB_NAME_SIZE);
    entry->name[USERDB_NAME_SIZE] = '\0';
}

/*
 * Binary search of the records, ascending by ID.
 */
static int search(struct fsFile *file, const struct userdbHeader *header,
                  const uint32_t id, struct userdbEntry *entry)
{
    uint8_t record[RECORD_SIZE];
    uint32_t low = 0;
    uint32_t high = header->count;

    while (low < high) {
        const uint32_t mid = low + ((high - low) / 2);
        const uint32_t offset = sizeof(*header) + (mid * header->recordSize);

        if ((fs_seek(file, offset) < 0)
            || (fs_read(file, record, sizeof(record)) != (int)sizeof(record)))
            return -EIO;

        entryOf(record, entry);
        if (entry->id == id)
            return 0;

        if (entry->id < id)
            low = mid + 1;
        else
            high = mid;
    }

    return -ENOENT;
}

/*
 * Open the database at its first record.
 */
static int openDatabase(struct fsFile **file, struct userdbHeader *header)
{
    int ret = fs_open(file, USERDB_PATH, FS_O_READ);
    if (ret < 0)
        return ((ret == -ENOENT) || (ret == -ENODEV)) ? -ENODEV : ret;

    ret = fs_read(*file, header, sizeof(*header));
    if ((ret == (int)sizeof(*header)) && headerValid(header, fs_size(*file)))
        return 0;

    fs_close(*file);
    return -EIO;
}

static int find(const uint32_t id, struct userdbEntry *entry)
{
    struct userdbHeader header;
    struct fsFile *file;

    int ret = openDatabase(&file, &header);
    if (ret < 0)
        return ret;

    ret = search(file, &header, id, entry);
    fs_close(file);
    return ret;
}

/*
 * Read all records, a block at a time.
 */
static int scan(struct fsFile *file, const struct userdbHeader *header,
                const char *callsign, uint8_t *block, uint32_t *id)
{
    const uint32_t perBlock = SCAN_BYTES / header->recordSize;
    struct userdbEntry entry;
    bool found = false;

    for (uint32_t done = 0; done < header->count;) {
        uint32_t records = header->count - done;
        if (records > perBlock)
            records = perBlock;

        const int bytes = (int)(records * header->recordSize);
        if (fs_read(file, block, bytes) != bytes)
            return -EIO;

        for (uint32_t i = 0; i < records; i++) {
            entryOf(block + (i * header->recordSize), &entry);
            if (strcasecmp(entry.callsign, callsign) != 0)
                continue;
            if (found)
                return -EEXIST;
            *id = entry.id;
            found = true;
        }
        done += records;
    }

    return found ? 0 : -ENOENT;
}

int userdb_findCallsign(const char *callsign, uint32_t *id)
{
    struct userdbHeader header;
    struct fsFile *file;

    int ret = openDatabase(&file, &header);
    if (ret < 0)
        return ret;

    uint8_t *block = NULL;
    if (header.recordSize > SCAN_BYTES)
        ret = -EIO;
    else
        block = malloc(SCAN_BYTES);
    if (block != NULL)
        ret = scan(file, &header, callsign, block, id);
    else if (ret == 0)
        ret = -ENOMEM;

    free(block);
    fs_close(file);
    return ret;
}

int userdb_lookup(const uint32_t id, struct userdbEntry *entry)
{
    const uint32_t generation = fs_generation();

    if (!last.valid || (last.id != id) || (last.generation != generation)) {
        last.ret = ((id == 0) || (id > ID_MAX)) ? -ENOENT :
                                                  find(id, &last.entry);
        last.id = id;
        last.generation = generation;
        last.valid = true;
    }

    if (last.ret == 0)
        *entry = last.entry;

    return last.ret;
}
