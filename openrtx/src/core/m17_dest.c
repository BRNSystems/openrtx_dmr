/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/fs.h"
#include "core/m17_dest.h"
#include "core/utils.h"

#define TAG_REFLECTOR 'R'
#define TAG_STATION 'S'

static const char *const commandText[] = {
    [M17_CMD_UNLINK] = "UNLINK",
    [M17_CMD_INFO] = "INFO",
    [M17_CMD_ECHO] = "ECHO",
};

/*
 * Characters of the M17 callsign alphabet, without the space.
 */
static bool callChar(const char c)
{
    return ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9'))
        || (c == '-') || (c == '/') || (c == '.');
}

/*
 * Copy a callsign upper case, checking it: 1 to max characters of the
 * alphabet, ending at a NUL or len.
 */
static int copyCall(char *dst, const char *src, const size_t len,
                    const size_t max)
{
    size_t n = 0;

    while ((n < len) && (src[n] != '\0')) {
        const char c = (char)toupper((unsigned char)src[n]);

        if ((n >= max) || !callChar(c))
            return -EINVAL;

        dst[n++] = c;
    }

    if (n == 0)
        return -EINVAL;

    dst[n] = '\0';
    return 0;
}

static bool sameEntry(const struct m17Dest *a, const char *call,
                      const char module)
{
    return (strcmp(a->call, call) == 0) && (a->module == module);
}

/*
 * The entry as it is stored: upper case, a module only for a reflector.
 */
static int makeEntry(struct m17Dest *entry, const uint8_t list,
                     const char *call, const char module)
{
    if (list >= M17_DEST_LISTS)
        return -EINVAL;

    // Whole entries compare and save the same, unused bytes included
    memset(entry, 0, sizeof(*entry));
    if (list == M17_DEST_STATIONS) {
        entry->module = '\0';
        return copyCall(entry->call, call, SIZE_MAX, M17_DEST_CALL_SIZE - 1);
    }

    entry->module = (char)toupper((unsigned char)module);
    if ((entry->module < 'A') || (entry->module > 'Z'))
        return -EINVAL;

    return copyCall(entry->call, call, SIZE_MAX, M17_DEST_NAME_MAX);
}

void m17dest_clear(struct m17DestBook *book)
{
    memset(book, 0, sizeof(*book));
}

int m17dest_add(struct m17DestBook *book, const uint8_t list, const char *call,
                const char module)
{
    struct m17Dest entry;
    int ret = makeEntry(&entry, list, call, module);

    if (ret < 0)
        return ret;
    if (m17dest_find(book, list, entry.call, entry.module) >= 0)
        return -EEXIST;
    if (book->count[list] >= M17_DEST_MAX)
        return -ENOSPC;

    book->entry[list][book->count[list]] = entry;
    book->count[list]++;
    return 0;
}

int m17dest_remove(struct m17DestBook *book, const uint8_t list,
                   const size_t index)
{
    if (list >= M17_DEST_LISTS)
        return -EINVAL;
    if (index >= book->count[list])
        return -ENOENT;

    struct m17Dest *entries = book->entry[list];
    const size_t after = book->count[list] - index - 1;

    memmove(&entries[index], &entries[index + 1], after * sizeof(*entries));
    book->count[list]--;
    memset(&entries[book->count[list]], 0, sizeof(*entries));
    return 0;
}

int m17dest_find(const struct m17DestBook *book, const uint8_t list,
                 const char *call, const char module)
{
    struct m17Dest key;

    if (makeEntry(&key, list, call, module) < 0)
        return -ENOENT;

    for (size_t i = 0; i < book->count[list]; i++) {
        if (sameEntry(&book->entry[list][i], key.call, key.module))
            return (int)i;
    }

    return -ENOENT;
}

void m17dest_text(const struct m17Dest *dest, char *text)
{
    if (dest->module == '\0') {
        strcpy(text, dest->call);
        return;
    }

    // The module is the ninth character, after the padded name
    memset(text, ' ', M17_DEST_NAME_MAX);
    memcpy(text, dest->call, strlen(dest->call));
    text[M17_DEST_NAME_MAX] = dest->module;
    text[M17_DEST_NAME_MAX + 1] = '\0';
}

int m17dest_commandText(const uint8_t command, const struct m17Dest *reflector,
                        char *text)
{
    if (command >= M17_CMD_COUNT)
        return -EINVAL;

    if (command != M17_CMD_LINK) {
        strcpy(text, commandText[command]);
        return 0;
    }

    if ((reflector == NULL) || (reflector->module == '\0'))
        return -EINVAL;

    m17dest_text(reflector, text);
    return 0;
}

/*
 * One line, without its newline: "R <name> <module>" or "S <callsign>".
 */
static void parseLine(struct m17DestBook *book, const char *line,
                      const size_t len)
{
    if ((len < 3) || (line[1] != ' '))
        return;

    const char *call = line + 2;
    const size_t callLen = len - 2;
    char name[M17_DEST_CALL_SIZE];

    switch (line[0]) {
        case TAG_STATION:
            if (copyCall(name, call, callLen, M17_DEST_CALL_SIZE - 1) == 0)
                m17dest_add(book, M17_DEST_STATIONS, name, '\0');
            break;

        case TAG_REFLECTOR: {
            // The module is the last character, after a space
            if ((callLen < 3) || (call[callLen - 2] != ' '))
                break;

            if (copyCall(name, call, callLen - 2, M17_DEST_NAME_MAX) == 0)
                m17dest_add(book, M17_DEST_REFLECTORS, name, call[callLen - 1]);
            break;
        }

        default:
            break;
    }
}

void m17dest_parse(struct m17DestBook *book, const char *text, const size_t len)
{
    size_t start = 0;

    m17dest_clear(book);
    while (start < len) {
        const char *line = text + start;
        const char *end = memchr(line, '\n', len - start);
        size_t lineLen = (end != NULL) ? (size_t)(end - line) : len - start;

        start += lineLen + 1;

        // Files edited on a PC may end lines with CR LF
        if ((lineLen > 0) && (line[lineLen - 1] == '\r'))
            lineLen--;

        parseLine(book, line, lineLen);
    }
}

size_t m17dest_format(const struct m17DestBook *book, char *text,
                      const size_t size)
{
    size_t used = 0;

    for (uint8_t list = 0; list < M17_DEST_LISTS; list++) {
        for (size_t i = 0; i < book->count[list]; i++) {
            const struct m17Dest *e = &book->entry[list][i];
            char line[M17_DEST_LINE_MAX + 1];
            int n;

            if (list == M17_DEST_REFLECTORS)
                n = snprintf(line, sizeof(line), "%c %s %c\n", TAG_REFLECTOR,
                             e->call, e->module);
            else
                n = snprintf(line, sizeof(line), "%c %s\n", TAG_STATION,
                             e->call);

            if ((n <= 0) || ((used + (size_t)n) > size))
                return used;

            memcpy(text + used, line, (size_t)n);
            used += (size_t)n;
        }
    }

    return used;
}

int m17dest_load(struct m17DestBook *book)
{
    struct fsFile *file;
    char *text = NULL;

    m17dest_clear(book);

    int ret = fs_open(&file, M17_DEST_FILE, FS_O_READ);
    if (ret == -ENOENT)
        return 0;
    if (ret < 0)
        return ret;

    text = malloc(M17_DEST_FILE_MAX);
    if (text == NULL) {
        ret = -ENOMEM;
        goto close;
    }

    ret = fs_read(file, text, M17_DEST_FILE_MAX);
    if (ret >= 0) {
        size_t len = (size_t)ret;

        // A longer file, edited on a PC: drop the line cut short
        if (len == M17_DEST_FILE_MAX) {
            while ((len > 0) && (text[len - 1] != '\n'))
                len--;
        }

        m17dest_parse(book, text, len);
        ret = 0;
    }

close:
    free(text);
    fs_close(file);
    return ret;
}

int m17dest_save(const struct m17DestBook *book)
{
    struct fsFile *file;

    char *text = malloc(M17_DEST_FILE_MAX);
    if (text == NULL)
        return -ENOMEM;

    const size_t len = m17dest_format(book, text, M17_DEST_FILE_MAX);

    int ret = fs_mkdir(M17_DEST_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        goto out;

    ret = fs_open(&file, M17_DEST_FILE, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret < 0)
        goto out;

    ret = fs_write(file, text, len);
    const int closed = fs_close(file);
    if (ret >= 0)
        ret = closed;

out:
    free(text);
    return ret;
}
