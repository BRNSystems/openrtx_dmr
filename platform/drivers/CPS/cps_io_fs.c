/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/CPS/cps_io_fs.h"
#include "core/fs.h"
#include <errno.h>
#include <string.h>
#include <stdint.h>

#define CPS_FS_MOVE_CHUNK 128 ///< Bytes moved at a time to open a gap.

/**
 * Record tables of the file.
 */
enum recordTable {
    TABLE_CONTACTS = 0, ///< contact_t records.
    TABLE_CHANNELS,     ///< channel_t records.
    TABLE_BANKS,        ///< Bank offsets.
};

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

    int ret = openCodeplug(&cp, FS_O_READ);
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

    int ret = openCodeplug(&cp, FS_O_READ);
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

    int ret = openCodeplug(&cp, FS_O_READ);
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

    int ret = openCodeplug(&cp, FS_O_READ);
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
 * Close a file written to: the data is in the file once it is closed.
 */
static int closeWritten(struct codeplug *cp, const int ret)
{
    int closed = fs_close(cp->file);
    return (ret < 0) ? ret : closed;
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
                        const enum recordTable table)
{
    int ret = openGap(cp->file, offset, len);
    if (ret < 0)
        return ret;

    ret = writeAt(cp->file, offset, record, len);
    if (ret < 0)
        return ret;

    switch (table) {
        case TABLE_CONTACTS:
            cp->header.ct_count++;
            break;
        case TABLE_CHANNELS:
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

int cpsFs_writeContact(const contact_t *contact, const uint16_t pos)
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
                           TABLE_CONTACTS);
    else
        ret = writeAt(cp.file, offset, contact, sizeof(*contact));

    return closeWritten(&cp, ret);
}

int cpsFs_writeChannel(const channel_t *channel, const uint16_t pos)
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
                           TABLE_CHANNELS);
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
    return insertRecord(cp, tableEnd, &rel, sizeof(rel), TABLE_BANKS);
}

int cpsFs_writeBank(const bankHdr_t *bHeader, const uint32_t *channels,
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
