/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "core/crc.h"
#include "core/log.h"
#include "core/text_file.h"

#define CHUNK 64 ///< Bytes read at a time, on the stack.
#define BACKUP_SUFFIX ".bak"

static void endLine(char *line, size_t used, const bool tooLong,
                    textFile_lineFn fn, void *ctx, const uint16_t lineNo)
{
    if (tooLong) {
        fn(ctx, NULL, lineNo);
        return;
    }

    if ((used > 0) && (line[used - 1] == '\r'))
        used--;
    line[used] = '\0';
    fn(ctx, line, lineNo);
}

int textFile_read(const char *path, char *line, const size_t size,
                  textFile_lineFn fn, void *ctx)
{
    struct fsFile *file;
    char chunk[CHUNK];
    uint16_t lineNo = 0;
    size_t used = 0;
    bool tooLong = false;
    int got;

    int ret = fs_open(&file, path, FS_O_READ);
    if (ret < 0)
        return ret;

    while ((got = fs_read(file, chunk, sizeof(chunk))) > 0) {
        for (int i = 0; i < got; i++) {
            if (chunk[i] != '\n') {
                if (chunk[i] == '\0')
                    tooLong = true;
                if (used < (size - 1))
                    line[used++] = chunk[i];
                else
                    tooLong = true;
                continue;
            }

            endLine(line, used, tooLong, fn, ctx, ++lineNo);
            used = 0;
            tooLong = false;
        }
    }

    if ((got == 0) && ((used > 0) || tooLong))
        endLine(line, used, tooLong, fn, ctx, ++lineNo);

    fs_close(file);
    return (got < 0) ? got : 0;
}

struct textStamp textFile_stamp(const char *path)
{
    struct textStamp st = { .size = -1, .crc = 0 };
    struct fsFile *file;
    char chunk[CHUNK];
    int got;

    if (fs_open(&file, path, FS_O_READ) < 0)
        return st;

    st.size = 0;
    while ((got = fs_read(file, chunk, sizeof(chunk))) > 0) {
        st.crc = crc_ccittUpdate(st.crc, chunk, (size_t)got);
        st.size += got;
    }
    fs_close(file);

    if (got < 0)
        st.size = -2;

    return st;
}

bool textFile_sameStamp(const struct textStamp *a, const struct textStamp *b)
{
    return (a->size == b->size) && (a->crc == b->crc) && (a->size != -2);
}

void textFile_count(struct textReport *report, const int ret, const char *name,
                    const uint16_t lineNo)
{
    if (ret == 0) {
        report->applied++;
        return;
    }
    if (ret > 0)
        return;

    report->skipped++;
    if (report->firstBad == 0)
        report->firstBad = lineNo;
    log_write(LOG_LEVEL_WARN, "config", "%s line %u skipped (%d)", name, lineNo,
              ret);
}

int textFile_create(struct fsFile **file, const char *dir, const char *tmp)
{
    if (!fs_isMounted())
        return -ENODEV;

    int ret = fs_mkdir(dir);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    return fs_open(file, tmp, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
}

int textFile_put(struct fsFile *file, const char *text)
{
    const int ret = fs_write(file, text, strlen(text));

    return (ret < 0) ? ret : 0;
}

int textFile_commit(struct fsFile *file, const char *tmp, const char *path,
                    int ret)
{
    uint16_t skipped = 0;

    return textFile_commitKeep(file, tmp, path, ret, &skipped);
}

/*
 * Copy a file: a rename would leave a moment without it. One removed since
 * it was read has nothing to keep.
 */
static int copyFile(const char *from, const char *to)
{
    struct fsFile *in;
    struct fsFile *out;
    char chunk[CHUNK];
    int got;

    int ret = fs_open(&in, from, FS_O_READ);
    if (ret < 0)
        return (ret == -ENOENT) ? 0 : ret;

    ret = fs_open(&out, to, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret == 0) {
        while ((got = fs_read(in, chunk, sizeof(chunk))) > 0) {
            got = fs_write(out, chunk, (size_t)got);
            if (got < 0)
                break;
        }
        const int closed = fs_close(out);
        ret = (got < 0) ? got : closed;
    }

    fs_close(in);
    return ret;
}

int textFile_commitKeep(struct fsFile *file, const char *tmp, const char *path,
                        int ret, uint16_t *skipped)
{
    const int closed = fs_close(file);

    if (ret == 0)
        ret = closed;
    if ((ret == 0) && (*skipped > 0)) {
        char old[FS_PATH_MAX + 1];
        snprintf(old, sizeof(old), "%s" BACKUP_SUFFIX, path);
        ret = copyFile(path, old);
    }
    if (ret == 0)
        ret = fs_rename(tmp, path);
    if (ret == 0)
        *skipped = 0;
    else
        fs_remove(tmp);

    return ret;
}
