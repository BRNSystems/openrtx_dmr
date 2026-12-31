/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SMS_HISTORY_H
#define SMS_HISTORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SMS_HISTORY_TEXT_SIZE 68U
#define SMS_HISTORY_SECTOR_SIZE 4096U
#define SMS_HISTORY_SECTOR_COUNT 64U
#define SMS_HISTORY_RECORD_SIZE 112U
#define SMS_HISTORY_RECORDS_PER_SECTOR \
    (SMS_HISTORY_SECTOR_SIZE / SMS_HISTORY_RECORD_SIZE)
#define SMS_HISTORY_CAPACITY \
    (SMS_HISTORY_SECTOR_COUNT * SMS_HISTORY_RECORDS_PER_SECTOR)

enum sms_transport {
    SMS_TRANSPORT_RTTY = 1,
    SMS_TRANSPORT_POCSAG = 2,
    SMS_TRANSPORT_APRS = 3,
    SMS_TRANSPORT_DMR = 4,
    SMS_TRANSPORT_CW = 5,
    SMS_TRANSPORT_HELL = 6, ///< Sent only: nothing received is stored.
    SMS_TRANSPORT_DTMF = 7, ///< Sent only.
    SMS_TRANSPORT_M17 = 8,
    SMS_TRANSPORT_DMR_STANDARD = 9, ///< DMR, AnyTone DMR Standard format.
    SMS_TRANSPORT_DMR_ETSI = 10,    ///< DMR, ETSI IP text.
    SMS_TRANSPORT_DMR_HYTERA = 11,  ///< DMR, Hytera format.
    SMS_TRANSPORT_DMR_DEFINED = 12, ///< DMR, ETSI defined short data.
    SMS_TRANSPORT_MESH = 13,        ///< Mesh message, core/mesh.h.
    SMS_TRANSPORT_WEATHER = 14,     ///< Weather alert, received only.
    SMS_TRANSPORT_SELCALL = 15,     ///< 5-tone ID of a station, sent only.
    SMS_TRANSPORT_DSC = 16,         ///< Call of a ship, received only.
    SMS_TRANSPORT_BEACON = 17,      ///< 406 MHz distress beacon, received only.
    SMS_TRANSPORT_FLEX = 18,        ///< Page of a FLEX pager, received only.
};

/**
 * Flags of a stored message.
 */
enum sms_history_flag {
    SMS_HISTORY_SENT = 0x01,       ///< Sent by this radio, not received.
    SMS_HISTORY_ENCRYPTED = 0x02,  ///< It was encrypted on the air.
    SMS_HISTORY_UNREADABLE = 0x04, ///< Encrypted, and no key opens it.
    SMS_HISTORY_REPLAYED = 0x08,   ///< Encrypted, and came before.
};

/**
 * What became of a message sent, docs/specs/message-delivery.md.
 */
enum sms_delivery {
    SMS_DELIVERY_SENT = 0,  ///< Sent, nothing more is known.
    SMS_DELIVERY_CONFIRMED, ///< The recipient acknowledged it.
    SMS_DELIVERY_NO_ANSWER, ///< No acknowledgement came.
};

#define SMS_HISTORY_EPOCH_YEAR 2020U ///< Year of minute 0 of a message time.

struct sms_history_entry {
    uint32_t sequence;
    uint16_t slot; ///< Where the entry is stored, for sms_history_read_from().
    uint8_t delivery; ///< enum sms_delivery, of a message sent; not appended.
    uint8_t tag;      ///< Follows a message until it is stored; not stored.
    uint32_t source;
    uint32_t destination;
    uint32_t minutes; ///< UTC minutes since SMS_HISTORY_EPOCH_YEAR, 0 unknown.
    uint8_t transport;
    uint8_t text_length;
    uint8_t flags; ///< enum sms_history_flag.
    char text[SMS_HISTORY_TEXT_SIZE];
    char source_call[10];
    char destination_call[10];
};

struct sms_history_storage {
    int (*read)(void *context, uint32_t offset, void *data, size_t length);
    int (*write)(void *context, uint32_t offset, const void *data,
                 size_t length);
    int (*erase)(void *context, uint32_t offset, size_t length);
};

struct sms_history_store {
    struct sms_history_storage storage;
    void *context;
    uint16_t last; ///< Slot of the entry appended last.
    bool foreign;  ///< Erasing stopped: a sector held data not the inbox's.
};

/** Initialize a history store over a byte-addressed flash backend. */
int sms_history_init(struct sms_history_store *store,
                     const struct sms_history_storage *storage, void *context);

/**
 * Append a received message, retaining the newest flash-ring entries. A
 * sector is erased for new entries only if it is erased already or holds
 * inbox records: on any other data the store leaves it alone and appends
 * nothing from then on.
 *
 * @param store: history store.
 * @param entry: message to append.
 * @return 0, -EEXIST once a sector held other data, -EINVAL for an entry
 * that cannot be stored, or a negative errno value of the storage.
 */
int sms_history_append(struct sms_history_store *store,
                       const struct sms_history_entry *entry);

/**
 * Keep what became of a message sent, in the byte its slot has after the
 * records of the sector: the record itself is not written again.
 *
 * @param store: history store.
 * @param slot: slot of the message.
 * @param delivery: enum sms_delivery. A message confirmed stays confirmed.
 * @return 0, -EINVAL, or a negative errno value of the storage.
 */
int sms_history_set_delivery(struct sms_history_store *store,
                             const uint16_t slot, const uint8_t delivery);

/**
 * Messages stored, and where the newest and the oldest are.
 */
struct sms_history_span {
    uint32_t count;  ///< Messages stored.
    uint16_t newest; ///< Slot of the newest message.
    uint16_t oldest; ///< Slot of the oldest message.
};

/**
 * Count the messages stored, reading every slot: once, when the inbox opens.
 *
 * @param store: history store.
 * @param span: filled with the count and the newest and oldest slots.
 * @return 0, or a negative errno value of the storage.
 */
int sms_history_span(struct sms_history_store *store,
                     struct sms_history_span *span);

/**
 * Read messages from a slot on, towards older or newer ones, skipping
 * damaged slots: a page of the inbox, without reading the others.
 *
 * @param store: history store.
 * @param slot: slot of the first message read, as a span or an entry gives.
 * @param older: true to read towards older messages, false towards newer.
 * @param entries: destination, in the order read.
 * @param capacity: entries to read at most.
 * @param count: filled with the entries read, fewer at either end.
 * @return 0, or a negative errno value of the storage.
 */
int sms_history_read_from(struct sms_history_store *store, uint16_t slot,
                          bool older, struct sms_history_entry *entries,
                          size_t capacity, size_t *count);

/** Read the newest messages first, up to capacity entries. */
int sms_history_read_recent(struct sms_history_store *store,
                            struct sms_history_entry *entries, size_t capacity,
                            size_t *count);

/**
 * Transport of a DMR message format: SMS_TRANSPORT_DMR is Motorola TMS,
 * the others follow enum dmrSmsFormat.
 *
 * @param format: enum dmrSmsFormat.
 * @return enum sms_transport.
 */
uint8_t sms_history_dmrTransport(const uint8_t format);

/**
 * DMR message format of a transport.
 *
 * @param transport: enum sms_transport.
 * @return enum dmrSmsFormat, or -EINVAL for a transport other than DMR.
 */
int sms_history_dmrFormat(const uint8_t transport);

/**
 * Remove every message.
 *
 * @param store: history store.
 * @return 0, or a negative errno value of the storage.
 */
int sms_history_clear(struct sms_history_store *store);

/**
 * Minutes since the start of SMS_HISTORY_EPOCH_YEAR of a UTC date and time,
 * the time of a stored message.
 *
 * @param year: full year, e.g. 2026.
 * @param month: 1 to 12.
 * @param day: 1 to 31.
 * @param hour: 0 to 23.
 * @param minute: 0 to 59.
 * @return the minutes, 0 for a date before the epoch or past the 24 bits
 * a record holds.
 */
uint32_t sms_history_minutes(uint16_t year, uint8_t month, uint8_t day,
                             uint8_t hour, uint8_t minute);

/**
 * The UTC date and time of a message time.
 *
 * @param minutes: as sms_history_minutes() gives, not 0.
 * @param year, month, day, hour, minute: filled.
 */
void sms_history_date(uint32_t minutes, uint16_t *year, uint8_t *month,
                      uint8_t *day, uint8_t *hour, uint8_t *minute);

/** Initialize the target's reserved external-flash history ring. */
int sms_history_default_init(void);

/**
 * Append through the target's initialized external-flash history ring. With
 * ENABLE_STDIO it prints when the ring turns off on other data.
 */
int sms_history_default_append(const struct sms_history_entry *entry);

/** Slot of the entry appended last on the target's external-flash ring. */
uint16_t sms_history_default_last(void);

/** sms_history_set_delivery() on the target's external-flash ring. */
int sms_history_default_set_delivery(const uint16_t slot,
                                     const uint8_t delivery);

/** sms_history_span() on the target's external-flash ring. */
int sms_history_default_span(struct sms_history_span *span);

/** sms_history_read_from() on the target's external-flash ring. */
int sms_history_default_read_from(uint16_t slot, bool older,
                                  struct sms_history_entry *entries,
                                  size_t capacity, size_t *count);

/** sms_history_clear() on the target's external-flash ring. */
int sms_history_default_clear(void);

/** Read recent entries from the target's initialized external-flash ring. */
int sms_history_default_read_recent(struct sms_history_entry *entries,
                                    size_t capacity, size_t *count);

#ifdef __cplusplus
}
#endif

#endif // SMS_HISTORY_H