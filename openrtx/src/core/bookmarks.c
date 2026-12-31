/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/browser.h"
#include "core/fs.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_MAX 1024 ///< Bytes of the file looked at.

/*
 * The file, NUL terminated, in memory to be freed; NULL without one.
 */
static char *readFile(void)
{
    struct fsFile *file;
    char *text = NULL;

    if (fs_open(&file, BOOKMARKS_FILE, FS_O_READ) < 0)
        return NULL;

    const int size = fs_size(file);
    if (size > 0)
        text = (char *)malloc(((size < FILE_MAX) ? size : FILE_MAX) + 1);
    if (text != NULL) {
        const int len = fs_read(file, text,
                                (size < FILE_MAX) ? size : FILE_MAX);
        text[(len > 0) ? len : 0] = '\0';
    }
    fs_close(file);
    return text;
}

/*
 * A line with a bookmark, NULL if there are fewer. Empty lines and those
 * with # are none.
 */
static char *findLine(char *text, uint8_t index)
{
    while (*text != '\0') {
        text += strspn(text, " \t\r\n");
        if ((*text != '\0') && (*text != '#') && (index-- == 0))
            return text;
        text += strcspn(text, "\n");
    }

    return NULL;
}

bool bookmarks_get(const uint8_t index, char *url, char *name)
{
    char *text = readFile();
    char *line = NULL;

    if ((text != NULL) && (index < BOOKMARKS_MAX))
        line = findLine(text, index);
    if (line != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        const size_t len = strcspn(line, " \t");
        const char *rest = line + len + strspn(line + len, " \t");
        sniprintf(url, URL_SIZE, "%.*s", (int)len, line);
        sniprintf(name, BOOKMARK_NAME_SIZE, "%s", (*rest != '\0') ? rest : url);
        // The display has ASCII only
        for (char *p = name; *p != '\0'; p++) {
            if ((*p < ' ') || (*p > '~'))
                *p = '?';
        }
    }
    free(text);

    return line != NULL;
}

int bookmarks_add(const char *url, const char *name)
{
    struct fsFile *file;
    char *text = readFile();
    const bool full =
        (text != NULL)
        && ((findLine(text, BOOKMARKS_MAX - 1) != NULL)
            || ((strlen(text) + strlen(url) + strlen(name) + 3) > FILE_MAX));
    // The last line may have no end
    const bool open = (text != NULL) && (text[0] != '\0')
                   && (text[strlen(text) - 1] != '\n');

    free(text);
    if (full)
        return -ENOSPC;

    fs_mkdir("/config");
    int ret = fs_open(&file, BOOKMARKS_FILE,
                      FS_O_WRITE | FS_O_CREATE | FS_O_APPEND);
    if (ret < 0)
        return ret;

    const char *const parts[] = { open ? "\n" : "", url, " ", name, "\n" };
    for (size_t i = 0; (i < 5) && (ret >= 0); i++)
        ret = fs_write(file, parts[i], strlen(parts[i]));
    const int closed = fs_close(file);

    return (ret < 0) ? ret : closed;
}

int bookmarks_remove(const uint8_t index)
{
    struct fsFile *file;
    struct fsInfo info;

    // The rest of a longer one would be lost
    if ((fs_stat(BOOKMARKS_FILE, &info) == 0) && (info.size > FILE_MAX))
        return -EFBIG;

    char *text = readFile();
    char *line = (text != NULL) ? findLine(text, index) : NULL;
    int ret = -ENOENT;

    if (line != NULL) {
        size_t len = strcspn(line, "\n");
        len += (line[len] == '\n') ? 1 : 0;
        memmove(line, line + len, strlen(line + len) + 1);
        ret = fs_open(&file, BOOKMARKS_FILE,
                      FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
        if (ret >= 0) {
            ret = fs_write(file, text, strlen(text));
            const int closed = fs_close(file);
            ret = (ret < 0) ? ret : closed;
        }
    }
    free(text);

    return ret;
}
