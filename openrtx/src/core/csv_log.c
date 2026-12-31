/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/csv_log.h"
#include "core/datetime.h"
#include "core/fs.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

#define LOG_DIR "/log"
#define PATH_SIZE 32

static int writeText(struct fsFile *file, const char *text)
{
    const size_t len = strlen(text);
    const int written = fs_write(file, text, len);

    if (written < 0)
        return written;

    return ((size_t)written == len) ? 0 : -EIO;
}

/*
 * Set a full file aside.
 */
static void rotate(const char *name, const char *path)
{
    char old[PATH_SIZE];
    struct fsInfo info;

    if ((fs_stat(path, &info) < 0) || (info.size < CSV_LOG_MAX))
        return;

    snprintf(old, sizeof(old), LOG_DIR "/%s.old", name);
    fs_rename(path, old);
}

int csvLog_append(const char *name, const char *header, const char *text)
{
    const uint8_t flags = FS_O_WRITE | FS_O_CREATE | FS_O_APPEND;
    char path[PATH_SIZE];
    struct fsFile *file;

    if (!fs_isMounted())
        return -ENODEV;

    snprintf(path, sizeof(path), LOG_DIR "/%s.csv", name);
    rotate(name, path);

    int ret = fs_open(&file, path, flags);
    if (ret == -ENOENT) {
        ret = fs_mkdir(LOG_DIR);
        if ((ret == 0) || (ret == -EEXIST))
            ret = fs_open(&file, path, flags);
    }
    if (ret < 0)
        return ret;

    const int size = fs_size(file);
    ret = (size < 0) ? size : 0;
    if (size == 0)
        ret = writeText(file, header);
    if (ret == 0)
        ret = writeText(file, text);

    const int closed = fs_close(file);
    return (ret == 0) ? closed : ret;
}

void csvLog_time(char *buf, const uint32_t time)
{
    buf[0] = '\0';
    if (time == 0)
        return;

    const datetime_t t = datetime_fromSeconds(time);
    // The ranges bound the text for the compiler
    snprintf(buf, CSV_LOG_TIME_SIZE, "20%02u-%02u-%02uT%02u:%02u:%02uZ",
             t.year % 100U, t.month % 100U, t.date % 100U, t.hour % 100U,
             t.minute % 100U, t.second % 100U);
}
