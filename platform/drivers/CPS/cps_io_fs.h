/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPS_IO_FS_H
#define CPS_IO_FS_H

#include "core/cps.h"
#include "interfaces/cps_io.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The codeplug as files on the flash file system (core/fs.h), for a radio
 * whose codeplug was migrated there (docs/specs/flash-files.md): the RTXC
 * format of cps_io_libc.c in CPS_FS_CODEPLUG, and the DMR RX group lists,
 * which RTXC has no place for, in CPS_FS_RXGROUPS. A target's own cps_io
 * driver calls these once cpsFs_check() succeeds.
 *
 * Every call opens and closes the file, so nothing stays open: the file
 * may be replaced from the PC, and the volume may be unmounted, at any
 * time. A record whose name is empty is an unused slot, reported as
 * missing: the migration keeps the indices of the radio's own layout.
 */

#define CPS_FS_DIR "/cps"                    ///< Directory of the files.
#define CPS_FS_CODEPLUG "/cps/codeplug.rtxc" ///< Channels, contacts, zones.
#define CPS_FS_RXGROUPS "/cps/rxgroups.bin"  ///< DMR RX group lists.
#define CPS_FS_RXGROUP_MAX 32                ///< DMR IDs in an RX group record.

/**
 * Check that CPS_FS_CODEPLUG exists and has a valid RTXC header.
 *
 * @return 0 if it does, -ENOENT without the file, -EINVAL with a bad
 * header, or the error of the file system.
 */
int cpsFs_check(void);

/**
 * Read a contact.
 *
 * @param contact: filled with the contact.
 * @param pos: index of the contact, from 0.
 * @return 0 on success, -ENOENT past the end or for an unused slot, or the
 * error of the file system.
 */
int cpsFs_readContact(contact_t *contact, const uint16_t pos);

/**
 * Read a channel.
 *
 * @param channel: filled with the channel.
 * @param pos: index of the channel, from 0.
 * @return 0 on success, -ENOENT past the end or for an unused slot, or the
 * error of the file system.
 */
int cpsFs_readChannel(channel_t *channel, const uint16_t pos);

/**
 * Read the header of a bank (zone).
 *
 * @param bHeader: filled with the name and the channel count.
 * @param pos: index of the bank, from 0.
 * @return 0 on success, -ENOENT past the end or for an unused slot, or the
 * error of the file system.
 */
int cpsFs_readBankHeader(bankHdr_t *bHeader, const uint16_t pos);

/**
 * Read a channel index of a bank.
 *
 * @param bankPos: index of the bank, from 0.
 * @param pos: position in the bank, from 0.
 * @return the channel index, -ENOENT past the end, or the error of the file
 * system.
 */
int cpsFs_readBankData(const uint16_t bankPos, const uint16_t pos);

/**
 * Read the DMR IDs of an RX group list from CPS_FS_RXGROUPS: records of
 * CPS_FS_RXGROUP_MAX little-endian 32-bit IDs, a 0 ending a shorter list.
 *
 * @param pos: index of the list, from 1 as in channel_t; 0 is no list.
 * @param ids: filled with up to maxIds IDs.
 * @param maxIds: room in ids.
 * @return the number of IDs, -ENOENT for no list or past the end, or the
 * error of the file system.
 */
int cpsFs_readRxGroup(const uint16_t pos, uint32_t *ids, const size_t maxIds);

/**
 * Write the DMR IDs of an RX group list into CPS_FS_RXGROUPS, which is
 * created or extended with empty lists as needed.
 *
 * @param pos: index of the list, from 1 as in channel_t.
 * @param ids: the IDs, none of them 0.
 * @param count: number of IDs, 0 empties the list.
 * @return 0 on success, -EINVAL for list 0, -ENOSPC for more than
 * CPS_FS_RXGROUP_MAX IDs, or the error of the file system.
 */
int cpsFs_writeRxGroup(const uint16_t pos, const uint32_t *ids,
                       const size_t count);

/**
 * Record counts of the file.
 *
 * @param slots: filled with the counts.
 * @return 0 on success, or the error of the file system.
 */
int cpsFs_slots(struct cpsSlots *slots);

/**
 * Find a channel by its name, upper and lower case alike. During a batch the
 * codeplug as it was before is searched.
 *
 * @param name: the name.
 * @return its position, -ENOENT without one, or the error of the file system.
 */
int cpsFs_findChannel(const char *name);

/**
 * Create CPS_FS_CODEPLUG empty, with no records, and CPS_FS_DIR if missing.
 * An existing file is left as it is.
 *
 * @return 0 on success, -EEXIST for an existing file, or the error of the
 * file system.
 */
int cpsFs_create(void);

/**
 * Overwrite a contact, or append one at pos equal to the contact count.
 *
 * @param contact: the new contact, an empty name for an unused slot.
 * @param pos: index of a contact, from 0, or the contact count.
 * @return 0 on success, -ENOENT past the end, or the error of the file
 * system.
 */
int cpsFs_writeContact(const contact_t *contact, const uint16_t pos);

/**
 * Overwrite a bank: name and channel list, or append one at pos equal to
 * the bank count. A bank that grows past its room moves the banks after it.
 *
 * @param bHeader: name and channel count of the bank.
 * @param channels: bHeader->ch_count channel indices.
 * @param pos: index of a bank, from 0, or the bank count.
 * @return 0 on success, -ENOENT past the end, or the error of the file
 * system.
 */
int cpsFs_writeBank(const bankHdr_t *bHeader, const uint32_t *channels,
                    const uint16_t pos);

/**
 * Overwrite a channel, or append one at pos equal to the channel count.
 *
 * @param channel: the new channel, an empty name for an unused slot.
 * @param pos: index of a channel, from 0, or the channel count.
 * @return 0 on success, -ENOENT past the end, or the error of the file
 * system.
 */
int cpsFs_writeChannel(const channel_t *channel, const uint16_t pos);

/**
 * Begin writing many records of one table, as cps_beginBatch(). Between here
 * and cpsFs_endBatch() the codeplug file stays open for reading, and the
 * records are gathered in a temporary file.
 *
 * @param table: the table to write.
 * @return 0 on success, -EBUSY during another batch, or the error of
 * cpsFs_check().
 */
int cpsFs_beginBatch(const enum cpsTable table);

/**
 * End the batch of the calling thread: write the codeplug beside the old one
 * and rename it over that, if a record was written.
 *
 * @return 0 on success, -EINVAL without a batch, or the first error.
 */
int cpsFs_endBatch(void);

/**
 * Look for a record, as cps_find().
 */
int cpsFs_find(const enum cpsTable table, const struct cpsMatch *match,
               uint16_t *pos, const uint16_t count);

#ifdef __cplusplus
}
#endif

#endif // CPS_IO_FS_H
