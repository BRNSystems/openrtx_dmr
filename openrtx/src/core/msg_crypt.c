/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/msg_crypt.h"
#include "core/aes256.h"
#include "core/base64.h"
#include "core/csv.h"
#include "core/net_services.h"
#include "core/state.h"
#include "core/text_file.h"
#include "core/utils.h"
#include "peripherals/uid.h"
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MARK_CHARS (sizeof(MSG_CRYPT_MARK) - 1)
#define NUMBER_BYTES 3 ///< Of the radio, and of the counter.
#define NONCE_SENT (2 * NUMBER_BYTES)
#define TAG_BYTES 8
#define PACKET_MAX (NONCE_SENT + MSG_CRYPT_TEXT_MAX + TAG_BYTES)
#define NUMBER_MAX 0xFFFFFFU
#define LABEL "OpenRTX text"
#define LABEL_CHARS 12
#define PARTY_CHARS (MSG_ADDRESS_SIZE - 1)
#define EXTRA_BYTES (LABEL_CHARS + 1 + (2 * PARTY_CHARS))
#define M17_CALL_MAX 9 ///< Characters of a callsign on the air.
#define KEY_LINE 84 ///< A name, 64 digits and some room.
#define STATE_LINE 48
#define STATE_TMP MSG_CRYPT_STATE ".tmp"
#define HEARD_MAX 16

/**
 * What must outlive a restart: MSG_CRYPT_STATE.
 */
struct cryptState {
    uint32_t number; ///< Of this radio.
    uint32_t next;   ///< Counter of the next message.
    struct {
        uint32_t number;
        uint32_t counter; ///< The highest taken.
    } heard[HEARD_MAX];   ///< The first heardCount, oldest first.
    uint8_t heardCount;
    bool valid;
};

/**
 * The work on a message, on the heap: it is too much for a stack.
 */
struct work {
    struct aes256 aes;
    struct cryptState state;
    const char *keyName; ///< Wanted.
    uint8_t key[AES256_KEY_BYTES];
    uint8_t extra[EXTRA_BYTES];
    uint8_t nonce[AES256_NONCE_BYTES];
    uint8_t packet[PACKET_MAX + 1]; ///< As sent, behind the mark.
    uint8_t text[MSG_CRYPT_TEXT_MAX + 1];
    size_t textLen;
    char line[KEY_LINE];
    bool found; ///< The key, or one that opens the packet.
};

/**
 * What the counter of a message that was right says.
 */
enum age {
    AGE_NEW = 0,
    AGE_LAST, ///< The one taken last from that radio.
    AGE_OLD,  ///< An older one, or it cannot be told.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER; ///< Of the state.

/*
 * Keys
 */

static int hexDigit(const char c)
{
    if ((c >= '0') && (c <= '9'))
        return c - '0';
    if ((c >= 'a') && (c <= 'f'))
        return c - 'a' + 10;
    if ((c >= 'A') && (c <= 'F'))
        return c - 'A' + 10;
    return -1;
}

/*
 * Read a line of the keys.
 *
 * @param name: set to the name, in the line.
 * @param key: AES256_KEY_BYTES bytes, or NULL.
 * @return true if it is one.
 */
static bool parseKey(char *line, const char **name, uint8_t *key)
{
    char *digits = (line != NULL) ? strchr(line, ',') : NULL;

    if ((digits == NULL) || (line[0] == '#'))
        return false;
    *digits++ = '\0';
    if (!msgContacts_keyValid(line)
        || (strspn(digits, "0123456789abcdefABCDEF") != (2 * AES256_KEY_BYTES))
        || (digits[2 * AES256_KEY_BYTES] != '\0'))
        return false;

    for (size_t i = 0; (key != NULL) && (i < AES256_KEY_BYTES); i++)
        key[i] = (hexDigit(digits[2 * i]) << 4) | hexDigit(digits[(2 * i) + 1]);
    *name = line;
    return true;
}

static void onWantedKey(void *ctx, char *line, uint16_t lineNo)
{
    struct work *w = ctx;
    const char *name;
    uint8_t key[AES256_KEY_BYTES];

    (void)lineNo;
    if (!w->found && parseKey(line, &name, key)
        && (strcmp(name, w->keyName) == 0)) {
        memcpy(w->key, key, sizeof(key));
        w->found = true;
    }
    aes256_wipe(key, sizeof(key));
}

/**
 * Names of the keys.
 */
struct names {
    char name[MSG_CRYPT_KEYS_MAX][MSG_KEY_SIZE];
    size_t count;
};

static void onName(void *ctx, char *line, uint16_t lineNo)
{
    struct names *list = ctx;
    const char *name;

    (void)lineNo;
    if ((list->count < MSG_CRYPT_KEYS_MAX) && parseKey(line, &name, NULL))
        strcpy(list->name[list->count++], name);
}

void msgCrypt_nextKey(char *name, const bool up)
{
    struct names list = { .count = 0 };
    char line[KEY_LINE];
    size_t at = 0; // 0 is none

    textFile_read(MSG_CRYPT_KEYS, line, sizeof(line), onName, &list);
    aes256_wipe(line, sizeof(line));
    for (size_t i = 0; i < list.count; i++) {
        if (strcmp(list.name[i], name) == 0)
            at = i + 1;
    }

    at = (at + (up ? 1 : list.count)) % (list.count + 1);
    strcpy(name, (at == 0) ? "" : list.name[at - 1]);
}

/*
 * State
 */

static void onState(void *ctx, char *line, uint16_t lineNo)
{
    struct cryptState *s = ctx;
    char *field[3];
    uint32_t value[3];

    // This radio: its chip, its number, its counter
    const size_t wanted = (lineNo == 1) ? 3 : 2;
    if ((line == NULL)
        || (csv_split(line, field, ARRAY_SIZE(field)) != (int)wanted)) {
        s->valid = false;
        return;
    }
    for (size_t i = 0; i < wanted; i++)
        value[i] = strtoul(field[i], NULL, 10);

    if (lineNo == 1) {
        // The state of another radio, copied with its keys, is not ours
        s->valid = (value[0] == uid_get()) && (value[1] <= NUMBER_MAX);
        s->number = value[1];
        s->next = value[2];
    } else if (s->heardCount < HEARD_MAX) {
        s->heard[s->heardCount].number = value[0];
        s->heard[s->heardCount].counter = value[1];
        s->heardCount++;
    }
}

/*
 * @return 0, or an error: then no nonce is safe.
 */
static int loadState(struct work *w)
{
    struct cryptState *s = &w->state;

    memset(s, 0, sizeof(*s));
    const int ret = textFile_read(MSG_CRYPT_STATE, w->line, STATE_LINE, onState,
                                  s);
    if ((ret != 0) && (ret != -ENOENT))
        return ret;

    if (!s->valid) {
        memset(s, 0, sizeof(*s));
        s->number = netServices_random() & NUMBER_MAX;
    }
    return 0;
}

static int saveState(struct work *w)
{
    const struct cryptState *s = &w->state;
    struct fsFile *file;
    int ret = textFile_create(&file, MSG_CRYPT_DIR, STATE_TMP);

    if (ret < 0)
        return ret;

    snprintf(w->line, sizeof(w->line), "%lu,%lu,%lu\n",
             (unsigned long)uid_get(), (unsigned long)s->number,
             (unsigned long)s->next);
    ret = textFile_put(file, w->line);
    for (size_t i = 0; (i < s->heardCount) && (ret == 0); i++) {
        snprintf(w->line, sizeof(w->line), "%lu,%lu\n",
                 (unsigned long)s->heard[i].number,
                 (unsigned long)s->heard[i].counter);
        ret = textFile_put(file, w->line);
    }

    return textFile_commit(file, STATE_TMP, MSG_CRYPT_STATE, ret);
}

static void putNumber(uint8_t *p, const uint32_t number)
{
    p[0] = number >> 16;
    p[1] = number >> 8;
    p[2] = number;
}

static uint32_t getNumber(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | (p[1] << 8) | p[2];
}

/*
 * Take a nonce that was never used, and write that it is.
 */
static int takeNonce(struct work *w, uint8_t *sent)
{
    struct cryptState *s = &w->state;

    pthread_mutex_lock(&mutex);
    int ret = loadState(w);
    if (ret == 0) {
        if (s->next > NUMBER_MAX) {
            s->number = netServices_random() & NUMBER_MAX;
            s->next = 0;
        }
        putNumber(sent, s->number);
        putNumber(sent + NUMBER_BYTES, s->next);
        s->next++;
        ret = saveState(w);
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

/*
 * Tell whether a message that was right is a new one; if so, remember it.
 */
static enum age takeCounter(struct work *w, const uint32_t number,
                            const uint32_t counter)
{
    struct cryptState *s = &w->state;
    enum age age = AGE_OLD;
    size_t i = 0;

    pthread_mutex_lock(&mutex);
    if (loadState(w) != 0)
        goto done; // Taken for an old one, as it cannot be told

    while ((i < s->heardCount) && (s->heard[i].number != number))
        i++;
    if ((i < s->heardCount) && (counter <= s->heard[i].counter)) {
        // No nonce is used twice: the same one and a right tag, the same frame
        if (counter == s->heard[i].counter)
            age = AGE_LAST;
        goto done;
    }

    if ((i == s->heardCount) && (s->heardCount == HEARD_MAX))
        i = 0; // The oldest gives way
    if (i < s->heardCount) {
        s->heardCount--;
        memmove(&s->heard[i], &s->heard[i + 1],
                (s->heardCount - i) * sizeof(s->heard[0]));
    }
    s->heard[s->heardCount].number = number;
    s->heard[s->heardCount].counter = counter;
    s->heardCount++;
    if (saveState(w) == 0)
        age = AGE_NEW;

done:
    pthread_mutex_unlock(&mutex);
    return age;
}

/*
 * Messages
 */

static bool carries(const uint8_t transport)
{
    return (transport == SMS_TRANSPORT_M17)
        || (sms_history_dmrFormat(transport) >= 0);
}

static void putParty(uint8_t *to, const uint8_t transport, const char *address)
{
    char number[12];

    if (transport != SMS_TRANSPORT_M17) {
        snprintf(number, sizeof(number), "%lu", strtoul(address, NULL, 10));
        address = number;
    }
    for (size_t i = 0; (i < PARTY_CHARS) && (address[i] != '\0'); i++)
        to[i] = toupper((unsigned char)address[i]);
}

/*
 * What is proven with the text: who sends it to whom, and in which mode.
 */
static void makeExtra(struct work *w, const uint8_t transport, const char *from,
                      const char *to)
{
    memset(w->extra, 0, sizeof(w->extra));
    memcpy(w->extra, LABEL, LABEL_CHARS);
    w->extra[LABEL_CHARS] = (transport == SMS_TRANSPORT_M17) ? 'M' : 'D';
    putParty(w->extra + LABEL_CHARS + 1, transport, from);
    putParty(w->extra + LABEL_CHARS + 1 + PARTY_CHARS, transport, to);
}

static struct aesCcm prepare(struct work *w)
{
    const struct aesCcm ccm = {
        .aes = &w->aes,
        .nonce = w->nonce,
        .extra = w->extra,
        .extraLen = sizeof(w->extra),
        .tagLen = TAG_BYTES,
    };

    aes256_init(&w->aes, w->key);
    memset(w->nonce, 0, sizeof(w->nonce));
    memcpy(w->nonce, w->packet, NONCE_SENT);
    return ccm;
}

static void freeWork(struct work *w)
{
    aes256_wipe(w, sizeof(*w));
    free(w);
}

const char *msgCrypt_keyOf(const struct msgContacts *list,
                           const uint8_t transport, const char *address)
{
    const bool isCall = msgContacts_callsignAddress(transport);
    const char *key = NULL;

    for (size_t i = 0; i < list->count; i++) {
        const struct msgContact *c = &list->contact[i];
        const bool same = isCall ? (strcasecmp(c->address, address) == 0) :
                                   (strtoul(c->address, NULL, 10)
                                    == strtoul(address, NULL, 10));

        if (!same || !msgContacts_sameNetwork(c->transport, transport))
            continue;
        // Twice in the contacts: the one with a key counts
        if ((key == NULL) || (key[0] == '\0'))
            key = c->key;
    }

    return key;
}

/*
 * The key of a recipient.
 *
 * @param name: MSG_KEY_SIZE bytes, "" for none.
 * @return 0, or why it cannot be told.
 */
static int findKeyName(const uint8_t transport, const char *address, char *name)
{
    struct msgContacts list;
    int ret = msgContacts_load(&list, NULL);

    if (ret == 0) {
        const char *key = msgCrypt_keyOf(&list, transport, address);
        strcpy(name, (key != NULL) ? key : "");
        // It may be in a line that could not be read
        if ((name[0] == '\0') && (list.skipped != 0))
            ret = -EBADMSG;
    }
    msgContacts_free(&list);

    return ret;
}

static int seal(struct work *w, const uint8_t transport, const char *address,
                const char *text, char *frame)
{
    const size_t len = strlen(text);
    char from[12];

    int ret = textFile_read(MSG_CRYPT_KEYS, w->line, sizeof(w->line),
                            onWantedKey, w);
    if (ret != 0)
        return ret;
    if (!w->found)
        return -ENOENT;
    ret = takeNonce(w, w->packet);
    if (ret != 0)
        return ret;

    snprintf(from, sizeof(from), "%lu", (unsigned long)state.settings.dmr_id);
    makeExtra(w, transport,
              (transport == SMS_TRANSPORT_M17) ? state.settings.callsign : from,
              address);
    const struct aesCcm ccm = prepare(w);
    memcpy(w->packet + NONCE_SENT, text, len);
    aesCcm_seal(&ccm, w->packet + NONCE_SENT, len,
                w->packet + NONCE_SENT + len);
    memcpy(frame, MSG_CRYPT_MARK, MARK_CHARS);
    base64_encode(w->packet, NONCE_SENT + len + TAG_BYTES, frame + MARK_CHARS);
    return MSG_CRYPT_SEALED;
}

/*
 * M17 sends a callsign of up to nine characters, and one it has no code for
 * as a blank: with others the text would go to another address than the one
 * looked up. M17 specification, "Address Encoding".
 */
static bool m17Address(const char *address)
{
    static const char codes[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/.";
    const size_t len = strlen(address);

    return (len <= M17_CALL_MAX) && (strspn(address, codes) == len);
}

int msgCrypt_seal(const uint8_t transport, const char *address,
                  const char *text, char *frame)
{
    char keyName[MSG_KEY_SIZE];

    if (state.settings.msgEncrypt == 0)
        return MSG_CRYPT_CLEAR;

    if ((transport == SMS_TRANSPORT_M17) && (m17Address(address) == false))
        return -EINVAL;

    int ret = findKeyName(transport, address, keyName);
    if (ret != 0)
        return ret;
    if (keyName[0] == '\0')
        return MSG_CRYPT_CLEAR;
    if (!carries(transport))
        return -ENOTSUP;
    if (strlen(text) > MSG_CRYPT_TEXT_MAX)
        return -EMSGSIZE;

    struct work *w = calloc(1, sizeof(*w));
    if (w == NULL)
        return -ENOMEM;
    w->keyName = keyName;
    ret = seal(w, transport, address, text, frame);
    freeWork(w);
    return ret;
}

/*
 * Try a key.
 */
static void onKeyToTry(void *ctx, char *line, uint16_t lineNo)
{
    struct work *w = ctx;
    const char *name;

    (void)lineNo;
    if (w->found || !parseKey(line, &name, w->key))
        return;

    const struct aesCcm ccm = prepare(w);
    memcpy(w->text, w->packet + NONCE_SENT, w->textLen);
    w->found = aesCcm_open(&ccm, w->text, w->textLen,
                           w->packet + NONCE_SENT + w->textLen)
            == 0;
}

/*
 * Set the flags and the text of a message.
 *
 * @return false if it is the last one again.
 */
static bool openFrame(struct work *w, struct sms_history_entry *entry)
{
    const int len = base64_decode(entry->text + MARK_CHARS, w->packet,
                                  PACKET_MAX);

    entry->flags |= SMS_HISTORY_UNREADABLE;
    if (len <= (NONCE_SENT + TAG_BYTES))
        return true;
    w->textLen = len - NONCE_SENT - TAG_BYTES;

    if (entry->transport == SMS_TRANSPORT_M17) {
        makeExtra(w, entry->transport, entry->source_call,
                  entry->destination_call);
    } else {
        char from[12];
        char to[12];
        snprintf(from, sizeof(from), "%lu", (unsigned long)entry->source);
        snprintf(to, sizeof(to), "%lu", (unsigned long)entry->destination);
        makeExtra(w, entry->transport, from, to);
    }

    textFile_read(MSG_CRYPT_KEYS, w->line, sizeof(w->line), onKeyToTry, w);
    if (!w->found)
        return true;

    entry->flags &= ~SMS_HISTORY_UNREADABLE;
    const enum age age = takeCounter(w, getNumber(w->packet),
                                     getNumber(w->packet + NUMBER_BYTES));
    if (age == AGE_LAST)
        return false;
    if (age == AGE_OLD) {
        entry->flags |= SMS_HISTORY_REPLAYED;
        return true;
    }

    memset(entry->text, 0, sizeof(entry->text));
    memcpy(entry->text, w->text, w->textLen);
    entry->text_length = w->textLen;
    return true;
}

bool msgCrypt_open(struct sms_history_entry *entry)
{
    if ((state.settings.msgEncrypt == 0) || !carries(entry->transport)
        || ((entry->flags & SMS_HISTORY_SENT) != 0)
        || !msgCrypt_isFrame(entry->text))
        return true;

    struct work *w = calloc(1, sizeof(*w));
    entry->flags |= SMS_HISTORY_ENCRYPTED;
    if (w == NULL) {
        entry->flags |= SMS_HISTORY_UNREADABLE;
        return true;
    }
    const bool shown = openFrame(w, entry);
    freeWork(w);
    return shown;
}
