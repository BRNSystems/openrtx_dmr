/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/sms_history.h"
#include "protocols/data/dmr_sms.h"

#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "hwconfig.h"
#include "core/crc.h"

#ifdef CONFIG_SMS_HISTORY
#include "core/nvmem_access.h"
#ifdef CONFIG_FLASH_FS
#include "core/fs.h"
#endif
#ifdef CONFIG_SMS_FILE
#include "protocols/data/sms_history_file.h"
#endif
#endif
#ifdef ENABLE_STDIO
#include <stdio.h>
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
    uint8_t flags;      ///< enum sms_history_flag; 0 in older records.
    uint8_t minutes[3]; ///< Message time, little endian; 0 unknown.
} __attribute__((packed));

#define SMS_HISTORY_MINUTES_MAX 0xFFFFFFU ///< Largest time a record holds.

static uint32_t record_offset(const uint32_t index)
{
    const uint32_t sector = index / SMS_HISTORY_RECORDS_PER_SECTOR;
    const uint32_t slot = index % SMS_HISTORY_RECORDS_PER_SECTOR;
    return sector * SMS_HISTORY_SECTOR_SIZE + slot * SMS_HISTORY_RECORD_SIZE;
}

/*
 * A byte for each slot follows the records of a sector, erased in older
 * ones: 36 records of 112 bytes leave 64 bytes free. Both marks only clear bits of the one before, which flash can do
 * without an erase.
 */
#define DELIVERY_ERASED 0xFFU
#define DELIVERY_NO_ANSWER 0xF0U
#define DELIVERY_CONFIRMED 0x00U

static uint32_t delivery_offset(const uint32_t index)
{
    const uint32_t sector = index / SMS_HISTORY_RECORDS_PER_SECTOR;
    const uint32_t slot = index % SMS_HISTORY_RECORDS_PER_SECTOR;
    return (sector * SMS_HISTORY_SECTOR_SIZE)
         + (SMS_HISTORY_RECORDS_PER_SECTOR * SMS_HISTORY_RECORD_SIZE) + slot;
}

static uint8_t read_delivery(struct sms_history_store *store,
                             const uint32_t index)
{
    uint8_t mark = DELIVERY_ERASED;

    if (store->storage.read(store->context, delivery_offset(index), &mark,
                            sizeof(mark))
        < 0)
        return SMS_DELIVERY_SENT;

    switch (mark) {
        case DELIVERY_NO_ANSWER:
            return SMS_DELIVERY_NO_ANSWER;
        case DELIVERY_CONFIRMED:
            return SMS_DELIVERY_CONFIRMED;
        default:
            return SMS_DELIVERY_SENT;
    }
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
    return ((transport >= SMS_TRANSPORT_RTTY)
            && (transport <= SMS_TRANSPORT_CW))
        || (transport == SMS_TRANSPORT_M17)
        || (transport == SMS_TRANSPORT_MESH)
        || (transport == SMS_TRANSPORT_WEATHER)
        || (transport == SMS_TRANSPORT_DSC)
        || (transport == SMS_TRANSPORT_BEACON)
        || (transport == SMS_TRANSPORT_FLEX)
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

/*
 * Newest record between two slots, first included and end excluded.
 */
static int find_latest_in(struct sms_history_store *store, const uint32_t first,
                          const uint32_t end, struct sms_history_record *latest,
                          uint32_t *latestIndex)
{
    bool found = false;
    for (uint32_t index = first; index < end; index++) {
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

/*
 * Newest record: sectors fill in order, so it is in the sector whose first
 * record is the newest; the whole ring is read only when no sector has a
 * valid first record.
 */
static int find_latest(struct sms_history_store *store,
                       struct sms_history_record *latest, uint32_t *latestIndex)
{
    const uint32_t perSector = SMS_HISTORY_RECORDS_PER_SECTOR;
    struct sms_history_record head = { 0 };
    uint32_t headIndex = 0U;
    bool found = false;

    for (uint32_t sector = 0U; sector < SMS_HISTORY_SECTOR_COUNT; sector++) {
        struct sms_history_record record;
        const int valid = read_record(store, sector * perSector, &record);
        if (valid < 0)
            return valid;
        if ((valid > 0) && (!found || (record.sequence > head.sequence))) {
            head = record;
            headIndex = sector * perSector;
            found = true;
        }
    }

    if (found == false)
        return find_latest_in(store, 0U, SMS_HISTORY_CAPACITY, latest,
                              latestIndex);

    return find_latest_in(store, headIndex, headIndex + perSector, latest,
                          latestIndex);
}

static bool bytes_erased(const uint8_t *bytes, const size_t length)
{
    for (size_t i = 0U; i < length; i++)
        if (bytes[i] != 0xFFU)
            return false;
    return true;
}

static bool record_erased(struct sms_history_store *store, const uint32_t index,
                          int *error)
{
    uint8_t bytes[SMS_HISTORY_RECORD_SIZE];
    *error = store->storage.read(store->context, record_offset(index), bytes,
                                 sizeof(bytes));
    if (*error < 0)
        return false;

    return bytes_erased(bytes, sizeof(bytes));
}

/*
 * Whether a sector is the inbox's to erase: it is erased, or a slot holds an
 * inbox record, damaged or not. Other data there belongs to someone else,
 * e.g. the vendor's contact database. Returns 1 if it is, 0 if not.
 */
static int sector_own(struct sms_history_store *store, const uint32_t sector)
{
    const uint32_t first = sector * SMS_HISTORY_RECORDS_PER_SECTOR;
    const size_t used = SMS_HISTORY_RECORDS_PER_SECTOR
                      * SMS_HISTORY_RECORD_SIZE;
    uint8_t bytes[SMS_HISTORY_RECORD_SIZE];
    bool erased = true;

    for (uint32_t i = 0U; i < SMS_HISTORY_RECORDS_PER_SECTOR; i++) {
        const int result = store->storage.read(
            store->context, record_offset(first + i), bytes, sizeof(bytes));
        if (result < 0)
            return result;

        uint32_t magic;
        memcpy(&magic, bytes, sizeof(magic));
        if (magic == SMS_HISTORY_MAGIC)
            return 1;
        erased = erased && bytes_erased(bytes, sizeof(bytes));
    }

    // The bytes after the last slot
    const int result = store->storage.read(
        store->context, sector * SMS_HISTORY_SECTOR_SIZE + used, bytes,
        SMS_HISTORY_SECTOR_SIZE - used);
    if (result < 0)
        return result;

    erased = erased && bytes_erased(bytes, SMS_HISTORY_SECTOR_SIZE - used);
    return erased ? 1 : 0;
}

/*
 * Erase a sector for new records, only if it is the inbox's: on other data
 * the store turns off for good.
 */
static int erase_sector(struct sms_history_store *store, const uint32_t sector)
{
    const int own = sector_own(store, sector);
    if (own < 0)
        return own;
    if (own == 0) {
        store->foreign = true;
        return -EEXIST;
    }

    return store->storage.erase(store->context,
                                sector * SMS_HISTORY_SECTOR_SIZE,
                                SMS_HISTORY_SECTOR_SIZE);
}

int sms_history_init(struct sms_history_store *store,
                     const struct sms_history_storage *storage, void *context)
{
    if ((store == NULL) || (storage == NULL) || (storage->read == NULL)
        || (storage->write == NULL) || (storage->erase == NULL))
        return -EINVAL;

    store->storage = *storage;
    store->context = context;
    store->last = 0U;
    store->foreign = false;
    return 0;
}

int sms_history_append(struct sms_history_store *store,
                       const struct sms_history_entry *entry)
{
    if ((store == NULL) || (entry == NULL) || (entry->text_length == 0U)
        || (entry->text_length >= SMS_HISTORY_TEXT_SIZE)
        || (transportValid(entry->transport) == false))
        return -EINVAL;
    if (store->foreign)
        return -EEXIST;

    struct sms_history_record latest = { 0 };
    uint32_t latestIndex = 0U;
    const int latestResult = find_latest(store, &latest, &latestIndex);
    if (latestResult < 0)
        return latestResult;

    uint32_t targetIndex = 0U;
    uint32_t sequence = 0U;
    if (latestResult == 0) {
        const int result = erase_sector(store, 0U);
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
            const int result = erase_sector(store, nextSector);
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
    record.flags = entry->flags;
    if (entry->minutes <= SMS_HISTORY_MINUTES_MAX) {
        record.minutes[0] = (uint8_t)entry->minutes;
        record.minutes[1] = (uint8_t)(entry->minutes >> 8);
        record.minutes[2] = (uint8_t)(entry->minutes >> 16);
    }
    record.crc = record_crc(&record);
    store->last = (uint16_t)targetIndex;
    return store->storage.write(store->context, record_offset(targetIndex),
                                &record, sizeof(record));
}

int sms_history_set_delivery(struct sms_history_store *store,
                             const uint16_t slot, const uint8_t delivery)
{
    uint8_t mark;

    if (slot >= SMS_HISTORY_CAPACITY)
        return -EINVAL;

    switch (delivery) {
        case SMS_DELIVERY_CONFIRMED:
            mark = DELIVERY_CONFIRMED;
            break;
        case SMS_DELIVERY_NO_ANSWER:
            mark = DELIVERY_NO_ANSWER;
            break;
        default:
            return -EINVAL;
    }

    if (read_delivery(store, slot) == SMS_DELIVERY_CONFIRMED)
        return 0;

    return store->storage.write(store->context, delivery_offset(slot), &mark,
                                sizeof(mark));
}

static void entry_from_record(struct sms_history_store *store,
                              struct sms_history_entry *entry,
                              const struct sms_history_record *record,
                              const uint32_t index)
{
    entry->sequence = record->sequence;
    entry->slot = (uint16_t)index;
    entry->source = record->source;
    entry->destination = record->destination;
    entry->transport = record->transport;
    entry->text_length = record->text_length;
    entry->flags = record->flags;
    entry->tag = 0U;
    entry->delivery = (record->flags & SMS_HISTORY_SENT) ?
                          read_delivery(store, index) :
                          (uint8_t)SMS_DELIVERY_SENT;
    entry->minutes = (uint32_t)record->minutes[0]
                   | ((uint32_t)record->minutes[1] << 8)
                   | ((uint32_t)record->minutes[2] << 16);
    memcpy(entry->text, record->text, record->text_length);
    entry->text[record->text_length] = '\0';
    memcpy(entry->source_call, record->source_call, sizeof(entry->source_call));
    entry->source_call[sizeof(entry->source_call) - 1U] = '\0';
    memcpy(entry->destination_call, record->destination_call,
           sizeof(entry->destination_call));
    entry->destination_call[sizeof(entry->destination_call) - 1U] = '\0';
}

int sms_history_span(struct sms_history_store *store,
                     struct sms_history_span *span)
{
    uint32_t newestSeq = 0U;
    uint32_t oldestSeq = 0U;

    memset(span, 0, sizeof(*span));
    for (uint32_t index = 0U; index < SMS_HISTORY_CAPACITY; index++) {
        struct sms_history_record record;
        const int valid = read_record(store, index, &record);
        if (valid < 0)
            return valid;
        if (valid == 0)
            continue;

        if ((span->count == 0U) || (record.sequence > newestSeq)) {
            newestSeq = record.sequence;
            span->newest = (uint16_t)index;
        }
        if ((span->count == 0U) || (record.sequence < oldestSeq)) {
            oldestSeq = record.sequence;
            span->oldest = (uint16_t)index;
        }
        span->count++;
    }

    return 0;
}

/*
 * Next slot, towards older or newer records.
 */
static uint32_t step_slot(const uint32_t index, const bool older)
{
    if (older)
        return (index + SMS_HISTORY_CAPACITY - 1U) % SMS_HISTORY_CAPACITY;

    return (index + 1U) % SMS_HISTORY_CAPACITY;
}

/*
 * Entering a sector from one end, with no record there: when the other end
 * has none either, the sector is unused, and the walk goes to its other end
 * at once. Returns the slots skipped.
 */
static int skip_unused_sector(struct sms_history_store *store, uint32_t *index,
                              const bool older)
{
    const uint32_t perSector = SMS_HISTORY_RECORDS_PER_SECTOR;
    const uint32_t inSector = *index % perSector;
    const bool entering = older ? (inSector == (perSector - 1U)) :
                                  (inSector == 0U);
    if (entering == false)
        return 0;

    const uint32_t otherEnd = older ? (*index - inSector) :
                                      (*index + perSector - 1U);
    struct sms_history_record record;
    const int valid = read_record(store, otherEnd, &record);
    if (valid != 0)
        return valid;

    *index = otherEnd;
    return (int)(perSector - 1U);
}

int sms_history_read_from(struct sms_history_store *store, uint16_t slot,
                          const bool older, struct sms_history_entry *entries,
                          const size_t capacity, size_t *count)
{
    uint32_t index = slot % SMS_HISTORY_CAPACITY;
    uint32_t previous = 0U;

    *count = 0U;
    for (uint32_t steps = 0U;
         (steps < SMS_HISTORY_CAPACITY) && (*count < capacity);
         steps++, index = step_slot(index, older)) {
        struct sms_history_record record;
        const int valid = read_record(store, index, &record);
        if (valid < 0)
            return valid;

        if (valid == 0) {
            const int skipped = skip_unused_sector(store, &index, older);
            if (skipped < 0)
                return skipped;
            steps += (uint32_t)skipped;
            continue;
        }

        // Past the end: the walk came round to the other end of the ring
        bool wrapped = older ? (record.sequence >= previous) :
                               (record.sequence <= previous);
        if ((*count > 0U) && wrapped)
            break;

        entry_from_record(store, &entries[*count], &record, index);
        previous = record.sequence;
        (*count)++;
    }

    return 0;
}

static void insert_recent(struct sms_history_store *store,
                          struct sms_history_entry *entries, size_t *count,
                          const size_t capacity,
                          const struct sms_history_record *record,
                          const uint32_t index)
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

    entry_from_record(store, &entries[position], record, index);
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
            insert_recent(store, entries, count, capacity, &record, index);
    }
    return 0;
}

int sms_history_clear(struct sms_history_store *store)
{
    for (uint32_t sector = 0U; sector < SMS_HISTORY_SECTOR_COUNT; sector++) {
        const int own = sector_own(store, sector);
        if (own < 0)
            return own;
        if (own == 0)
            continue;

        const int ret = store->storage.erase(store->context,
                                             sector * SMS_HISTORY_SECTOR_SIZE,
                                             SMS_HISTORY_SECTOR_SIZE);
        if (ret < 0)
            return ret;
    }

    return 0;
}

static bool leap_year(const uint16_t year)
{
    return ((year % 4U) == 0U)
        && (((year % 100U) != 0U) || ((year % 400U) == 0U));
}

static uint8_t month_days(const uint16_t year, const uint8_t month)
{
    static const uint8_t days[12] = { 31, 28, 31, 30, 31, 30,
                                      31, 31, 30, 31, 30, 31 };

    if ((month == 2U) && leap_year(year))
        return 29U;
    return days[month - 1U];
}

uint32_t sms_history_minutes(const uint16_t year, const uint8_t month,
                             const uint8_t day, const uint8_t hour,
                             const uint8_t minute)
{
    if ((year < SMS_HISTORY_EPOCH_YEAR) || (month < 1U) || (month > 12U)
        || (day < 1U))
        return 0U;

    uint32_t days = 0U;
    for (uint16_t y = SMS_HISTORY_EPOCH_YEAR; y < year; y++)
        days += leap_year(y) ? 366U : 365U;
    for (uint8_t m = 1U; m < month; m++)
        days += month_days(year, m);
    days += day - 1U;

    const uint32_t minutes = (days * 24U + hour) * 60U + minute;
    return (minutes <= SMS_HISTORY_MINUTES_MAX) ? minutes : 0U;
}

void sms_history_date(uint32_t minutes, uint16_t *year, uint8_t *month,
                      uint8_t *day, uint8_t *hour, uint8_t *minute)
{
    *minute = (uint8_t)(minutes % 60U);
    minutes /= 60U;
    *hour = (uint8_t)(minutes % 24U);
    uint32_t days = minutes / 24U;

    uint16_t y = SMS_HISTORY_EPOCH_YEAR;
    while (days >= (leap_year(y) ? 366U : 365U)) {
        days -= leap_year(y) ? 366U : 365U;
        y++;
    }

    uint8_t m = 1U;
    while (days >= month_days(y, m)) {
        days -= month_days(y, m);
        m++;
    }

    *year = y;
    *month = m;
    *day = (uint8_t)(days + 1U);
}

#ifdef CONFIG_SMS_HISTORY
#define SMS_HISTORY_FLASH_BASE 0x00F00000U

static struct sms_history_store defaultStore;
static bool defaultStoreInitialized;
/// The UI and the web pages read it, and share its cache.
static pthread_mutex_t defaultMutex = PTHREAD_MUTEX_INITIALIZER;

/*
 * A mounted file system covers the whole flash, this region included: the
 * inbox is then kept in files (CONFIG_SMS_FILE), or not at all.
 */
static bool flashTaken(void)
{
#ifdef CONFIG_FLASH_FS
    return fs_isMounted();
#else
    return false;
#endif
}

static int flash_read(void *context, const uint32_t offset, void *data,
                      const size_t length)
{
    (void)context;
    if (flashTaken())
        return -EBUSY;
    return nvm_read(0U, 0U, SMS_HISTORY_FLASH_BASE + offset, data, length);
}

static int flash_write(void *context, const uint32_t offset, const void *data,
                       const size_t length)
{
    (void)context;
    if (flashTaken())
        return -EBUSY;
    return nvm_write(0U, 0U, SMS_HISTORY_FLASH_BASE + offset, data, length);
}

static int flash_erase(void *context, const uint32_t offset,
                       const size_t length)
{
    (void)context;
    if (flashTaken())
        return -EBUSY;
    return nvm_erase(0U, 0U, SMS_HISTORY_FLASH_BASE + offset, length);
}

int sms_history_default_init(void)
{
    static const struct sms_history_storage storage = {
        flash_read,
        flash_write,
        flash_erase,
    };

#ifdef CONFIG_SMS_FILE
    // Chosen once at boot: the volume is mounted before the state
    const int result = fs_isMounted() ? sms_history_file_init(&defaultStore)
                                      : sms_history_init(&defaultStore,
                                                         &storage, NULL);
#else
    const int result = sms_history_init(&defaultStore, &storage, NULL);
#endif
    defaultStoreInitialized = result == 0;
    return result;
}

int sms_history_default_append(const struct sms_history_entry *entry)
{
    if (!defaultStoreInitialized)
        return -ENODEV;

    pthread_mutex_lock(&defaultMutex);
    const bool wasForeign = defaultStore.foreign;
    const int ret = sms_history_append(&defaultStore, entry);
    pthread_mutex_unlock(&defaultMutex);
#ifdef ENABLE_STDIO
    if (defaultStore.foreign && !wasForeign)
        printf("sms history: other data at 0x%08X, inbox not stored\r\n",
               SMS_HISTORY_FLASH_BASE);
#else
    (void)wasForeign;
#endif
    return ret;
}

uint16_t sms_history_default_last(void)
{
    return defaultStore.last;
}

int sms_history_default_set_delivery(const uint16_t slot,
                                     const uint8_t delivery)
{
    if (!defaultStoreInitialized)
        return -ENODEV;

    pthread_mutex_lock(&defaultMutex);
    const int ret = sms_history_set_delivery(&defaultStore, slot, delivery);
    pthread_mutex_unlock(&defaultMutex);
    return ret;
}

int sms_history_default_span(struct sms_history_span *span)
{
    if (!defaultStoreInitialized)
        return -ENODEV;

    pthread_mutex_lock(&defaultMutex);
    const int ret = sms_history_span(&defaultStore, span);
    pthread_mutex_unlock(&defaultMutex);
    return ret;
}

int sms_history_default_read_from(const uint16_t slot, const bool older,
                                  struct sms_history_entry *entries,
                                  const size_t capacity, size_t *count)
{
    if (!defaultStoreInitialized)
        return -ENODEV;

    pthread_mutex_lock(&defaultMutex);
    const int ret = sms_history_read_from(&defaultStore, slot, older, entries,
                                          capacity, count);
    pthread_mutex_unlock(&defaultMutex);
    return ret;
}

int sms_history_default_clear(void)
{
    if (!defaultStoreInitialized)
        return -ENODEV;

    pthread_mutex_lock(&defaultMutex);
    const int ret = sms_history_clear(&defaultStore);
    pthread_mutex_unlock(&defaultMutex);
    return ret;
}

int sms_history_default_read_recent(struct sms_history_entry *entries,
                                    const size_t capacity, size_t *count)
{
    if (!defaultStoreInitialized)
        return -ENODEV;

    pthread_mutex_lock(&defaultMutex);
    const int ret = sms_history_read_recent(&defaultStore, entries, capacity, count);
    pthread_mutex_unlock(&defaultMutex);
    return ret;
}
#endif