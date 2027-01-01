/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "core/file_browser.h"
#include "core/fs_path.h"
#include "core/utils.h"

#define KIB 1024U
#define MIB (1024U * 1024U)
#define ONE_DECIMAL_BELOW 10U ///< Values below 10 units get one decimal.

int fbrowser_count(const char *path)
{
    struct fsDir *dir;
    struct fsInfo info;
    int count = 0;
    int ret = fs_dirOpen(&dir, path);

    if (ret < 0)
        return ret;

    while ((ret = fs_dirRead(dir, &info)) > 0) {
        if (count < UINT16_MAX)
            count++;
    }

    fs_dirClose(dir);
    return (ret < 0) ? ret : count;
}

int fbrowser_readPage(const char *path, const uint16_t first,
                      struct fsInfo *rows, const uint8_t max)
{
    struct fsDir *dir;
    uint16_t skipped = 0;
    int count = 0;
    int ret = fs_dirOpen(&dir, path);

    if (ret < 0)
        return ret;

    while (count < max) {
        ret = fs_dirRead(dir, &rows[count]);
        if (ret <= 0)
            break;

        if (skipped < first)
            skipped++;
        else
            count++;
    }

    fs_dirClose(dir);
    return (ret < 0) ? ret : count;
}

uint16_t fbrowser_pageFirst(const uint16_t selected, const uint8_t rows)
{
    return selected - (selected % rows);
}

static void unitText(char *buf, const uint32_t bytes, const uint32_t unit,
                     const char *name)
{
    // Below 1024 units: KB below 1 MB, MB below 4 GB
    const uint16_t whole = (uint16_t)(bytes / unit);

    if (whole < ONE_DECIMAL_BELOW) {
        const char tenth = (char)('0' + (((bytes % unit) * 10U) / unit));
        snprintf(buf, FBROWSER_SIZE_TEXT, "%u.%c %s", whole, tenth, name);
    } else {
        snprintf(buf, FBROWSER_SIZE_TEXT, "%u %s", whole, name);
    }
}

void fbrowser_sizeText(char *buf, const uint32_t bytes)
{
    if (bytes < KIB)
        snprintf(buf, FBROWSER_SIZE_TEXT, "%u B", (uint16_t)bytes);
    else if (bytes < MIB)
        unitText(buf, bytes, KIB, "KB");
    else
        unitText(buf, bytes, MIB, "MB");
}

int fbrowser_freeBytes(uint32_t *bytes)
{
    struct fsUsage usage;
    const int ret = fs_usage(&usage);

    if (ret < 0)
        return ret;

    *bytes = (usage.blockCount - usage.blocksUsed) * usage.blockSize;
    return 0;
}

void fbrowser_errorText(char *buf, const int err)
{
    static const struct {
        int err;
        const char *text;
    } texts[] = {
        { -ENOENT, "Not found" },
        { -ENOTEMPTY, "Not empty" },
        { -EEXIST, "Name exists" },
        { -EINVAL, "Bad name" },
        { -ENAMETOOLONG, "Name too long" },
        { -ENOSPC, "No space" },
        { -EIO, "I/O error" },
        { -ENODEV, "No file system" },
        { -EILSEQ, "Not text" },
        { -EFBIG, "Too large" },
        { -ENOTSUP, "Not supported" },
        { -ENOMEM, "No memory" },
        { -ETIMEDOUT, "No answer" },
        { -ECONNABORTED, "Refused" },
        { -ECANCELED, "Cancelled" },
    };

    for (size_t i = 0; i < ARRAY_SIZE(texts); i++) {
        if (texts[i].err == err) {
            snprintf(buf, FBROWSER_ERROR_TEXT, "%s", texts[i].text);
            return;
        }
    }

    snprintf(buf, FBROWSER_ERROR_TEXT, "Error %d", err);
}

int fbrowser_rename(const char *oldPath, const char *newPath)
{
    struct fsInfo info;
    int ret = fspath_checkName(fspath_name(newPath));

    if (ret < 0)
        return ret;

    ret = fs_stat(newPath, &info);
    if (ret == 0)
        return -EEXIST;
    if (ret != -ENOENT)
        return ret;

    return fs_rename(oldPath, newPath);
}

void fbrowser_sanitize(char *text, const size_t len)
{
    for (size_t i = 0; i < len; i++) {
        const uint8_t c = (uint8_t)text[i];

        if ((c == '\r') || (c == '\t'))
            text[i] = ' ';
        else if ((c != '\n') && ((c < ' ') || (c > '~')))
            text[i] = '.';
    }

    text[len] = '\0';
}

/*
 * The most characters of text that fit, by bisection.
 */
static size_t fitCount(const char *text, const size_t len, fbrowserFit fits,
                       void *arg)
{
    size_t low = 0;
    size_t high = len;

    while (low < high) {
        const size_t mid = low + ((high - low + 1) / 2);

        if (fits(text, mid, arg))
            low = mid;
        else
            high = mid - 1;
    }

    return low;
}

size_t fbrowser_pageBreak(const char *text, const size_t len, const bool more,
                          fbrowserFit fits, void *arg)
{
    const size_t count = fitCount(text, len, fits, arg);

    if (len == 0)
        return 0;

    if ((count == len) && !more)
        return len;

    // A separator right after what fits ends the page with it
    if ((count < len) && ((text[count] == '\n') || (text[count] == ' ')))
        return count + 1;

    // The text goes on: end the page after the last whole word that fits
    for (size_t i = count; i > 0; i--) {
        if ((text[i - 1] == '\n') || (text[i - 1] == ' '))
            return i;
    }

    return (count > 0) ? count : 1;
}

size_t fbrowser_skipLine(const char *text, const size_t len)
{
    const char *nl = memchr(text, '\n', len);

    return (nl == NULL) ? 0 : (size_t)(nl - text) + 1;
}
