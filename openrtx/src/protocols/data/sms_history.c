/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/sms_history.h"
#include "protocols/data/dmr_sms.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "hwconfig.h"
#include "core/crc.h"

#ifdef CONFIG_SMS_HISTORY
#include "core/nvmem_access.h"
#endif

#define SMS_HISTORY_MAGIC 0x48534D52U

struct sms_history_record {
    uint32_t magic;
    uint32_t sequence;
    uint32_t source;
    uint32_t destination;
    uint16_t crc;
    uint8_t transport;
    uint8_t text_length;
    char text[SMS_HISTORY_TEXT_SIZE];
    char source_call[10];
    char destination_call[10];
    uint8_t reserved[4];
} __attribute__((packed));

static uint32_t record_offset(const uint32_t index)
{
    const uint32_t sector = index / SMS_HISTORY_RECORDS_PER_SECTOR;
    const uint32_t slot = index % SMS_HISTORY_RECORDS_PER_SECTOR;
    return sector * SMS_HISTORY_SECTOR_SIZE + slot * SMS_HISTORY_RECORD_SIZE;
}

static uint16_t record_crc(struct sms_history_record *record)
{
    const uint16_t storedCrc = record->crc;
    record->crc = 0U;
    const uint16_t crc = crc_ccitt(record, sizeof(*record));
    record->crc = storedCrc;
    return crc;
}

static bool transportValid(const uint8_t transport)
{
    // Hellschreiber and DTMF are only sent: nothing received is stored
    return ((transport >= SMS_TRANSPORT_RTTY) && (transport <= SMS_TRANSPORT_CW))
           || (transport == SMS_TRANSPORT_M17)
           || (sms_history_dmrFormat(transport) >= 0);
}

uint8_t sms_history_dmrTransport(const uint8_t format)
{
    if ((format == DMR_SMS_TMS) || (format >= DMR_SMS_FORMAT_COUNT))
        return SMS_TRANSPORT_DMR;

    return SMS_TRANSPORT_DMR_STANDARD + (format - DMR_SMS_DMR_STANDARD);
}

int sms_history_dmrFormat(const uint8_t transport)
{
    if (transport == SMS_TRANSPORT_DMR)
        return DMR_SMS_TMS;
    if ((transport >= SMS_TRANSPORT_DMR_STANDARD)
        && (transport <= SMS_TRANSPORT_DMR_DEFINED))
        return DMR_SMS_DMR_STANDARD + (transport - SMS_TRANSPORT_DMR_STANDARD);

    return -EINVAL;
}

static int read_record(struct sms_history_store *store, const uint32_t index,
                       struct sms_history_record *record)
{
    const int result = store->storage.read(store->context, record_offset(index),
                                           record, sizeof(*record));
    if (result < 0)
        return result;

    if ((record->magic != SMS_HISTORY_MAGIC)
        || (record->text_length >= SMS_HISTORY_TEXT_SIZE)
        || (transportValid(record->transport) == false)
        || (record->crc != record_crc(record)))
        return 0;

    return 1;
}

static int find_latest(struct sms_history_store *store,
                       struct sms_history_record *latest, uint32_t *latestIndex)
{
    bool found = false;
    for (uint32_t index = 0U; index < SMS_HISTORY_CAPACITY; index++) {
        struct sms_history_record record;
        const int valid = read_record(store, index, &record);
        if (valid < 0)
            return valid;
        if ((valid > 0) && (!found || (record.sequence > latest->sequence))) {
            *latest = record;
            *latestIndex = index;
            found = true;
        }
    }
    return found ? 1 : 0;
}

static bool record_erased(struct sms_history_store *store, const uint32_t index,
                          int *error)
{
    uint8_t bytes[SMS_HISTORY_RECORD_SIZE];
    *error = store->storage.read(store->context, record_offset(index), bytes,
                                 sizeof(bytes));
    if (*error < 0)
        return false;

    for (size_t i = 0U; i < sizeof(bytes); i++)
        if (bytes[i] != 0xFFU)
            return false;
    return true;
}

int sms_history_init(struct sms_history_store *store,
                     const struct sms_history_storage *storage, void *context)
{
    if ((store == NULL) || (storage == NULL) || (storage->read == NULL)
        || (storage->write == NULL) || (storage->erase == NULL))
        return -EINVAL;

    store->storage = *storage;
    store->context = context;
    return 0;
}

int sms_history_append(struct sms_history_store *store,
                       const struct sms_history_entry *entry)
{
    if ((store == NULL) || (entry == NULL) || (entry->text_length == 0U)
        || (entry->text_length >= SMS_HISTORY_TEXT_SIZE)
        || (transportValid(entry->transport) == false))
        return -EINVAL;

    struct sms_history_record latest = { 0 };
    uint32_t latestIndex = 0U;
    const int latestResult = find_latest(store, &latest, &latestIndex);
    if (latestResult < 0)
        return latestResult;

    uint32_t targetIndex = 0U;
    uint32_t sequence = 0U;
    if (latestResult == 0) {
        const int result = store->storage.erase(store->context, 0U,
                                                SMS_HISTORY_SECTOR_SIZE);
        if (result < 0)
            return result;
    } else {
        sequence = latest.sequence + 1U;
        const uint32_t sector = latestIndex / SMS_HISTORY_RECORDS_PER_SECTOR;
        const uint32_t sectorEnd = (sector + 1U)
                                 * SMS_HISTORY_RECORDS_PER_SECTOR;
        targetIndex = latestIndex + 1U;
        int error = 0;
        while ((targetIndex < sectorEnd)
               && !record_erased(store, targetIndex, &error)) {
            if (error < 0)
                return error;
            targetIndex++;
        }

        if (targetIndex >= sectorEnd) {
            const uint32_t nextSector = (sector + 1U)
                                      % SMS_HISTORY_SECTOR_COUNT;
            targetIndex = nextSector * SMS_HISTORY_RECORDS_PER_SECTOR;
            const int result = store->storage.erase(
                store->context, nextSector * SMS_HISTORY_SECTOR_SIZE,
                SMS_HISTORY_SECTOR_SIZE);
            if (result < 0)
                return result;
        }
    }

    struct sms_history_record record = { 0 };
    record.magic = SMS_HISTORY_MAGIC;
    record.sequence = sequence;
    record.source = entry->source;
    record.destination = entry->destination;
    record.transport = entry->transport;
    record.text_length = entry->text_length;
    memcpy(record.text, entry->text, entry->text_length);
    memcpy(record.source_call, entry->source_call, sizeof(record.source_call));
    memcpy(record.destination_call, entry->destination_call,
           sizeof(record.destination_call));
    record.crc = record_crc(&record);
    return store->storage.write(store->context, record_offset(targetIndex),
                                &record, sizeof(record));
}

static void insert_recent(struct sms_history_entry *entries, size_t *count,
                          const size_t capacity,
                          const struct sms_history_record *record)
{
    size_t position = 0U;
    while ((position < *count)
           && (entries[position].sequence > record->sequence))
        position++;
    if ((position >= capacity)
        || ((position == *count) && (*count == capacity)))
        return;

    size_t end = *count < capacity ? *count : capacity - 1U;
    while (end > position) {
        entries[end] = entries[end - 1U];
        end--;
    }

    entries[position].sequence = record->sequence;
    entries[position].source = record->source;
    entries[position].destination = record->destination;
    entries[position].transport = record->transport;
    entries[position].text_length = record->text_length;
    memcpy(entries[position].text, record->text, record->text_length);
    entries[position].text[record->text_length] = '\0';
    memcpy(entries[position].source_call, record->source_call,
           sizeof(entries[position].source_call));
    entries[position].source_call[sizeof(entries[position].source_call) - 1U] =
        '\0';
    memcpy(entries[position].destination_call, record->destination_call,
           sizeof(entries[position].destination_call));
    entries[position]
        .destination_call[sizeof(entries[position].destination_call) - 1U] =
        '\0';
    if (*count < capacity)
        (*count)++;
}

int sms_history_read_recent(struct sms_history_store *store,
                            struct sms_history_entry *entries,
                            const size_t capacity, size_t *count)
{
    if ((store == NULL) || (entries == NULL) || (count == NULL)
        || (capacity == 0U))
        return -EINVAL;

    *count = 0U;
    for (uint32_t index = 0U; index < SMS_HISTORY_CAPACITY; index++) {
        struct sms_history_record record;
        const int valid = read_record(store, index, &record);
        if (valid < 0)
            return valid;
        if (valid > 0)
            insert_recent(entries, count, capacity, &record);
    }
    return 0;
}

#ifdef CONFIG_SMS_HISTORY
#define SMS_HISTORY_FLASH_BASE 0x00F00000U

static struct sms_history_store defaultStore;
static bool defaultStoreInitialized;

static int flash_read(void *context, const uint32_t offset, void *data,
                      const size_t length)
{
    (void)context;
    return nvm_read(0U, 0U, SMS_HISTORY_FLASH_BASE + offset, data, length);
}

static int flash_write(void *context, const uint32_t offset, const void *data,
                       const size_t length)
{
    (void)context;
    return nvm_write(0U, 0U, SMS_HISTORY_FLASH_BASE + offset, data, length);
}

static int flash_erase(void *context, const uint32_t offset,
                       const size_t length)
{
    (void)context;
    return nvm_erase(0U, 0U, SMS_HISTORY_FLASH_BASE + offset, length);
}

int sms_history_default_init(void)
{
    static const struct sms_history_storage storage = {
        flash_read,
        flash_write,
        flash_erase,
    };

    const int result = sms_history_init(&defaultStore, &storage, NULL);
    defaultStoreInitialized = result == 0;
    return result;
}

int sms_history_default_append(const struct sms_history_entry *entry)
{
    if (!defaultStoreInitialized)
        return -ENODEV;
    return sms_history_append(&defaultStore, entry);
}

int sms_history_default_read_recent(struct sms_history_entry *entries,
                                    const size_t capacity, size_t *count)
{
    if (!defaultStoreInitialized)
        return -ENODEV;
    return sms_history_read_recent(&defaultStore, entries, capacity, count);
}
#endif