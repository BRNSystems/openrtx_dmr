/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/CPS/cps_io_fs.h"
#include "core/fs.h"
#include <errno.h>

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
static int writeAt(struct fsFile *file, const uint32_t offset,
                   const void *buf, const size_t len)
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

int cpsFs_writeContact(const contact_t *contact, const uint16_t pos)
{
    struct codeplug cp;

    int ret = openCodeplug(&cp, FS_O_READ | FS_O_WRITE);
    if (ret < 0)
        return ret;

    if (pos >= cp.header.ct_count)
        ret = -ENOENT;
    else
        ret = writeAt(cp.file, sizeof(cps_header_t) + (pos * sizeof(*contact)),
                      contact, sizeof(*contact));

    return closeWritten(&cp, ret);
}

int cpsFs_writeChannel(const channel_t *channel, const uint16_t pos)
{
    struct codeplug cp;

    int ret = openCodeplug(&cp, FS_O_READ | FS_O_WRITE);
    if (ret < 0)
        return ret;

    if (pos >= cp.header.ch_count)
        ret = -ENOENT;
    else
        ret = writeAt(cp.file,
                      channelsStart(&cp.header) + (pos * sizeof(*channel)),
                      channel, sizeof(*channel));

    return closeWritten(&cp, ret);
}

/*
 * Channels the bank at offset has room for: up to the next bank, or to the
 * end of the file for the last one, so a bank shrunk before can grow back.
 */
static int bankCapacity(struct codeplug *cp, const uint16_t pos,
                        const uint32_t offset, uint32_t *capacity)
{
    uint32_t end;
    int ret;

    if ((pos + 1) < cp->header.b_count) {
        ret = bankOffset(cp, pos + 1, &end);
    } else {
        ret = fs_size(cp->file);
        end = (uint32_t)ret;
    }
    if (ret < 0)
        return ret;

    const uint32_t start = offset + sizeof(bankHdr_t);
    *capacity = (end > start) ? (end - start) / sizeof(uint32_t) : 0;
    return 0;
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

    ret = bankOffset(&cp, pos, &offset);
    if (ret == 0)
        ret = bankCapacity(&cp, pos, offset, &capacity);
    // Banks are packed: one grows only into the room it has
    if ((ret == 0) && (bHeader->ch_count > capacity))
        ret = -ENOSPC;
    if (ret == 0)
        ret = writeAt(cp.file, offset, bHeader, sizeof(*bHeader));
    if (ret == 0)
        ret = writeAt(cp.file, offset + sizeof(*bHeader), channels,
                      bHeader->ch_count * sizeof(*channels));

    return closeWritten(&cp, ret);
}
