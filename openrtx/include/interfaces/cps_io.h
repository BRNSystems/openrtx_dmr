/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPS_IO_H
#define CPS_IO_H

#include <stdint.h>
#include <stddef.h>
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Interface for codeplug memory management.
 */

/**
 * Open a codeplug identified by its name.
 *
 * @param name: name of the codeplug, if omitted the default codeplug is used
 * @return 0 on success, -1 on failure
 */
int cps_open(char *cps_name);

/**
 * Close a codeplug.
 */
void cps_close();

/**
 * Initializes a new cps or clears cps data if one already exists.
 *
 * @param cps_name: codeplug name, if empty the default cps is initialized
 * @return 0 on success, -1 on failure
 */
int cps_create(char *cps_name);

/**
 * Read one contact from table stored in nonvolatile memory.
 *
 * @param contact: pointer to the contact_t data structure to be populated.
 * @param pos: position, inside the bank table, from which read data.
 * @return 0 on success, -1 on failure
 */
int cps_readContact(contact_t *contact, uint16_t pos);

/**
 * Read the destination IDs of an RX group list. Implemented only by codeplug
 * formats that have RX group lists.
 *
 * @param pos: group list index, as stored in the channel (1-based).
 * @param ids: destination for the IDs.
 * @param maxIds: capacity of ids.
 * @return the number of IDs read, a negative errno value on failure.
 */
int cps_readRxGroup(uint16_t pos, uint32_t *ids, size_t maxIds);

/**
 * Overwrite the destination IDs of an RX group list. Implemented by the same
 * codeplug formats as cps_readRxGroup().
 *
 * @param pos: group list index, as stored in the channel (1-based).
 * @param ids: the IDs, none of them 0.
 * @param count: number of IDs, 0 empties the list.
 * @return 0 on success, -ENOTSUP for a codeplug whose lists are read only,
 * or another negative errno value.
 */
int cps_writeRxGroup(uint16_t pos, const uint32_t *ids, size_t count);

/**
 * Read one channel entry from table stored in nonvolatile memory.
 *
 * @param channel: pointer to the channel_t data structure to be populated.
 * @param pos: position, inside the channel table, from which read data.
 * @return 0 on success, -1 on failure
 */
int cps_readChannel(channel_t *channel, uint16_t pos);

/**
 * Read one bank header from the codeplug stored in the radio's filesystem.
 *
 * @param b_header: pointer to the struct to be populated with the bank header.
 * @param pos: position, inside the bank table, from which read data.
 * @return 0 on success, -1 on failure
 */
int cps_readBankHeader(bankHdr_t *b_header, uint16_t pos);

/**
 * Read one channel index from a bank of the codeplug stored in NVM.
 *
 * @param bank_pos: position of the bank inside the cps.
 * @param pos: position of the channel index inside the bank.
 * @return the retrieved channel index on success, -1 on failure
 */
int cps_readBankData(uint16_t bank_pos, uint16_t pos);

/**
 * Record slots of the codeplug, used or empty.
 */
struct cpsSlots {
    uint16_t contacts; ///< Contact slots.
    uint16_t channels; ///< Channel slots.
    uint16_t banks;    ///< Bank (zone) slots.
};

/**
 * Number of record slots of each kind: the capacity of a codeplug with
 * fixed slots, the record counts of one stored packed. Implemented by the
 * codeplug drivers of the targets with the host link.
 *
 * @param slots: filled with the counts.
 * @return 0 on success, a negative errno value otherwise.
 */
int cps_slots(struct cpsSlots *slots);

/**
 * Find a channel by its name, upper and lower case alike. With the codeplug
 * in a file this opens it once: reading the channels one after the other
 * takes seconds. Implemented by the drivers that implement cps_slots().
 *
 * @param name: the name.
 * @return position of the first channel of that name, for cps_readChannel(),
 * -ENOENT if there is none, or another negative errno value.
 */
int cps_findChannel(const char *name);

/**
 * The record tables of the codeplug.
 */
enum cpsTable {
    CPS_TABLE_CONTACTS = 0, ///< cps_writeContact().
    CPS_TABLE_CHANNELS,     ///< cps_writeChannel().
    CPS_TABLE_BANKS,        ///< cps_writeBank().
};

/**
 * What cps_find() looks for: the station, else the text.
 */
struct cpsMatch {
    const contact_t *station; ///< A contact of this ID or address, or NULL.
    const char *text; ///< Part of the name, in any case; "" an unused slot.
};

/**
 * Check a record against what is looked for.
 *
 * @param match: what is looked for.
 * @param name: name of the record, empty for an unused slot.
 * @param contact: the record if it is a contact, else NULL.
 * @return true if it is that.
 */
bool cps_matches(const struct cpsMatch *match, const char *name,
                 const contact_t *contact);

/**
 * Look for a record from a position on, in small parts: with the codeplug in
 * a file each call opens it once. Implemented by the drivers that implement
 * cps_slots().
 *
 * @param table: the table to look in.
 * @param match: what is looked for.
 * @param pos: the first record looked at; set to the one after the last.
 * @param count: records to look at, at most.
 * @return the position of the first match, -EAGAIN if there is none among
 * those looked at, -ENOENT at the end of the table, or another negative
 * errno value.
 */
int cps_find(enum cpsTable table, const struct cpsMatch *match, uint16_t *pos,
             uint16_t count);

/**
 * cps_find() of a driver that can read single records without a delay.
 *
 * @param slots: the slots of the codeplug.
 */
int cps_findSlots(enum cpsTable table, const struct cpsMatch *match,
                  uint16_t *pos, uint16_t count, const struct cpsSlots *slots);

/**
 * Overwrite one contact to the codeplug stored in nonvolatile memory. A
 * contact whose name is empty empties the slot, and a codeplug with fixed
 * slots keeps the indices of the others. On a codeplug stored packed, pos
 * equal to the slot count of cps_slots() appends a contact.
 *
 * @param contact: data structure to be written.
 * @param pos: position, inside the contact table, in which to insert data.
 * @return 0 on success, -1 or a negative errno value on failure
 */
int cps_writeContact(contact_t contact, uint16_t pos);

/**
 * Overwrite one channel to the codeplug stored in nonvolatile memory. A
 * channel whose name is empty empties the slot, and a codeplug with fixed
 * slots keeps the indices of the others. On a codeplug stored packed, pos
 * equal to the slot count of cps_slots() appends a channel.
 *
 * @param channel: data structure to be written.
 * @param pos: position, inside the channel table, in which to insert data.
 * @return 0 on success, -1 or a negative errno value on failure
 */
int cps_writeChannel(channel_t channel, uint16_t pos);

/**
 * Overwrite one bank (zone): its name and its whole channel list. A bank
 * whose name is empty empties the slot. On a codeplug stored packed, pos
 * equal to the slot count of cps_slots() appends a bank. Implemented by the
 * codeplug drivers of the targets with the host link.
 *
 * @param header: name and number of channels.
 * @param channels: header->ch_count channel indices, from 0.
 * @param pos: position of the bank.
 * @return 0 on success, -ENOENT past the slots, -EINVAL for a list the
 * format cannot hold, or another negative errno value.
 */
int cps_writeBank(const bankHdr_t *header, const uint32_t *channels,
                  uint16_t pos);

/**
 * Begin writing many records of one table. On a codeplug stored packed, the
 * calling thread's writes are gathered and the codeplug is written once by
 * cps_endBatch(), if the records come in ascending order; each step back
 * costs one more write of the codeplug. The calling thread reads what it
 * wrote; the others read the codeplug as it was, and cannot write it. Does
 * nothing on a codeplug with fixed slots. Implemented by the codeplug
 * drivers of the targets with the host link.
 *
 * @param table: the table to write.
 * @return 0 on success, -EBUSY during another batch, or another negative
 * errno value.
 */
int cps_beginBatch(enum cpsTable table);

/**
 * End the batch of the calling thread, writing the codeplug if a record was
 * written. On an error the codeplug stays as the last step left it.
 *
 * @return 0 on success, or the first error of the batch.
 */
int cps_endBatch(void);

/**
 * Overwrite one bank header to the codeplug stored in nonvolatile memory.
 *
 * @param b_header: data structure to be written.
 * @param pos: position, inside the bank table, in which to insert data.
 * @return 0 on success, -1 on failure
 */
int cps_writeBankHeader(bankHdr_t b_header, uint16_t pos);

/**
 * Write one channel index in a bank entry stored in the codeplug.
 *
 * @param ch: index of the new channel to be written
 * @param bank_pos: index of the bank to be written.
 * @param pos: position, inside the bank table, in which to write data.
 * @return 0 on success, -1 on failure
 */
int cps_writeBankData(uint32_t ch, uint16_t bank_pos, uint16_t pos);

/**
 * Insert one contact to the codeplug stored in nonvolatile memory,
 * updating channels accordingly.
 *
 * @param contact: data structure to be written.
 * @param pos: position, inside the contact table, in which to insert data.
 * @return 0 on success, -1 on failure
 */
int cps_insertContact(contact_t contact, uint16_t pos);

/**
 * Insert one channel to the codeplug stored in nonvolatile memory,
 * updating banks accordingly.
 *
 * @param channel: data structure to be written.
 * @param pos: position, inside the channel table, in which to insert data.
 * @return 0 on success, -1 on failure
 */
int cps_insertChannel(channel_t channel, uint16_t pos);

/**
 * Insert one bank header to the codeplug stored in nonvolatile memory.
 *
 * @param bank: data structure to be written.
 * @param pos: position, inside the bank table, in which to insert data.
 * @return 0 on success, -1 on failure
 */
int cps_insertBankHeader(bankHdr_t b_header, uint16_t pos);

/**
 * Insert one channel index in a bank entry stored in the codeplug.
 *
 * @param ch: index of the new channel to be written
 * @param bank_pos: index of the bank to be written.
 * @param pos: position, inside the bank table, in which to insert data.
 * @return 0 on success, -1 on failure
 */
int cps_insertBankData(uint32_t ch, uint16_t bank_pos, uint16_t pos);

/**
 * Delete one contact to the codeplug stored in nonvolatile memory,
 * updating channels accordingly.
 *
 * @param pos: position, inside the contact table, to delete
 * @return 0 on success, -1 on failure
 */
int cps_deleteContact(uint16_t pos);

/**
 * Delete one channel to the codeplug stored in nonvolatile memory,
 * updating banks accordingly.
 *
 * @param pos: position, inside the channel table, to delete
 * @return 0 on success, -1 on failure
 */
int cps_deleteChannel(channel_t channel, uint16_t pos);

/**
 * Delete one bank header to the codeplug stored in nonvolatile memory.
 *
 * @param pos: position, inside the bank table, to delete
 * @return 0 on success, -1 on failure
 */
int cps_deleteBankHeader(uint16_t pos);

/**
 * Delete one bank entry to the codeplug stored in nonvolatile memory.
 *
 * @param bank_pos: index of the bank to be deleted
 * @param pos: position, inside the bank table, to delete
 * @return 0 on success, -1 on failure
 */
int cps_deleteBankData(uint16_t bank_pos, uint16_t pos);

#ifdef __cplusplus
}
#endif

#endif // CPS_IO_H
