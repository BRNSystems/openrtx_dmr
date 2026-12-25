/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_IMAGE_H
#define SSTV_IMAGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * A picture to send over SSTV: any bitmap core/bmp.h reads, fitted into
 * SSTV_IMAGE_WIDTH x SSTV_IMAGE_HEIGHT with its aspect kept (black bars),
 * in RAM so that the encoder never waits for the file system.
 */

#define SSTV_IMAGE_WIDTH 160U  ///< Pixels of a row, half of Martin M1's.
#define SSTV_IMAGE_HEIGHT 128U ///< Rows, half of Martin M1's.

/**
 * A loaded picture.
 */
struct sstvImage {
    uint16_t *pixels; ///< RGB565, row by row from the top; heap.
};

/**
 * Load a bitmap file.
 *
 * @param image: filled; free it with sstvImage_free().
 * @param path: the file.
 * @return 0, -ENOMEM, -EINVAL if it is not a bitmap, -ENOTSUP for a form
 * bmp_parse() refuses, or the file system's error.
 */
int sstvImage_load(struct sstvImage *image, const char *path);

/**
 * Set the picture the next SSTV send of a file loads, replacing one not
 * sent yet. Called by the thread asking for the send.
 *
 * @param dir: its directory, or NULL when name is a whole path.
 * @param name: its name.
 * @return 0, -ENOMEM, or -EINVAL for a path over FS_PATH_MAX.
 */
int sstvImage_queue(const char *dir, const char *name);

/**
 * Load the picture sstvImage_queue() set, and forget its path. Called by the
 * thread sending it.
 *
 * @return 0, -ENOENT if none is set, or sstvImage_load()'s error.
 */
int sstvImage_loadQueued(struct sstvImage *image);

/**
 * Free a loaded picture; safe on one that failed to load.
 */
void sstvImage_free(struct sstvImage *image);

/**
 * A pixel of the picture, as sstv_encoder_init() reads them.
 *
 * @param ctx: the struct sstvImage.
 * @param x: column, below SSTV_IMAGE_WIDTH.
 * @param y: row, below SSTV_IMAGE_HEIGHT.
 * @return 0xRRGGBB.
 */
uint32_t sstvImage_pixel(void *ctx, uint16_t x, uint16_t y);

#ifdef __cplusplus
}
#endif

#endif // SSTV_IMAGE_H
