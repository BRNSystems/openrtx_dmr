/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/CPS/cps_io_fs.h"
#include "core/fs.h"
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>

#define CPS_FS_MOVE_CHUNK 128 ///< Bytes moved at a time to open a gap.
#define TABLE_PATH CPS_FS_DIR "/table.tmp"  ///< Table of a batch.
#define NEW_PATH CPS_FS_DIR "/codeplug.tmp" ///< Codeplug of a batch.
#define OFFSETS_STEP 32 ///< Bank offsets are allocated this many at a time.

/*
 * RTXC layout, as cps_io_libc.c reads and writes it: the header, the
 * contacts, the channels, one 32-bit offset per bank, then the banks, each
 * a bankHdr_t and its 32-bit channel indices. A bank's offset counts from
 * the end of the offsets.
 */

/**
 * The codeplug file, open, with its header.
 */
struct codeplug {
    struct fsFile *file; ///< The open file.
    cps_header_t header; ///< Its header, checked.
};

static int openCodeplug(struct codeplug *cp, const uint8_t flags)
{
    int ret = fs_open(&cp->file, CPS_FS_CODEPLUG, flags);
    if (ret < 0)
        return ret;

    ret = fs_read(cp->file, &cp->header, sizeof(cp->header));
    if (ret >= 0) {
        const uint16_t major = cp->header.version_number >> 8;
        const uint16_t minor = cp->header.version_number & 0xFF;

        if (((size_t)ret != sizeof(cp->header))
            || (cp->header.magic != CPS_MAGIC) || (major != CPS_VERSION_MAJOR)
            || (minor > CPS_VERSION_MINOR))
            ret = -EINVAL;
    }

    if (ret < 0) {
        fs_close(cp->file);
        return ret;
    }

    return 0;
}

/**
 * Many records of one table on their way to the file: they go to TABLE_PATH
 * in the order of their positions, with the records between them copied from
 * the old file. At the end the new codeplug is put together at NEW_PATH.
 */
struct batch {
    struct codeplug old;  ///< The codeplug as it is, open for reading.
    struct fsFile *table; ///< The new table, NULL before the first record.
    uint32_t *offsets;    ///< Banks only: offset of each in the table.
    uint32_t tableBytes;  ///< Bytes in the new table.
    int ret;              ///< First error: nothing is written after it.
    enum cpsTable kind;   ///< The table written.
    uint16_t next;        ///< Records in the new table.
    uint8_t chunk[CPS_FS_MOVE_CHUNK]; ///< Bytes copied at a time.
};

static pthread_mutex_t writeLock = PTHREAD_MUTEX_INITIALIZER;
static struct batch *batch;  ///< The batch under way.
static pthread_t batchOwner; ///< The thread of the last batch.
static bool batchActive;     ///< A batch is under way.

static int settleBatch(const enum cpsTable kind, const uint16_t pos);

/*
 * Read len bytes at offset; a short read is a record past the end.
 */
static int readAt(struct fsFile *file, const uint32_t offset, void *buf,
                  const size_t len)
{
    int ret = fs_seek(file, offset);
    if (ret < 0)
        return ret;

    ret = fs_read(file, buf, len);
    if (ret < 0)
        return ret;

    return ((size_t)ret == len) ? 0 : -ENOENT;
}

static uint32_t channelsStart(const cps_header_t *header)
{
    return sizeof(cps_header_t) + (header->ct_count * sizeof(contact_t));
}

static uint32_t banksStart(const cps_header_t *header)
{
    return channelsStart(header) + (header->ch_count * sizeof(channel_t));
}

/*
 * Offset in the file of the header of bank pos.
 */
static int bankOffset(struct codeplug *cp, const uint16_t pos, uint32_t *offset)
{
    uint32_t rel;

    if (pos >= cp->header.b_count)
        return -ENOENT;

    const uint32_t table = banksStart(&cp->header);
    int ret = readAt(cp->file, table + (pos * sizeof(uint32_t)), &rel,
                     sizeof(rel));
    if (ret < 0)
        return ret;

    *offset = table + (cp->header.b_count * sizeof(uint32_t)) + rel;
    return 0;
}

int cpsFs_check(void)
{
    struct codeplug cp;

    int ret = openCodeplug(&cp, FS_O_READ);
    if (ret < 0)
        return ret;

    return fs_close(cp.file);
}

int cpsFs_readContact(contact_t *contact, const uint16_t pos)
{
    struct codeplug cp;

    int ret = settleBatch(CPS_TABLE_CONTACTS, pos);
    if (ret < 0)
        return ret;

    ret = openCodeplug(&cp, FS_O_READ);
    if (ret < 0)
        return ret;

    if (pos >= cp.header.ct_count)
        ret = -ENOENT;
    else
        ret = readAt(cp.file, sizeof(cps_header_t) + (pos * sizeof(*contact)),
                     contact, sizeof(*contact));

    fs_close(cp.file);

    if ((ret == 0) && (contact->name[0] == '\0'))
        ret = -ENOENT;

    return ret;
}

int cpsFs_readChannel(channel_t *channel, const uint16_t pos)
{
    struct codeplug cp;

    int ret = settleBatch(CPS_TABLE_CHANNELS, pos);
    if (ret < 0)
        return ret;

    ret = openCodeplug(&cp, FS_O_READ);
    if (ret < 0)
        return ret;

    if (pos >= cp.header.ch_count)
        ret = -ENOENT;
    else
        ret = readAt(cp.file,
                     channelsStart(&cp.header) + (pos * sizeof(*channel)),
                     channel, sizeof(*channel));

    fs_close(cp.file);

    if ((ret == 0) && (channel->name[0] == '\0'))
        ret = -ENOENT;

    return ret;
}

int cpsFs_readBankHeader(bankHdr_t *bHeader, const uint16_t pos)
{
    struct codeplug cp;
    uint32_t offset;

    int ret = settleBatch(CPS_TABLE_BANKS, pos);
    if (ret < 0)
        return ret;

    ret = openCodeplug(&cp, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = bankOffset(&cp, pos, &offset);
    if (ret == 0)
        ret = readAt(cp.file, offset, bHeader, sizeof(*bHeader));

    fs_close(cp.file);

    if ((ret == 0) && (bHeader->name[0] == '\0'))
        ret = -ENOENT;

    return ret;
}

int cpsFs_readBankData(const uint16_t bankPos, const uint16_t pos)
{
    struct codeplug cp;
    bankHdr_t bHeader;
    uint32_t offset;
    uint32_t channel;

    int ret = settleBatch(CPS_TABLE_BANKS, bankPos);
    if (ret < 0)
        return ret;

    ret = openCodeplug(&cp, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = bankOffset(&cp, bankPos, &offset);
    if (ret == 0)
        ret = readAt(cp.file, offset, &bHeader, sizeof(bHeader));
    if ((ret == 0) && (pos >= bHeader.ch_count))
        ret = -ENOENT;
    if (ret == 0)
        ret = readAt(cp.file,
                     offset + sizeof(bHeader) + (pos * sizeof(channel)),
                     &channel, sizeof(channel));

    fs_close(cp.file);

    return (ret < 0) ? ret : (int)channel;
}

int cpsFs_readRxGroup(const uint16_t pos, uint32_t *ids, const size_t maxIds)
{
    struct fsFile *file;
    uint32_t record[CPS_FS_RXGROUP_MAX];

    if (pos == 0)
        return -ENOENT;

    int ret = fs_open(&file, CPS_FS_RXGROUPS, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = readAt(file, (pos - 1) * sizeof(record), record, sizeof(record));
    fs_close(file);
    if (ret < 0)
        return ret;

    size_t count = 0;
    while ((count < CPS_FS_RXGROUP_MAX) && (count < maxIds)
           && (record[count] != 0)) {
        ids[count] = record[count];
        count++;
    }

    return (int)count;
}

/*
 * Write len bytes at offset of a file opened for writing.
 */
static int writeAt(struct fsFile *file, const uint32_t offset, const void *buf,
                   const size_t len)
{
    int ret = fs_seek(file, offset);
    if (ret < 0)
        return ret;

    ret = fs_write(file, buf, len);
    if (ret < 0)
        return ret;

    return ((size_t)ret == len) ? 0 : -EIO;
}

/*
 * Close a file written to: the data is in the file once it is closed. After
 * an error the file stays as it was, not with the half that was written.
 */
static int closeWritten(struct codeplug *cp, const int ret)
{
    if (ret == 0)
        return fs_close(cp->file);

    fs_discard(cp->file);
    return ret;
}

int cpsFs_writeRxGroup(const uint16_t pos, const uint32_t *ids,
                       const size_t count)
{
    struct fsFile *file;
    uint32_t record[CPS_FS_RXGROUP_MAX] = { 0 };

    if (pos == 0)
        return -EINVAL;
    if (count > CPS_FS_RXGROUP_MAX)
        return -ENOSPC;

    memcpy(record, ids, count * sizeof(*ids));

    int ret = fs_open(&file, CPS_FS_RXGROUPS, FS_O_WRITE | FS_O_CREATE);
    if (ret < 0)
        return ret;

    // Past the end the file system fills the gap with zeros: empty lists
    ret = writeAt(file, (pos - 1) * sizeof(record), record, sizeof(record));
    const int closed = fs_close(file);

    return (ret < 0) ? ret : closed;
}

int cpsFs_slots(struct cpsSlots *slots)
{
    struct codeplug cp;

    int ret = openCodeplug(&cp, FS_O_READ);
    if (ret < 0)
        return ret;

    slots->contacts = cp.header.ct_count;
    slots->channels = cp.header.ch_count;
    slots->banks = cp.header.b_count;
    return fs_close(cp.file);
}

int cpsFs_findChannel(const char *name)
{
    struct codeplug cp;
    channel_t channel;
    int found = -ENOENT;

    if (name[0] == '\0')
        return -ENOENT;

    int ret = openCodeplug(&cp, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = fs_seek(cp.file, channelsStart(&cp.header));
    for (uint16_t i = 0;
         (ret >= 0) && (found < 0) && (i < cp.header.ch_count); i++) {
        ret = fs_read(cp.file, &channel, sizeof(channel));
        if ((ret >= 0) && ((size_t)ret != sizeof(channel)))
            ret = -EINVAL;
        else if ((ret >= 0)
                 && (strncasecmp(channel.name, name, CPS_STR_SIZE) == 0))
            found = i;
    }

    fs_close(cp.file);
    return (ret < 0) ? ret : found;
}

/**
 * A record of any table.
 */
union record {
    contact_t contact;
    channel_t channel;
    bankHdr_t bank;
};

/*
 * Read the record at pos, which is in the table. The records of a table but
 * the banks follow one another: only the first has to be looked up.
 */
static int nextRecord(struct codeplug *cp, const enum cpsTable table,
                      const uint16_t pos, const bool first, union record *rec)
{
    size_t size = sizeof(rec->bank);
    uint32_t offset = 0;
    int ret = 0;

    switch (table) {
        case CPS_TABLE_CONTACTS:
            size = sizeof(rec->contact);
            offset = sizeof(cps_header_t) + (pos * size);
            break;
        case CPS_TABLE_CHANNELS:
            size = sizeof(rec->channel);
            offset = channelsStart(&cp->header) + (pos * size);
            break;
        default:
            ret = bankOffset(cp, pos, &offset);
            break;
    }

    if ((ret == 0) && (first || (table == CPS_TABLE_BANKS)))
        ret = fs_seek(cp->file, offset);
    if (ret >= 0)
        ret = fs_read(cp->file, rec, size);
    if (ret < 0)
        return ret;

    return ((size_t)ret == size) ? 0 : -EINVAL;
}

static bool recordMatches(const struct cpsMatch *match,
                          const enum cpsTable table, const union record *rec)
{
    switch (table) {
        case CPS_TABLE_CONTACTS:
            return cps_matches(match, rec->contact.name, &rec->contact);
        case CPS_TABLE_CHANNELS:
            return cps_matches(match, rec->channel.name, NULL);
        default:
            return cps_matches(match, rec->bank.name, NULL);
    }
}

int cpsFs_find(const enum cpsTable table, const struct cpsMatch *match,
               uint16_t *pos, const uint16_t count)
{
    struct codeplug cp;
    union record rec;
    uint16_t end;
    int found = -EAGAIN;

    int ret = openCodeplug(&cp, FS_O_READ);
    if (ret < 0)
        return ret;

    if (table == CPS_TABLE_CONTACTS)
        end = cp.header.ct_count;
    else if (table == CPS_TABLE_CHANNELS)
        end = cp.header.ch_count;
    else
        end = cp.header.b_count;

    for (uint16_t i = 0; (i < count) && (*pos < end) && (found < 0); i++) {
        ret = nextRecord(&cp, table, *pos, i == 0, &rec);
        if (ret < 0)
            break;
        if (recordMatches(match, table, &rec))
            found = *pos;
        *pos += 1;
    }

    fs_close(cp.file);
    if (ret < 0)
        return ret;
    if ((found < 0) && (*pos >= end))
        return -ENOENT;

    return found;
}

/*
 * Move the bytes from offset to the end of the file len bytes further, the
 * last ones first, leaving a gap of len bytes at offset.
 */
static int openGap(struct fsFile *file, const uint32_t offset,
                   const uint32_t len)
{
    uint8_t buf[CPS_FS_MOVE_CHUNK];

    int ret = fs_size(file);
    if (ret < 0)
        return ret;

    uint32_t end = (uint32_t)ret;
    ret = 0;
    while ((ret == 0) && (end > offset)) {
        uint32_t count = end - offset;
        if (count > sizeof(buf))
            count = sizeof(buf);

        end -= count;
        ret = readAt(file, end, buf, count);
        if (ret == 0)
            ret = writeAt(file, end + len, buf, count);
    }

    return ret;
}

/*
 * Insert a record at offset and count it in the header.
 */
static int insertRecord(struct codeplug *cp, const uint32_t offset,
                        const void *record, const size_t len,
                        const enum cpsTable table)
{
    int ret = openGap(cp->file, offset, len);
    if (ret < 0)
        return ret;

    ret = writeAt(cp->file, offset, record, len);
    if (ret < 0)
        return ret;

    switch (table) {
        case CPS_TABLE_CONTACTS:
            cp->header.ct_count++;
            break;
        case CPS_TABLE_CHANNELS:
            cp->header.ch_count++;
            break;
        default:
            cp->header.b_count++;
            break;
    }

    return writeAt(cp->file, 0, &cp->header, sizeof(cp->header));
}

int cpsFs_create(void)
{
    struct fsFile *file;
    const cps_header_t header = {
        .magic = CPS_MAGIC,
        .version_number = CPS_VERSION_NUMBER,
    };

    int ret = fs_mkdir(CPS_FS_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    ret = fs_open(&file, CPS_FS_CODEPLUG, FS_O_WRITE | FS_O_CREATE | FS_O_EXCL);
    if (ret < 0)
        return ret;

    ret = fs_write(file, &header, sizeof(header));
    if ((ret >= 0) && ((size_t)ret != sizeof(header)))
        ret = -EIO;

    int closed = fs_close(file);
    return (ret < 0) ? ret : closed;
}

static int writeContact(const contact_t *contact, const uint16_t pos)
{
    struct codeplug cp;

    int ret = openCodeplug(&cp, FS_O_READ | FS_O_WRITE);
    if (ret < 0)
        return ret;

    const uint32_t offset = sizeof(cps_header_t) + (pos * sizeof(*contact));
    if (pos > cp.header.ct_count)
        ret = -ENOENT;
    else if (pos == cp.header.ct_count)
        ret = insertRecord(&cp, offset, contact, sizeof(*contact),
                           CPS_TABLE_CONTACTS);
    else
        ret = writeAt(cp.file, offset, contact, sizeof(*contact));

    return closeWritten(&cp, ret);
}

static int writeChannel(const channel_t *channel, const uint16_t pos)
{
    struct codeplug cp;

    int ret = openCodeplug(&cp, FS_O_READ | FS_O_WRITE);
    if (ret < 0)
        return ret;

    const uint32_t offset = channelsStart(&cp.header)
                          + (pos * sizeof(*channel));
    if (pos > cp.header.ch_count)
        ret = -ENOENT;
    else if (pos == cp.header.ch_count)
        ret = insertRecord(&cp, offset, channel, sizeof(*channel),
                           CPS_TABLE_CHANNELS);
    else
        ret = writeAt(cp.file, offset, channel, sizeof(*channel));

    return closeWritten(&cp, ret);
}

/*
 * Channels the bank at offset has room for: up to the next bank. The last
 * one grows into the end of the file, so it has room for any count.
 */
static int bankCapacity(struct codeplug *cp, const uint16_t pos,
                        const uint32_t offset, uint32_t *capacity)
{
    uint32_t end;

    if ((pos + 1) >= cp->header.b_count) {
        *capacity = UINT32_MAX;
        return 0;
    }

    int ret = bankOffset(cp, pos + 1, &end);
    if (ret < 0)
        return ret;

    const uint32_t start = offset + sizeof(bankHdr_t);
    *capacity = (end > start) ? (end - start) / sizeof(uint32_t) : 0;
    return 0;
}

/*
 * Make room for extra more channels after the room of bank pos, moving
 * the banks after it.
 */
static int growBank(struct codeplug *cp, const uint16_t pos,
                    const uint32_t offset, const uint32_t capacity,
                    const uint32_t extra)
{
    const uint32_t table = banksStart(&cp->header);
    const uint32_t len = extra * sizeof(uint32_t);
    const uint32_t gap = offset + sizeof(bankHdr_t)
                       + (capacity * sizeof(uint32_t));

    int ret = openGap(cp->file, gap, len);
    for (uint16_t i = pos + 1; (ret == 0) && (i < cp->header.b_count); i++) {
        uint32_t rel;
        const uint32_t entry = table + (i * sizeof(uint32_t));

        ret = readAt(cp->file, entry, &rel, sizeof(rel));
        rel += len;
        if (ret == 0)
            ret = writeAt(cp->file, entry, &rel, sizeof(rel));
    }

    return ret;
}

/*
 * Append an empty bank: an offset at the end of the table, pointing at the
 * end of the file, where the bank is then written.
 */
static int appendBank(struct codeplug *cp)
{
    const uint32_t table = banksStart(&cp->header);
    const uint32_t tableEnd = table + (cp->header.b_count * sizeof(uint32_t));

    int ret = fs_size(cp->file);
    if (ret < 0)
        return ret;

    const uint32_t rel = (uint32_t)ret - tableEnd;
    return insertRecord(cp, tableEnd, &rel, sizeof(rel), CPS_TABLE_BANKS);
}

static int writeBank(const bankHdr_t *bHeader, const uint32_t *channels,
                     const uint16_t pos)
{
    struct codeplug cp;
    uint32_t offset;
    uint32_t capacity;

    int ret = openCodeplug(&cp, FS_O_READ | FS_O_WRITE);
    if (ret < 0)
        return ret;

    if (pos == cp.header.b_count)
        ret = appendBank(&cp);
    if (ret == 0)
        ret = bankOffset(&cp, pos, &offset);
    if (ret == 0)
        ret = bankCapacity(&cp, pos, offset, &capacity);
    if ((ret == 0) && (bHeader->ch_count > capacity))
        ret = growBank(&cp, pos, offset, capacity,
                       bHeader->ch_count - capacity);
    if (ret == 0)
        ret = writeAt(cp.file, offset, bHeader, sizeof(*bHeader));
    if (ret == 0)
        ret = writeAt(cp.file, offset + sizeof(*bHeader), channels,
                      bHeader->ch_count * sizeof(*channels));

    return closeWritten(&cp, ret);
}

/*
 * Batches. Only the owner of a batch changes the variables below while it
 * is active, so that it reads them without the lock, and any other thread
 * sees at worst that the batch is not its own.
 */

static bool ownBatch(void)
{
    return batchActive && pthread_equal(batchOwner, pthread_self());
}

/*
 * Copy len bytes from offset of a file to the end of another.
 */
static int copyBytes(struct batch *b, struct fsFile *from,
                     const uint32_t offset, uint32_t len, struct fsFile *to)
{
    int ret = fs_seek(from, offset);

    while ((ret >= 0) && (len > 0)) {
        const size_t count = (len < sizeof(b->chunk)) ? len : sizeof(b->chunk);

        ret = fs_read(from, b->chunk, count);
        if ((ret >= 0) && ((size_t)ret != count))
            ret = -EIO;
        if (ret >= 0)
            ret = fs_write(to, b->chunk, count);
        if ((ret >= 0) && ((size_t)ret != count))
            ret = -EIO;
        len -= count;
    }

    return (ret < 0) ? ret : 0;
}

static uint16_t oldCount(const struct batch *b)
{
    switch (b->kind) {
        case CPS_TABLE_CONTACTS:
            return b->old.header.ct_count;
        case CPS_TABLE_CHANNELS:
            return b->old.header.ch_count;
        default:
            return b->old.header.b_count;
    }
}

/*
 * Note where the next bank starts in the new table.
 */
static int noteBank(struct batch *b)
{
    if ((b->next % OFFSETS_STEP) == 0) {
        const size_t count = (size_t)b->next + OFFSETS_STEP;
        uint32_t *grown = realloc(b->offsets, count * sizeof(uint32_t));
        if (grown == NULL)
            return -ENOMEM;
        b->offsets = grown;
    }

    b->offsets[b->next] = b->tableBytes;
    return 0;
}

static int copyBank(struct batch *b)
{
    bankHdr_t header;
    uint32_t offset;

    int ret = bankOffset(&b->old, b->next, &offset);
    if (ret == 0)
        ret = readAt(b->old.file, offset, &header, sizeof(header));
    if (ret == 0)
        ret = noteBank(b);
    if (ret < 0)
        return ret;

    const uint32_t len = sizeof(header) + (header.ch_count * sizeof(uint32_t));
    b->tableBytes += len;
    return copyBytes(b, b->old.file, offset, len, b->table);
}

/*
 * Copy the old records from the next one up to, not including, pos.
 */
static int copyRecords(struct batch *b, const uint16_t pos)
{
    int ret = 0;

    if (b->kind == CPS_TABLE_BANKS) {
        while ((ret == 0) && (b->next < pos)) {
            ret = copyBank(b);
            if (ret == 0)
                b->next++;
        }
        return ret;
    }

    if (b->next >= pos)
        return 0;

    const bool contacts = (b->kind == CPS_TABLE_CONTACTS);
    const uint32_t start = contacts ? sizeof(cps_header_t) :
                                      channelsStart(&b->old.header);
    const uint32_t size = contacts ? sizeof(contact_t) : sizeof(channel_t);
    const uint32_t len = (pos - b->next) * size;

    ret = copyBytes(b, b->old.file, start + (b->next * size), len, b->table);
    b->tableBytes += len;
    b->next = pos;
    return ret;
}

/*
 * One table of the new codeplug: the gathered one, or the bytes of the old
 * file from offset.
 */
static int putTable(struct batch *b, const enum cpsTable kind,
                    const uint32_t offset, const uint32_t len,
                    struct fsFile *out)
{
    if (kind == b->kind)
        return copyBytes(b, b->table, 0, b->tableBytes, out);

    return copyBytes(b, b->old.file, offset, len, out);
}

static int putCodeplug(struct batch *b, struct fsFile *out)
{
    const cps_header_t *old = &b->old.header;
    const uint32_t channels = channelsStart(old);
    const uint32_t banks = banksStart(old);
    cps_header_t header = *old;

    switch (b->kind) {
        case CPS_TABLE_CONTACTS:
            header.ct_count = b->next;
            break;
        case CPS_TABLE_CHANNELS:
            header.ch_count = b->next;
            break;
        default:
            header.b_count = b->next;
            break;
    }

    const int size = fs_size(b->old.file);
    int ret = (size < 0) ? size : writeAt(out, 0, &header, sizeof(header));
    if (ret == 0)
        ret = putTable(b, CPS_TABLE_CONTACTS, sizeof(header),
                       channels - sizeof(header), out);
    if (ret == 0)
        ret = putTable(b, CPS_TABLE_CHANNELS, channels, banks - channels, out);
    if ((ret == 0) && (b->kind == CPS_TABLE_BANKS) && (b->next > 0)) {
        const size_t len = b->next * sizeof(uint32_t);
        ret = fs_write(out, b->offsets, len);
        if (ret >= 0)
            ret = ((size_t)ret == len) ? 0 : -EIO;
    }
    if (ret == 0)
        ret = putTable(b, CPS_TABLE_BANKS, banks, (uint32_t)size - banks, out);

    return ret;
}

/*
 * Write the new codeplug from the gathered table and take it into use.
 */
static int finishTable(struct batch *b)
{
    struct fsFile *out;

    int ret = copyRecords(b, oldCount(b));
    const int closed = fs_close(b->table);
    b->table = NULL;
    if (ret == 0)
        ret = closed;
    if (ret == 0)
        ret = fs_open(&b->table, TABLE_PATH, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = fs_open(&out, NEW_PATH, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret == 0) {
        ret = putCodeplug(b, out);
        const int outClosed = fs_close(out);
        if (ret == 0)
            ret = outClosed;
    }

    fs_close(b->table);
    b->table = NULL;
    fs_close(b->old.file);
    b->old.file = NULL;
    if (ret == 0)
        ret = fs_rename(NEW_PATH, CPS_FS_CODEPLUG);

    return ret;
}

/*
 * What was gathered goes to the codeplug, then the batch begins again: for
 * a step back to a record already gathered.
 */
static int restartBatch(struct batch *b)
{
    b->ret = finishTable(b);
    if (b->ret == 0) {
        b->ret = openCodeplug(&b->old, FS_O_READ);
        if (b->ret < 0)
            b->old.file = NULL;
    }

    b->tableBytes = 0;
    b->next = 0;
    return b->ret;
}

/*
 * Before the owner of a batch reads a record: one it gathered must be in
 * the codeplug.
 */
static int settleBatch(const enum cpsTable kind, const uint16_t pos)
{
    if (!ownBatch() || (kind != batch->kind) || (batch->table == NULL)
        || (pos >= batch->next))
        return 0;

    return restartBatch(batch);
}

/*
 * Make the new table ready for the record at pos.
 */
static int seekRecord(struct batch *b, const uint16_t pos)
{
    if (b->ret < 0)
        return b->ret;
    if ((b->table != NULL) && (pos < b->next) && (restartBatch(b) < 0))
        return b->ret;
    if ((pos > oldCount(b)) && (pos > b->next))
        return -ENOENT;

    if (b->table == NULL)
        b->ret = fs_open(&b->table, TABLE_PATH,
                         FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (b->ret == 0)
        b->ret = copyRecords(b, pos);

    return b->ret;
}

static int putBytes(struct batch *b, const void *buf, const size_t len)
{
    const int ret = fs_write(b->table, buf, len);

    if (ret < 0)
        b->ret = ret;
    else if ((size_t)ret != len)
        b->ret = -EIO;
    b->tableBytes += len;

    return b->ret;
}

static int batchRecord(struct batch *b, const void *record, const size_t len,
                       const uint16_t pos)
{
    int ret = seekRecord(b, pos);
    if (ret == 0)
        ret = putBytes(b, record, len);
    if (ret == 0)
        b->next++;

    return ret;
}

static int batchBank(struct batch *b, const bankHdr_t *header,
                     const uint32_t *channels, const uint16_t pos)
{
    int ret = seekRecord(b, pos);
    if (ret < 0)
        return ret;

    b->ret = noteBank(b);
    if (b->ret == 0)
        putBytes(b, header, sizeof(*header));
    if ((b->ret == 0) && (header->ch_count > 0))
        putBytes(b, channels, header->ch_count * sizeof(*channels));
    if (b->ret == 0)
        b->next++;

    return b->ret;
}

/*
 * Before a single write: 0 with writeLock taken, or -EBUSY during the batch
 * of another thread.
 */
static int lockWrite(void)
{
    pthread_mutex_lock(&writeLock);
    if (!batchActive)
        return 0;

    pthread_mutex_unlock(&writeLock);
    return -EBUSY;
}

int cpsFs_writeContact(const contact_t *contact, const uint16_t pos)
{
    if (ownBatch() && (batch->kind == CPS_TABLE_CONTACTS))
        return batchRecord(batch, contact, sizeof(*contact), pos);

    int ret = lockWrite();
    if (ret < 0)
        return ret;

    ret = writeContact(contact, pos);
    pthread_mutex_unlock(&writeLock);
    return ret;
}

int cpsFs_writeChannel(const channel_t *channel, const uint16_t pos)
{
    if (ownBatch() && (batch->kind == CPS_TABLE_CHANNELS))
        return batchRecord(batch, channel, sizeof(*channel), pos);

    int ret = lockWrite();
    if (ret < 0)
        return ret;

    ret = writeChannel(channel, pos);
    pthread_mutex_unlock(&writeLock);
    return ret;
}

int cpsFs_writeBank(const bankHdr_t *bHeader, const uint32_t *channels,
                    const uint16_t pos)
{
    if (ownBatch() && (batch->kind == CPS_TABLE_BANKS))
        return batchBank(batch, bHeader, channels, pos);

    int ret = lockWrite();
    if (ret < 0)
        return ret;

    ret = writeBank(bHeader, channels, pos);
    pthread_mutex_unlock(&writeLock);
    return ret;
}

int cpsFs_beginBatch(const enum cpsTable table)
{
    int ret = lockWrite();
    if (ret < 0)
        return ret;

    struct batch *b = calloc(1, sizeof(*b));
    ret = (b == NULL) ? -ENOMEM : openCodeplug(&b->old, FS_O_READ);
    if (ret == 0) {
        b->kind = table;
        batchOwner = pthread_self();
        batch = b;
        batchActive = true;
    } else {
        free(b);
    }

    pthread_mutex_unlock(&writeLock);
    return ret;
}

int cpsFs_endBatch(void)
{
    if (!ownBatch())
        return -EINVAL;

    struct batch *b = batch;
    if ((b->ret == 0) && (b->table != NULL))
        b->ret = finishTable(b);
    const int ret = b->ret;

    if (b->table != NULL)
        fs_close(b->table);
    if (b->old.file != NULL)
        fs_close(b->old.file);
    fs_remove(TABLE_PATH);
    if (ret < 0)
        fs_remove(NEW_PATH);

    pthread_mutex_lock(&writeLock);
    batchActive = false;
    batch = NULL;
    pthread_mutex_unlock(&writeLock);

    free(b->offsets);
    free(b);
    return ret;
}
