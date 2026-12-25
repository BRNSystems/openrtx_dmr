/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sstv_image.h"
#include "core/bmp.h"
#include "core/fs.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/*
 * Path of the picture to send, on the heap: set by the UI or the host link,
 * taken by the rtx thread. Swapped atomically, as the rtx thread does not
 * take the state mutex.
 */
static char *queuedPath;

/**
 * Where the bitmap lands in the picture.
 */
struct fit {
    uint16_t x;      ///< First column.
    uint16_t y;      ///< First row.
    uint16_t width;  ///< Columns.
    uint16_t height; ///< Rows.
};

/*
 * The largest size with the bitmap's aspect that fits, centred.
 */
static struct fit fitInto(const struct bmpInfo *info)
{
    struct fit f;
    const uint32_t w = info->width;
    const uint32_t h = info->height;

    if ((w * SSTV_IMAGE_HEIGHT) >= (h * SSTV_IMAGE_WIDTH)) {
        f.width = SSTV_IMAGE_WIDTH;
        f.height = (uint16_t)((h * SSTV_IMAGE_WIDTH) / w);
    } else {
        f.height = SSTV_IMAGE_HEIGHT;
        f.width = (uint16_t)((w * SSTV_IMAGE_HEIGHT) / h);
    }
    if (f.width == 0U)
        f.width = 1U;
    if (f.height == 0U)
        f.height = 1U;

    f.x = (uint16_t)((SSTV_IMAGE_WIDTH - f.width) / 2U);
    f.y = (uint16_t)((SSTV_IMAGE_HEIGHT - f.height) / 2U);
    return f;
}

/*
 * Read the bitmap row that picture row y shows, and fill that row.
 */
static int fillRow(struct fsFile *file, const struct bmpInfo *info,
                   const struct fit *f, uint8_t *row, uint16_t *out,
                   const uint16_t y)
{
    const uint32_t srcRow = ((uint32_t)(y - f->y) * info->height) / f->height;
    const uint32_t fileRow = info->topDown ? srcRow :
                                             (info->height - 1U - srcRow);

    int ret = fs_seek(file, info->dataOffset + fileRow * info->rowBytes);
    if (ret < 0)
        return ret;

    ret = fs_read(file, row, info->rowBytes);
    if (ret < 0)
        return ret;
    if ((uint32_t)ret != info->rowBytes)
        return -EINVAL;

    for (uint16_t x = 0; x < f->width; x++) {
        const uint32_t srcX = ((uint32_t)x * info->width) / f->width;
        out[f->x + x] = bmp_pixel565(info, row, (uint16_t)srcX);
    }

    return 0;
}

/**
 * An open bitmap and the picture row read last.
 */
struct sstvImageReader {
    struct fsFile *file;            ///< The bitmap, open for reading.
    uint8_t *fileRow;               ///< A row as stored in the file.
    struct bmpInfo info;            ///< The bitmap's headers.
    struct fit fit;                 ///< Where the bitmap lands.
    int32_t y;                      ///< Picture row in row, -1 for none.
    uint16_t row[SSTV_IMAGE_WIDTH]; ///< RGB565 of picture row y.
};

/*
 * Picture row y in r->row: black outside the bitmap and when the file fails.
 */
static int readRow(struct sstvImageReader *r, const uint16_t y)
{
    const struct fit *f = &r->fit;
    int ret = 0;

    memset(r->row, 0, sizeof(r->row));
    if ((y >= f->y) && (y < (f->y + f->height)))
        ret = fillRow(r->file, &r->info, f, r->fileRow, r->row, y);

    r->y = y;
    return ret;
}

static int openPicture(struct sstvImageReader *r)
{
    uint8_t header[BMP_HEADER_READ];

    int ret = fs_read(r->file, header, sizeof(header));
    if (ret < 0)
        return ret;

    ret = bmp_parse(header, (size_t)ret, &r->info);
    if (ret < 0)
        return ret;
    if ((r->info.width == 0U) || (r->info.height == 0U))
        return -EINVAL;

    r->fileRow = malloc(r->info.rowBytes);
    if (r->fileRow == NULL)
        return -ENOMEM;

    // The rows are read while sending: a short file is refused now
    r->fit = fitInto(&r->info);
    ret = readRow(r, r->fit.y + r->fit.height - 1U);
    if (ret == 0)
        ret = readRow(r, r->fit.y);
    return ret;
}

int sstvImage_load(struct sstvImage *image, const char *path)
{
    struct sstvImageReader *r = calloc(1, sizeof(*r));

    image->reader = NULL;
    if (r == NULL)
        return -ENOMEM;

    int ret = fs_open(&r->file, path, FS_O_READ);
    if (ret < 0) {
        free(r);
        return ret;
    }

    ret = openPicture(r);
    image->reader = r;
    if (ret < 0)
        sstvImage_free(image);

    return ret;
}

int sstvImage_queue(const char *dir, const char *name)
{
    const size_t dirLen = (dir != NULL) ? (strlen(dir) + 1U) : 0U;
    const size_t nameLen = strlen(name);

    if ((dirLen + nameLen) > FS_PATH_MAX)
        return -EINVAL;

    char *path = malloc(dirLen + nameLen + 1U);
    if (path == NULL)
        return -ENOMEM;

    if (dir != NULL) {
        memcpy(path, dir, dirLen - 1U);
        path[dirLen - 1U] = '/';
    }
    memcpy(path + dirLen, name, nameLen + 1U);

    free(__atomic_exchange_n(&queuedPath, path, __ATOMIC_ACQ_REL));
    return 0;
}

int sstvImage_loadQueued(struct sstvImage *image)
{
    char *path = __atomic_exchange_n(&queuedPath, NULL, __ATOMIC_ACQ_REL);

    if (path == NULL)
        return -ENOENT;

    const int ret = sstvImage_load(image, path);
    free(path);
    return ret;
}

void sstvImage_free(struct sstvImage *image)
{
    struct sstvImageReader *r = image->reader;

    if (r == NULL)
        return;

    fs_close(r->file);
    free(r->fileRow);
    free(r);
    image->reader = NULL;
}

uint32_t sstvImage_pixel(void *ctx, const uint16_t x, const uint16_t y)
{
    struct sstvImageReader *reader = ((struct sstvImage *)ctx)->reader;

    if (reader->y != y)
        readRow(reader, y);

    const uint16_t p = reader->row[x];

    // RGB565 scaled to 8 bits a channel
    const uint32_t r = ((p >> 11) & 0x1FU) * 255U / 31U;
    const uint32_t g = ((p >> 5) & 0x3FU) * 255U / 63U;
    const uint32_t b = (p & 0x1FU) * 255U / 31U;
    return (r << 16) | (g << 8) | b;
}
