/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/totp.h"
#include "core/sha1.h"
#include "core/text_file.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNIX_2000 946684800U ///< 2000-01-01 in seconds since 1970.
#define COUNTER_SIZE 8U
#define BASE32_BITS 5U
#define DIGITS_MIN 6U
#define PERIOD_MIN 10U
#define PERIOD_MAX 120U
#define FIELDS 4U
#define LINE_SIZE 160U ///< A name, 64 bytes in Base32 and the numbers.

int totp_base32(const char *text, uint8_t *data, const size_t size)
{
    uint32_t bits = 0;
    uint32_t held = 0; ///< Bits not written yet.
    size_t length = 0;

    for (const char *c = text; (*c != '\0') && (*c != '='); c++) {
        const char letter = (char)toupper((unsigned char)*c);

        if ((letter == ' ') || (letter == '-'))
            continue;
        if ((letter >= 'A') && (letter <= 'Z'))
            bits = (bits << BASE32_BITS) | (uint32_t)(letter - 'A');
        else if ((letter >= '2') && (letter <= '7'))
            bits = (bits << BASE32_BITS) | (uint32_t)(letter - '2' + 26);
        else
            return -EINVAL;

        held += BASE32_BITS;
        if (held < 8U)
            continue;
        if (length >= size)
            return -EINVAL;
        held -= 8U;
        data[length++] = (uint8_t)(bits >> held);
    }

    return (int)length;
}

void totp_hotp(const struct totpEntry *entry, const uint64_t counter,
               char *code)
{
    uint8_t message[COUNTER_SIZE];
    uint8_t mac[SHA1_SIZE];

    for (size_t i = 0; i < COUNTER_SIZE; i++)
        message[i] = (uint8_t)(counter >> (56U - (8U * i)));
    sha1_hmac(entry->key, entry->keyLength, message, sizeof(message), mac);

    // Dynamic truncation, RFC 4226, 5.3
    const uint8_t *part = &mac[mac[SHA1_SIZE - 1U] & 0x0F];
    uint32_t value = ((uint32_t)(part[0] & 0x7F) << 24)
                   | ((uint32_t)part[1] << 16) | ((uint32_t)part[2] << 8)
                   | part[3];
    code[entry->digits] = '\0';
    for (size_t i = entry->digits; i > 0; i--) {
        code[i - 1U] = (char)('0' + (value % 10U));
        value /= 10U;
    }
}

uint32_t totp_code(const struct totpEntry *entry, const uint32_t time,
                   char *code)
{
    const uint64_t now = (uint64_t)time + UNIX_2000;

    totp_hotp(entry, now / entry->period, code);
    return entry->period - (uint32_t)(now % entry->period);
}

/*
 * A number of the line, or its default without one.
 */
static int parseNumber(const char *text, const uint8_t low, const uint8_t high,
                       const uint8_t normal, uint8_t *value)
{
    char *end;

    *value = normal;
    if ((text == NULL) || (text[0] == '\0'))
        return 0;

    const unsigned long number = strtoul(text, &end, 10);
    if ((*end != '\0') || (number < low) || (number > high))
        return -EINVAL;

    *value = (uint8_t)number;
    return 0;
}

int totp_parseLine(char *line, struct totpEntry *entry)
{
    char *field[FIELDS] = { NULL };

    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;

    field[0] = line;
    for (size_t i = 1; i < FIELDS; i++) {
        char *comma = strchr(field[i - 1U], ',');
        if (comma == NULL)
            break;
        *comma = '\0';
        field[i] = comma + 1;
    }

    memset(entry, 0, sizeof(*entry));
    if ((field[0][0] == '\0') || (field[1] == NULL))
        return -EINVAL;

    const int length = totp_base32(field[1], entry->key, sizeof(entry->key));
    if (length <= 0)
        return -EINVAL;

    entry->keyLength = (uint8_t)length;
    snprintf(entry->name, sizeof(entry->name), "%s", field[0]);
    if (parseNumber(field[2], DIGITS_MIN, TOTP_DIGITS_MAX, TOTP_DIGITS,
                    &entry->digits)
        < 0)
        return -EINVAL;
    return parseNumber(field[3], PERIOD_MIN, PERIOD_MAX, TOTP_PERIOD,
                       &entry->period);
}

static void takeLine(void *ctx, char *line, uint16_t lineNo)
{
    struct totpList *list = ctx;
    struct totpEntry entry;

    (void)lineNo;
    const int ret = (line == NULL) ? -EINVAL : totp_parseLine(line, &entry);
    if (ret > 0)
        return;

    if ((ret == 0) && (list->count < TOTP_ENTRIES_MAX))
        list->entry[list->count++] = entry;
    else
        list->skipped++;
}

int totp_load(struct totpList *list)
{
    char *line = malloc(LINE_SIZE);

    memset(list, 0, sizeof(*list));
    if (line == NULL)
        return -ENOMEM;

    const int ret = textFile_read(TOTP_FILE, line, LINE_SIZE, takeLine, list);
    memset(line, 0, LINE_SIZE);
    free(line);
    return ret;
}
