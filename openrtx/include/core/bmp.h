/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BMP_H
#define BMP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Windows bitmaps, the uncompressed forms only: BITMAPFILEHEADER and
 * BITMAPINFOHEADER (or a later, longer info header), as Microsoft documents
 * them at
 * https://learn.microsoft.com/en-us/windows/win32/api/wingdi/ns-wingdi-bitmapfileheader
 * https://learn.microsoft.com/en-us/windows/win32/api/wingdi/ns-wingdi-bitmapinfoheader
 */

#define BMP_HEADER_READ 70 ///< Bytes bmp_parse() needs at most.
#define BMP_HEADER_565 66  ///< Bytes of the header bmp_header565() writes.
#define BMP_MAX_WIDTH 1024 ///< Widest bitmap read.

/**
 * Pixel layouts read.
 */
enum bmpFormat {
    BMP_RGB565 = 0, ///< 16 bits, masks 0xF800, 0x07E0, 0x001F.
    BMP_RGB555,     ///< 16 bits, no compression or masks 0x7C00, 0x03E0, 0x1F.
    BMP_BGR24,      ///< 24 bits, blue first.
    BMP_BGRX32,     ///< 32 bits, blue first, the last byte unused.
};

/**
 * What a bitmap's header says.
 */
struct bmpInfo {
    uint32_t dataOffset; ///< Offset of the first row in the file.
    uint32_t rowBytes;   ///< Bytes of a row, padding included.
    uint16_t width;      ///< Pixels of a row.
    uint16_t height;     ///< Rows.
    uint8_t format;      ///< enum bmpFormat.
    bool topDown;        ///< The first row in the file is the top one.
};

/**
 * Read a bitmap's headers.
 *
 * @param hdr: the start of the file.
 * @param len: bytes in hdr, BMP_HEADER_READ are enough.
 * @param info: filled.
 * @return 0, -EINVAL if it is not a bitmap or is cut short, -ENOTSUP for a
 * compressed, palette or too wide one.
 */
int bmp_parse(const uint8_t *hdr, const size_t len, struct bmpInfo *info);

/**
 * One pixel of a row as RGB565.
 *
 * @param info: the bitmap.
 * @param row: the row's bytes.
 * @param x: the pixel.
 * @return the pixel.
 */
uint16_t bmp_pixel565(const struct bmpInfo *info, const uint8_t *row,
                      const uint16_t x);

/**
 * The header of a top-down RGB565 bitmap whose rows follow it.
 *
 * @param out: BMP_HEADER_565 bytes.
 * @param width: pixels of a row, even so that rows need no padding.
 * @param height: rows.
 */
void bmp_header565(uint8_t *out, const uint16_t width, const uint16_t height);

#ifdef __cplusplus
}
#endif

#endif // BMP_H
