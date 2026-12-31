/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/msg_contacts.h"
#include "core/csv.h"
#include "core/fs.h"
#include "core/utils.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define TMP_PATH MSG_CONTACTS_FILE ".tmp"
#define HEADER "name,mode,address,key"
#define OLD_CW_DEFAULT "TEST" ///< cw_text of the defaults, never typed.

/**
 * Columns of the contacts file.
 */
enum column {
    COL_NAME = 0,
    COL_MODE,
    COL_ADDRESS,
    COL_NEEDED,
    COL_KEY = COL_NEEDED, ///< Most lines are without it.
    COL_COUNT,
};

/**
 * A mode of the contacts file.
 */
struct mode {
    const char *name;  ///< As written in the file.
    uint8_t transport; ///< enum sms_transport.
};

static const struct mode modes[] = {
    { "pocsag", SMS_TRANSPORT_POCSAG },
    { "rtty", SMS_TRANSPORT_RTTY },
    { "aprs", SMS_TRANSPORT_APRS },
    { "m17", SMS_TRANSPORT_M17 },
    { "mesh", SMS_TRANSPORT_MESH },
    { "dmr", SMS_TRANSPORT_DMR },
    { "dmr-standard", SMS_TRANSPORT_DMR_STANDARD },
    { "dmr-etsi", SMS_TRANSPORT_DMR_ETSI },
    { "dmr-hytera", SMS_TRANSPORT_DMR_HYTERA },
    { "dmr-defined", SMS_TRANSPORT_DMR_DEFINED },
};

/**
 * A read of the contacts file.
 */
struct loader {
    struct msgContacts *list;  ///< Contacts read.
    struct textReport *report; ///< Lines counted.
};

const char *msgContacts_modeName(const uint8_t transport)
{
    for (size_t i = 0; i < ARRAY_SIZE(modes); i++) {
        if (modes[i].transport == transport)
            return modes[i].name;
    }

    return NULL;
}

bool msgContacts_callsignAddress(const uint8_t transport)
{
    return (transport == SMS_TRANSPORT_APRS)
        || (transport == SMS_TRANSPORT_M17)
        || (transport == SMS_TRANSPORT_WEATHER)
        || (transport == SMS_TRANSPORT_DSC)
        || (transport == SMS_TRANSPORT_BEACON);
}

/*
 * Whether an address is valid for a transport: a callsign of letters,
 * digits, '-' and '/', or a number of up to 8 digits.
 */
static bool addressValid(const uint8_t transport, const char *address)
{
    const size_t len = strlen(address);

    if ((len == 0U) || (len >= MSG_ADDRESS_SIZE))
        return false;

    for (size_t i = 0; i < len; i++) {
        const unsigned char c = (unsigned char)address[i];
        if (msgContacts_callsignAddress(transport)) {
            if (!isalnum(c) && (c != '-') && (c != '/'))
                return false;
        } else if (!isdigit(c) || (i >= 8U)) {
            return false;
        }
    }

    return true;
}

bool msgContacts_keyValid(const char *name)
{
    size_t len = 0;

    for (; name[len] != '\0'; len++) {
        const unsigned char c = (unsigned char)name[len];
        if (!isalnum(c) && (c != '-') && (c != '_'))
            return false;
    }

    return (len > 0U) && (len < MSG_KEY_SIZE);
}

int msgContacts_parseLine(char *line, struct msgContact *contact)
{
    char *field[COL_COUNT];

    while (*line == ' ')
        line++;
    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;

    const int count = csv_split(line, field, ARRAY_SIZE(field));
    if (count < (int)COL_NEEDED)
        return -EINVAL;
    if (strcmp(field[COL_NAME], "name") == 0)
        return 1;

    memset(contact, 0, sizeof(*contact));
    for (size_t i = 0; i < ARRAY_SIZE(modes); i++) {
        if (strcasecmp(field[COL_MODE], modes[i].name) == 0)
            contact->transport = modes[i].transport;
    }

    const size_t nameLen = strlen(field[COL_NAME]);
    if ((contact->transport == 0U) || (nameLen == 0U)
        || (nameLen >= sizeof(contact->name))
        || !addressValid(contact->transport, field[COL_ADDRESS]))
        return -EINVAL;

    memcpy(contact->name, field[COL_NAME], nameLen);
    strcpy(contact->address, field[COL_ADDRESS]);
    if (msgContacts_callsignAddress(contact->transport)) {
        for (char *c = contact->address; *c != '\0'; c++)
            *c = (char)toupper((unsigned char)*c);
    }

    // With a key that cannot be: nothing may go to it in clear
    if ((count > (int)COL_KEY) && (field[COL_KEY][0] != '\0'))
        strcpy(contact->key, msgContacts_keyValid(field[COL_KEY]) ?
                                 field[COL_KEY] :
                                 MSG_KEY_INVALID);

    return 0;
}

void msgContacts_formatLine(const struct msgContact *contact, char *line,
                            const size_t size)
{
    const char *mode = msgContacts_modeName(contact->transport);

    line[0] = '\0';
    csv_append(line, size, contact->name);
    csv_append(line, size, (mode != NULL) ? mode : "");
    csv_append(line, size, contact->address);
    if (contact->key[0] != '\0')
        csv_append(line, size, contact->key);
}

static void onLine(void *ctx, char *line, uint16_t lineNo)
{
    struct loader *ld = ctx;
    struct msgContact contact;

    int ret = (line != NULL) ? msgContacts_parseLine(line, &contact) : -E2BIG;
    if (ret == 0)
        ret = msgContacts_add(ld->list, &contact);

    textFile_count(ld->report, ret, MSG_CONTACTS_FILE, lineNo);
}

int msgContacts_load(struct msgContacts *list, struct textReport *report)
{
    struct textReport local = { 0 };
    char line[MSG_LINE_SIZE];

    list->count = 0U;
    list->skipped = 0U;
    list->contact = malloc(MSG_CONTACTS_MAX * sizeof(struct msgContact));
    if (list->contact == NULL)
        return -ENOMEM;

    struct loader ld = {
        .list = list,
        .report = (report != NULL) ? report : &local,
    };
    memset(ld.report, 0, sizeof(*ld.report));

    const int ret = textFile_read(MSG_CONTACTS_FILE, line, sizeof(line), onLine,
                                  &ld);
    list->skipped = ld.report->skipped;
    return (ret == -ENOENT) ? 0 : ret;
}

int msgContacts_save(struct msgContacts *list)
{
    struct fsFile *file;
    char line[MSG_LINE_SIZE];

    int ret = textFile_create(&file, MSG_DIR, TMP_PATH);
    if (ret < 0)
        return ret;

    ret = textFile_put(file, HEADER "\n");
    for (size_t i = 0; (i < list->count) && (ret == 0); i++) {
        msgContacts_formatLine(&list->contact[i], line, sizeof(line));
        ret = textFile_put(file, line);
        if (ret == 0)
            ret = textFile_put(file, "\n");
    }

    return textFile_commitKeep(file, TMP_PATH, MSG_CONTACTS_FILE, ret,
                               &list->skipped);
}

void msgContacts_free(struct msgContacts *list)
{
    free(list->contact);
    list->contact = NULL;
    list->count = 0U;
}

int msgContacts_add(struct msgContacts *list, const struct msgContact *contact)
{
    if ((contact->name[0] == '\0')
        || !addressValid(contact->transport, contact->address))
        return -EINVAL;
    if (list->contact == NULL)
        return -ENOMEM; // They could not be read
    if (list->count >= MSG_CONTACTS_MAX)
        return -ENOSPC;

    list->contact[list->count] = *contact;
    list->count++;
    return 0;
}

int msgContacts_set(struct msgContacts *list, const size_t index,
                    const struct msgContact *contact)
{
    if ((index >= list->count) || (contact->name[0] == '\0')
        || !addressValid(contact->transport, contact->address))
        return -EINVAL;

    list->contact[index] = *contact;
    return 0;
}

void msgContacts_remove(struct msgContacts *list, const size_t index)
{
    if (index >= list->count)
        return;

    memmove(&list->contact[index], &list->contact[index + 1U],
            (list->count - index - 1U) * sizeof(struct msgContact));
    list->count--;
}

bool msgContacts_sameNetwork(const uint8_t a, const uint8_t b)
{
    return (a == b)
        || ((sms_history_dmrFormat(a) >= 0) && (sms_history_dmrFormat(b) >= 0));
}

int msgContacts_find(const struct msgContacts *list, const uint8_t transport,
                     const char *address)
{
    for (size_t i = 0; i < list->count; i++) {
        const struct msgContact *c = &list->contact[i];
        if (msgContacts_sameNetwork(c->transport, transport)
            && (strcasecmp(c->address, address) == 0))
            return (int)i;
    }

    return -ENOENT;
}

void msgContacts_peer(const struct sms_history_entry *entry, char *address)
{
    const bool sent = (entry->flags & SMS_HISTORY_SENT) != 0U;

    if (msgContacts_callsignAddress(entry->transport)) {
        const char *call = sent ? entry->destination_call : entry->source_call;
        strncpy(address, call, MSG_ADDRESS_SIZE - 1U);
        address[MSG_ADDRESS_SIZE - 1U] = '\0';
        return;
    }

    // A page carries no sender: its RIC stands for the other end
    uint32_t number = sent ? entry->destination : entry->source;
    if (entry->transport == SMS_TRANSPORT_POCSAG)
        number = entry->destination;

    // Addresses are 24 bits at most: 8 digits
    snprintf(address, MSG_ADDRESS_SIZE, "%lu",
             (unsigned long)(number & 0xFFFFFFUL));
}

static void onQuickLine(void *ctx, char *line, uint16_t lineNo)
{
    struct msgQuick *list = ctx;

    (void)lineNo;
    if ((line == NULL) || (line[0] == '\0') || (line[0] == '#')
        || (list->count >= MSG_QUICK_MAX))
        return;

    strncpy(list->text[list->count], line, SMS_HISTORY_TEXT_SIZE - 1U);
    list->text[list->count][SMS_HISTORY_TEXT_SIZE - 1U] = '\0';
    list->count++;
}

int msgQuick_load(struct msgQuick *list)
{
    char line[MSG_LINE_SIZE];

    list->count = 0U;
    list->text = malloc(MSG_QUICK_MAX * sizeof(*list->text));
    if (list->text == NULL)
        return -ENOMEM;

    const int ret = textFile_read(MSG_QUICK_FILE, line, sizeof(line),
                                  onQuickLine, list);
    return (ret == -ENOENT) ? 0 : ret;
}

void msgQuick_free(struct msgQuick *list)
{
    free(list->text);
    list->text = NULL;
    list->count = 0U;
}

/*
 * Whether a text is in a list of quick texts.
 */
static bool quickHas(const struct msgQuick *list, const char *text)
{
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->text[i], text) == 0)
            return true;
    }

    return false;
}

/*
 * Add texts at the end of the quick texts file, on lines of their own.
 */
static int quickAppend(const char *const *text, const size_t count)
{
    struct fsFile *file;
    char last = '\n';

    int ret = fs_mkdir(MSG_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    ret = fs_open(&file, MSG_QUICK_FILE,
                  FS_O_READ | FS_O_WRITE | FS_O_CREATE | FS_O_APPEND);
    if (ret < 0)
        return ret;

    // A last line without its newline gets one first
    const int size = fs_size(file);
    ret = (size < 0) ? size : 0;
    if (size > 0) {
        ret = fs_seek(file, (uint32_t)size - 1U);
        if (ret == 0)
            ret = fs_read(file, &last, 1U);
        ret = (ret < 0) ? ret : 0;
    }
    if ((ret == 0) && (last != '\n'))
        ret = textFile_put(file, "\n");

    for (size_t i = 0; (i < count) && (ret == 0); i++) {
        ret = textFile_put(file, text[i]);
        if (ret == 0)
            ret = textFile_put(file, "\n");
    }

    const int closed = fs_close(file);
    return (ret < 0) ? ret : closed;
}

int msgQuick_import(settings_t *settings)
{
    // settings_t is packed: the texts are char arrays, read in place
    char *const fields[] = {
        settings->rtty_text,
        settings->pocsag_text,
        settings->cw_text,
    };
    const size_t sizes[] = {
        sizeof(settings->rtty_text),
        sizeof(settings->pocsag_text),
        sizeof(settings->cw_text),
    };
    const char *add[ARRAY_SIZE(fields)];
    struct msgQuick list;
    size_t count = 0;

    int ret = msgQuick_load(&list);
    if (ret < 0) {
        msgQuick_free(&list);
        return ret;
    }

    for (size_t i = 0; i < ARRAY_SIZE(fields); i++) {
        char *text = fields[i];
        text[sizes[i] - 1U] = '\0';
        if ((text[0] == '\0') || quickHas(&list, text))
            continue;
        if ((text == settings->cw_text) && (strcmp(text, OLD_CW_DEFAULT) == 0))
            continue;

        // Two modes may have held the same text
        bool twice = false;
        for (size_t j = 0; j < count; j++)
            twice |= (strcmp(add[j], text) == 0);
        if (!twice)
            add[count++] = text;
    }
    msgQuick_free(&list);

    ret = (count > 0U) ? quickAppend(add, count) : 1;
    if (ret < 0)
        return ret;

    for (size_t i = 0; i < ARRAY_SIZE(fields); i++)
        memset(fields[i], 0, sizes[i]);

    return ret;
}
