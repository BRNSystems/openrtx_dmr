/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSG_CONTACTS_H
#define MSG_CONTACTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/settings.h"
#include "core/text_file.h"
#include "protocols/data/sms_history.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The messenger's contacts and quick texts, files the user can also edit on
 * the PC:
 *
 *   /msg/contacts.csv   name,mode,address,key
 *                       e.g. Peter,m17,OM1ABC   or   Pager,pocsag,1234
 *   /msg/quick.txt      one message a line, '#' starts a comment
 *
 * The mode is one of the names msgContacts_modeName() gives; the address is
 * a callsign for APRS and M17, a number (DMR ID, RIC, station ID) otherwise.
 * The key, which most have not, is the name of one of core/msg_crypt.h.
 */

#define MSG_DIR "/msg"                        ///< Directory of the files.
#define MSG_CONTACTS_FILE "/msg/contacts.csv" ///< The contacts.
#define MSG_QUICK_FILE "/msg/quick.txt"       ///< The quick texts.
#define MSG_CONTACTS_MAX 64U                  ///< Contacts read, at most.
#define MSG_QUICK_MAX 16U                     ///< Quick texts read, at most.
#define MSG_NAME_SIZE 17U    ///< Bytes of a name, the NUL included.
#define MSG_ADDRESS_SIZE 10U ///< Bytes of an address, the NUL included.
#define MSG_KEY_SIZE 9U      ///< Bytes of the name of a key, with the NUL.
#define MSG_KEY_INVALID "?"  ///< Stands for a name that no key can have.
#define MSG_LINE_SIZE 72U    ///< Longest line of the files, with the NUL.

/**
 * A contact of the messenger.
 */
struct msgContact {
    char name[MSG_NAME_SIZE];       ///< Shown instead of the address.
    char address[MSG_ADDRESS_SIZE]; ///< Callsign or number.
    char key[MSG_KEY_SIZE];         ///< Texts are encrypted with it; "": not.
    uint8_t transport;              ///< enum sms_transport.
};

/**
 * The contacts of the file, on the heap.
 */
struct msgContacts {
    struct msgContact *contact; ///< MSG_CONTACTS_MAX entries, or NULL.
    size_t count;               ///< Entries used.
    uint16_t skipped;           ///< Lines of the file refused.
};

/**
 * The quick texts of the file, on the heap.
 */
struct msgQuick {
    char (*text)[SMS_HISTORY_TEXT_SIZE]; ///< MSG_QUICK_MAX texts, or NULL.
    size_t count;                        ///< Texts read.
};

/**
 * Name of a mode in the contacts file.
 *
 * @param transport: enum sms_transport.
 * @return the name, NULL for a transport a contact cannot have.
 */
const char *msgContacts_modeName(uint8_t transport);

/**
 * Whether a transport's address is a callsign rather than a number.
 *
 * @param transport: enum sms_transport.
 * @return true for APRS and M17.
 */
bool msgContacts_callsignAddress(uint8_t transport);

/**
 * Whether a key can have a name: letters, digits, '-' and '_'.
 *
 * @param name: the name.
 * @return true if so.
 */
bool msgContacts_keyValid(const char *name);

/**
 * Read a line of the contacts file.
 *
 * @param line: the line, changed in place.
 * @param contact: filled.
 * @return 0, 1 for the header, a comment or an empty line, -EINVAL for a
 * line that is not a contact.
 */
int msgContacts_parseLine(char *line, struct msgContact *contact);

/**
 * Write a contact as a line of the file, without the newline.
 *
 * @param contact: the contact.
 * @param line: filled, NUL terminated.
 * @param size: bytes of line, MSG_LINE_SIZE are enough.
 */
void msgContacts_formatLine(const struct msgContact *contact, char *line,
                            size_t size);

/**
 * Read the contacts file. A missing file is an empty list.
 *
 * @param list: filled; free it with msgContacts_free().
 * @param report: lines taken and refused, may be NULL.
 * @return 0, -ENOMEM, or the file system's error.
 */
int msgContacts_load(struct msgContacts *list, struct textReport *report);

/**
 * Write the contacts file whole, through a temporary file.
 *
 * @param list: the contacts.
 * @return 0, or the file system's error.
 */
int msgContacts_save(struct msgContacts *list);

/**
 * Free a list read by msgContacts_load().
 */
void msgContacts_free(struct msgContacts *list);

/**
 * Add a contact at the end of a list.
 *
 * @return 0, -ENOSPC on a full list, -EINVAL for an empty name or address.
 */
int msgContacts_add(struct msgContacts *list, const struct msgContact *contact);

/**
 * Replace a contact of a list.
 *
 * @return 0, -EINVAL for an empty name or address or an index past the end.
 */
int msgContacts_set(struct msgContacts *list, size_t index,
                    const struct msgContact *contact);

/**
 * Remove a contact from a list.
 */
void msgContacts_remove(struct msgContacts *list, size_t index);

/**
 * Whether two transports reach the same station with the same address: the
 * DMR formats all do.
 */
bool msgContacts_sameNetwork(uint8_t a, uint8_t b);

/**
 * The contact with this address on this transport.
 *
 * @param list: the contacts.
 * @param transport: enum sms_transport.
 * @param address: callsign (any case) or number.
 * @return its index, or -ENOENT.
 */
int msgContacts_find(const struct msgContacts *list, uint8_t transport,
                     const char *address);

/**
 * Address of the other end of a stored message: the destination of a sent
 * one, the sender of a received one, the RIC of a POCSAG page.
 *
 * @param entry: the message.
 * @param address: filled, MSG_ADDRESS_SIZE bytes.
 */
void msgContacts_peer(const struct sms_history_entry *entry, char *address);

/**
 * Read the quick texts file. A missing file is an empty list.
 *
 * @param list: filled; free it with msgQuick_free().
 * @return 0, -ENOMEM, or the file system's error.
 */
int msgQuick_load(struct msgQuick *list);

/**
 * Free a list read by msgQuick_load().
 */
void msgQuick_free(struct msgQuick *list);

/**
 * Move the message texts settings_t held for RTTY, POCSAG and CW, before
 * the messenger sent the text modes' messages, to the end of the quick
 * texts file. A text the file has already is not added again, nor the old
 * CW default "TEST". The texts moved are cleared in the settings, so it is
 * done once.
 *
 * @param settings: the settings, the texts moved cleared.
 * @return 0 when texts were added, 1 when there was nothing to add,
 * -ENOMEM, or the file system's error.
 */
int msgQuick_import(settings_t *settings);

#ifdef __cplusplus
}
#endif

#endif // MSG_CONTACTS_H
