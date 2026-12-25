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

static int readPicture(struct fsFile *file, uint16_t *pixels)
{
    uint8_t header[BMP_HEADER_READ];
    struct bmpInfo info;

    int ret = fs_read(file, header, sizeof(header));
    if (ret < 0)
        return ret;

    ret = bmp_parse(header, (size_t)ret, &info);
    if (ret < 0)
        return ret;
    if ((info.width == 0U) || (info.height == 0U))
        return -EINVAL;

    uint8_t *row = malloc(info.rowBytes);
    if (row == NULL)
        return -ENOMEM;

    const struct fit f = fitInto(&info);
    for (uint16_t y = f.y; (y < (f.y + f.height)) && (ret == 0); y++)
        ret = fillRow(file, &info, &f, row, &pixels[y * SSTV_IMAGE_WIDTH], y);

    free(row);
    return ret;
}

int sstvImage_load(struct sstvImage *image, const char *path)
{
    const size_t bytes = SSTV_IMAGE_WIDTH * SSTV_IMAGE_HEIGHT
                       * sizeof(uint16_t);
    struct fsFile *file;

    image->pixels = calloc(1, bytes);
    if (image->pixels == NULL)
        return -ENOMEM;

    int ret = fs_open(&file, path, FS_O_READ);
    if (ret == 0) {
        ret = readPicture(file, image->pixels);
        fs_close(file);
    }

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
    free(image->pixels);
    image->pixels = NULL;
}

uint32_t sstvImage_pixel(void *ctx, const uint16_t x, const uint16_t y)
{
    const struct sstvImage *image = ctx;
    const uint16_t p = image->pixels[y * SSTV_IMAGE_WIDTH + x];

    // RGB565 scaled to 8 bits a channel
    const uint32_t r = ((p >> 11) & 0x1FU) * 255U / 31U;
    const uint32_t g = ((p >> 5) & 0x3FU) * 255U / 63U;
    const uint32_t b = (p & 0x1FU) * 255U / 31U;
    return (r << 16) | (g << 8) | b;
}
