/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSG_CRYPT_H
#define MSG_CRYPT_H

#include "core/msg_contacts.h"
#include "protocols/data/sms_history.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Encrypted texts between own radios over M17 and DMR,
 * docs/specs/message-encryption.md. Whoever sends a text passes it through
 * msgCrypt_seal() first. The file system is used: not from the rtx thread.
 */

#define MSG_CRYPT_DIR "/keys" ///< Closed in core/net_guard.c.
#define MSG_CRYPT_KEYS "/keys/messages.csv"
#define MSG_CRYPT_STATE "/keys/state.csv"
#define MSG_CRYPT_KEYS_MAX 8
#define MSG_CRYPT_TEXT_MAX 32  ///< Longest text.
#define MSG_CRYPT_FRAME_MAX 64 ///< Longest frame, without the NUL.
#define MSG_CRYPT_MARK "~E"    ///< A frame begins with it.

/**
 * What a text to send comes to.
 */
enum msgCryptResult {
    MSG_CRYPT_CLEAR = 0, ///< Goes out as it is.
    MSG_CRYPT_SEALED,    ///< The frame goes out instead.
};

/**
 * Encrypt a text, if its recipient has a key.
 *
 * @param transport: enum sms_transport.
 * @param address: callsign or number of the recipient.
 * @param text: the text.
 * @param frame: MSG_CRYPT_FRAME_MAX + 1 bytes; what to send when the text is
 * encrypted.
 * @return enum msgCryptResult. Negative, the text must not be sent: -EMSGSIZE
 * too long, -ENOENT the key is missing, -ENOTSUP not in this mode, -EBADMSG
 * the contacts have lines that cannot be read, -EINVAL a callsign that M17
 * cannot send as it is, or another error of the memory or the files.
 */
int msgCrypt_seal(const uint8_t transport, const char *address,
                  const char *text, char *frame);

/**
 * Decrypt a text received, if it is encrypted, and set its flags. Whoever
 * acknowledges it does so unless SMS_HISTORY_REPLAYED is set.
 *
 * @param entry: the message.
 * @return false if it is the very frame taken last from that radio, sent once
 * more: the user has it already.
 */
bool msgCrypt_open(struct sms_history_entry *entry);

/**
 * @param text: a text received.
 * @return true if it looks like a frame. For any thread.
 */
static inline bool msgCrypt_isFrame(const char *text)
{
    return strncmp(text, MSG_CRYPT_MARK, sizeof(MSG_CRYPT_MARK) - 1) == 0;
}

/**
 * Find the key a recipient has in the contacts.
 *
 * @param list: the contacts.
 * @param transport: enum sms_transport.
 * @param address: callsign or number of the recipient.
 * @return the name of the key, "" for a contact without one, NULL if it is
 * no contact.
 */
const char *msgCrypt_keyOf(const struct msgContacts *list,
                           const uint8_t transport, const char *address);

/**
 * Step through the names of the keys, and none.
 *
 * @param name: MSG_KEY_SIZE bytes: the present one, replaced by the next.
 * @param up: forwards, else backwards.
 */
void msgCrypt_nextKey(char *name, const bool up);

#ifdef __cplusplus
}
#endif

#endif // MSG_CRYPT_H
