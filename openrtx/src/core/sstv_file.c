/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sstv_file.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/*
 * Rows are written and read as the pixels sit in memory: the file is
 * little-endian, as are all the targets.
 */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error The SSTV picture file needs a little-endian target
#endif

// File layout, from docs/specs/sstv-save.md
#define FILE_HEADER_BYTES 14U  ///< BITMAPFILEHEADER.
#define INFO_HEADER_BYTES 40U  ///< BITMAPINFOHEADER.
#define BI_BITFIELDS 3U        ///< Compression: pixels through colour masks.
#define BITS_PER_PIXEL 16U
#define PIXELS_PER_METRE 2835U ///< 72 dpi.
#define RED_MASK 0xF800U
#define GREEN_MASK 0x07E0U
#define BLUE_MASK 0x001FU

#define NUMBER_DIGITS 5U ///< Digits of the picture number.
#define MODE_MAX 7U      ///< Characters of the mode kept in a name.
#define PATH_BYTES (sizeof(SSTV_FILE_DIR) + SSTV_FILE_NAME_MAX + 1U)

static const char suffix[] = ".bmp";
static const uint16_t blackRow[SSTV_FILE_WIDTH];

static void putLe16(uint8_t *p, const uint16_t v)
{
    p[0] = v & 0xFF;
    p[1] = v >> 8;
}

static void putLe32(uint8_t *p, const uint32_t v)
{
    putLe16(p, v & 0xFFFF);
    putLe16(p + 2, v >> 16);
}

static void makePath(char *path, const char *name)
{
    snprintf(path, PATH_BYTES, "%s/%s", SSTV_FILE_DIR, name);
}

void sstvFile_header(uint8_t *header)
{
    uint8_t *info = header + FILE_HEADER_BYTES;
    uint8_t *masks = info + INFO_HEADER_BYTES;

    memset(header, 0, SSTV_FILE_HEADER_BYTES);
    header[0] = 'B';
    header[1] = 'M';
    putLe32(header + 2, SSTV_FILE_BYTES);
    putLe32(header + 10, SSTV_FILE_HEADER_BYTES);

    putLe32(info, INFO_HEADER_BYTES);
    putLe32(info + 4, SSTV_FILE_WIDTH);
    // A negative height: the rows are stored top-down
    putLe32(info + 8, (uint32_t)(-(int32_t)SSTV_FILE_HEIGHT));
    putLe16(info + 12, 1);
    putLe16(info + 14, BITS_PER_PIXEL);
    putLe32(info + 16, BI_BITFIELDS);
    putLe32(info + 20, SSTV_FILE_HEIGHT * SSTV_FILE_ROW_BYTES);
    putLe32(info + 24, PIXELS_PER_METRE);
    putLe32(info + 28, PIXELS_PER_METRE);

    putLe32(masks, RED_MASK);
    putLe32(masks + 4, GREEN_MASK);
    putLe32(masks + 8, BLUE_MASK);
}

static int writeAll(struct fsFile *file, const void *buf, const size_t len)
{
    int ret = fs_write(file, buf, len);

    if (ret < 0)
        return ret;

    return ((size_t)ret == len) ? 0 : -ENOSPC;
}

int sstvFile_create(struct fsFile **file, const char *name)
{
    char path[PATH_BYTES];
    uint8_t header[SSTV_FILE_HEADER_BYTES];

    int ret = fs_mkdir(SSTV_FILE_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    makePath(path, name);
    ret = fs_open(file, path, FS_O_WRITE | FS_O_CREATE | FS_O_EXCL);
    if (ret < 0)
        return ret;

    sstvFile_header(header);
    ret = writeAll(*file, header, sizeof(header));
    if (ret < 0) {
        fs_close(*file);
        fs_remove(path);
        *file = NULL;
    }

    return ret;
}

int sstvFile_writeRow(struct fsFile *file, const uint16_t *pixels)
{
    if (pixels == NULL)
        pixels = blackRow;

    return writeAll(file, pixels, SSTV_FILE_ROW_BYTES);
}

int sstvFile_open(struct fsFile **file, const char *name)
{
    char path[PATH_BYTES];
    uint8_t expected[SSTV_FILE_HEADER_BYTES];
    uint8_t header[SSTV_FILE_HEADER_BYTES];

    makePath(path, name);
    int ret = fs_open(file, path, FS_O_READ);
    if (ret < 0)
        return ret;

    sstvFile_header(expected);
    ret = fs_read(*file, header, sizeof(header));
    if ((ret >= 0)
        && (((size_t)ret != sizeof(header))
            || (memcmp(header, expected, sizeof(header)) != 0)))
        ret = -EINVAL;

    if (ret < 0) {
        fs_close(*file);
        *file = NULL;
        return ret;
    }

    return 0;
}

int sstvFile_readRow(struct fsFile *file, const uint16_t row, uint16_t *pixels)
{
    const uint32_t offset = SSTV_FILE_HEADER_BYTES
                          + ((uint32_t)row * SSTV_FILE_ROW_BYTES);

    memset(pixels, 0, SSTV_FILE_ROW_BYTES);
    int ret = fs_seek(file, offset);
    if (ret < 0)
        return ret;

    ret = fs_read(file, pixels, SSTV_FILE_ROW_BYTES);
    return (ret < 0) ? ret : 0;
}

// A time that can be written in a name: an RTC never set may hold anything
static bool validTime(const datetime_t *time)
{
    return (time != NULL) && (time->year <= 99) && (time->month >= 1)
        && (time->month <= 12) && (time->date >= 1) && (time->date <= 31)
        && (time->hour >= 0) && (time->hour <= 23) && (time->minute >= 0)
        && (time->minute <= 59);
}

void sstvFile_name(char *name, const uint32_t number, const datetime_t *time,
                   const char *mode)
{
    size_t len;

    if (validTime(time))
        len = snprintf(name, SSTV_FILE_NAME_MAX + 1,
                       "%05lu_20%02u%02u%02u-%02u%02u_", (unsigned long)number,
                       (unsigned)time->year, (unsigned)time->month,
                       (unsigned)time->date, (unsigned)time->hour,
                       (unsigned)time->minute);
    else
        len = snprintf(name, SSTV_FILE_NAME_MAX + 1, "%05lu_",
                       (unsigned long)number);

    for (size_t i = 0; (i < MODE_MAX) && (mode[i] != '\0'); i++)
        name[len++] = tolower((unsigned char)mode[i]);

    memcpy(name + len, suffix, sizeof(suffix));
}

int32_t sstvFile_number(const char *name)
{
    const size_t len = strlen(name);
    int32_t number = 0;

    if ((len < (NUMBER_DIGITS + 1U + sizeof(suffix) - 1U))
        || (name[NUMBER_DIGITS] != '_')
        || (strcmp(name + len - (sizeof(suffix) - 1U), suffix) != 0))
        return -EINVAL;

    for (size_t i = 0; i < NUMBER_DIGITS; i++) {
        if ((name[i] < '0') || (name[i] > '9'))
            return -EINVAL;

        number = (number * 10) + (name[i] - '0');
    }

    return number;
}

int sstvFile_scan(struct sstvFileScan *scan)
{
    struct fsDir *dir;
    struct fsInfo info;

    memset(scan, 0, sizeof(*scan));
    int ret = fs_dirOpen(&dir, SSTV_FILE_DIR);
    if (ret == -ENOENT)
        return 0;
    if (ret < 0)
        return ret;

    while ((ret = fs_dirRead(dir, &info)) == 1) {
        const int32_t number = sstvFile_number(info.name);
        if ((info.type != FS_TYPE_FILE) || (number < 0)
            || (strlen(info.name) > SSTV_FILE_NAME_MAX))
            continue;

        if ((scan->count == 0) || ((uint32_t)number < scan->lowest)) {
            scan->lowest = number;
            strncpy(scan->oldest, info.name, SSTV_FILE_NAME_MAX);
            scan->oldest[SSTV_FILE_NAME_MAX] = '\0';
        }
        if ((uint32_t)number > scan->highest)
            scan->highest = number;
        scan->count++;
    }

    fs_dirClose(dir);
    return ret;
}

int sstvFile_prune(const uint32_t keep)
{
    struct sstvFileScan scan;
    char path[PATH_BYTES];
    int removed = 0;

    for (;;) {
        int ret = sstvFile_scan(&scan);
        if (ret < 0)
            return ret;
        if (scan.count <= keep)
            return removed;

        makePath(path, scan.oldest);
        ret = fs_remove(path);
        if (ret < 0)
            return ret;

        removed++;
    }
}

/*
 * Insert an entry into names, kept sorted newest first, of count entries and
 * room for max.
 */
static size_t insertNewest(struct sstvFileName *names, size_t count,
                           const size_t max, const uint32_t number,
                           const char *name)
{
    size_t pos = count;

    while ((pos > 0) && (names[pos - 1].number < number))
        pos--;

    if (pos >= max)
        return count;

    if (count == max)
        count--;

    memmove(&names[pos + 1], &names[pos], (count - pos) * sizeof(*names));
    names[pos].number = number;
    strncpy(names[pos].name, name, SSTV_FILE_NAME_MAX);
    names[pos].name[SSTV_FILE_NAME_MAX] = '\0';

    return count + 1;
}

int sstvFile_list(struct sstvFileName *names, const size_t max)
{
    struct fsDir *dir;
    struct fsInfo info;
    size_t count = 0;

    int ret = fs_dirOpen(&dir, SSTV_FILE_DIR);
    if (ret == -ENOENT)
        return 0;
    if (ret < 0)
        return ret;

    while ((ret = fs_dirRead(dir, &info)) == 1) {
        const int32_t number = sstvFile_number(info.name);
        if ((info.type != FS_TYPE_FILE) || (number < 0)
            || (strlen(info.name) > SSTV_FILE_NAME_MAX))
            continue;

        count = insertNewest(names, count, max, number, info.name);
    }

    fs_dirClose(dir);
    return (ret < 0) ? ret : (int)count;
}
