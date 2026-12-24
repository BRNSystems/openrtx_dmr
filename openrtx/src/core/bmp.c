/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <string.h>
#include "core/bmp.h"
#include "core/utils.h"

// Offsets in the file, from Microsoft's BITMAPFILEHEADER and
// BITMAPINFOHEADER documentation (see bmp.h)
#define OFF_MAGIC 0
#define OFF_DATA 10
#define OFF_INFO_SIZE 14
#define OFF_WIDTH 18
#define OFF_HEIGHT 22
#define OFF_PLANES 26
#define OFF_BPP 28
#define OFF_COMPRESSION 30
#define OFF_IMAGE_SIZE 34
#define OFF_RESOLUTION 38
#define OFF_MASKS 54

#define INFO_HEADER_SIZE 40   ///< BITMAPINFOHEADER.
#define PIXELS_PER_METRE 2835 ///< 72 dpi.

/**
 * biCompression values.
 */
enum bmpCompression {
    BI_RGB = 0,
    BI_BITFIELDS = 3,
};

static const uint32_t masks565[] = { 0xF800, 0x07E0, 0x001F };
static const uint32_t masks555[] = { 0x7C00, 0x03E0, 0x001F };

static bool masksAre(const uint8_t *hdr, const uint32_t *masks)
{
    for (size_t i = 0; i < 3; i++) {
        if (getLe32(hdr + OFF_MASKS + (4 * i)) != masks[i])
            return false;
    }

    return true;
}

/*
 * The layout of the pixels, from the depth and the compression.
 */
static int pixelFormat(const uint8_t *hdr, const size_t len, const uint16_t bpp,
                       const uint32_t compression)
{
    const bool fields = compression == BI_BITFIELDS;

    if ((compression != BI_RGB) && !fields)
        return -ENOTSUP;
    if (fields && (len < (OFF_MASKS + 12)))
        return -EINVAL;

    switch (bpp) {
        case 16:
            if (!fields || masksAre(hdr, masks555))
                return BMP_RGB555;
            return masksAre(hdr, masks565) ? BMP_RGB565 : -ENOTSUP;
        case 24:
            return fields ? -ENOTSUP : BMP_BGR24;
        case 32:
            return BMP_BGRX32;
        default:
            return -ENOTSUP;
    }
}

int bmp_parse(const uint8_t *hdr, const size_t len, struct bmpInfo *info)
{
    if ((len < OFF_MASKS) || (hdr[OFF_MAGIC] != 'B')
        || (hdr[OFF_MAGIC + 1] != 'M'))
        return -EINVAL;

    if ((getLe32(hdr + OFF_INFO_SIZE) < INFO_HEADER_SIZE)
        || (getLe16(hdr + OFF_PLANES) != 1))
        return -EINVAL;

    const int32_t width = (int32_t)getLe32(hdr + OFF_WIDTH);
    const int32_t height = (int32_t)getLe32(hdr + OFF_HEIGHT);
    const uint16_t bpp = getLe16(hdr + OFF_BPP);
    const int format = pixelFormat(hdr, len, bpp,
                                   getLe32(hdr + OFF_COMPRESSION));

    if (format < 0)
        return format;
    if ((width <= 0) || (height == 0) || (height == INT32_MIN))
        return -EINVAL;
    if ((width > BMP_MAX_WIDTH) || (height > UINT16_MAX)
        || (height < -UINT16_MAX))
        return -ENOTSUP;

    info->dataOffset = getLe32(hdr + OFF_DATA);
    info->width = (uint16_t)width;
    info->height = (uint16_t)((height < 0) ? -height : height);
    info->topDown = height < 0;
    info->format = (uint8_t)format;
    // Rows are padded to four bytes
    info->rowBytes = ((((uint32_t)width * bpp) + 31) / 32) * 4;

    return 0;
}

uint16_t bmp_pixel565(const struct bmpInfo *info, const uint8_t *row,
                      const uint16_t x)
{
    uint16_t v;
    const uint8_t *p;

    switch (info->format) {
        case BMP_RGB565:
            return getLe16(row + (2 * x));
        case BMP_RGB555:
            v = getLe16(row + (2 * x));
            // Green gains a low bit, a copy of its top one
            return (uint16_t)(((v & 0x7FE0) << 1) | ((v >> 4) & 0x20)
                              | (v & 0x1F));
        case BMP_BGR24:
            p = row + (3 * x);
            break;
        default:
            p = row + (4 * x);
            break;
    }

    return (uint16_t)(((p[2] & 0xF8) << 8) | ((p[1] & 0xFC) << 3)
                      | (p[0] >> 3));
}

void bmp_header565(uint8_t *out, const uint16_t width, const uint16_t height)
{
    const uint32_t image = (uint32_t)width * height * 2;

    memset(out, 0, BMP_HEADER_565);
    out[OFF_MAGIC] = 'B';
    out[OFF_MAGIC + 1] = 'M';
    putLe32(out + 2, BMP_HEADER_565 + image);
    putLe32(out + OFF_DATA, BMP_HEADER_565);
    putLe32(out + OFF_INFO_SIZE, INFO_HEADER_SIZE);
    putLe32(out + OFF_WIDTH, width);
    putLe32(out + OFF_HEIGHT, (uint32_t)(-(int32_t)height));
    putLe16(out + OFF_PLANES, 1);
    putLe16(out + OFF_BPP, 16);
    putLe32(out + OFF_COMPRESSION, BI_BITFIELDS);
    putLe32(out + OFF_IMAGE_SIZE, image);
    putLe32(out + OFF_RESOLUTION, PIXELS_PER_METRE);
    putLe32(out + OFF_RESOLUTION + 4, PIXELS_PER_METRE);
    for (size_t i = 0; i < 3; i++)
        putLe32(out + OFF_MASKS + (4 * i), masks565[i]);
}
