/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_FILE_BROWSER

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "core/bmp.h"
#include "core/fs.h"
#include "core/graphics.h"
#include "ui/ui_default.h"

/**
 * The picture shown, on the heap while it is open: one row of the file
 * follows the struct.
 */
struct imageView {
    struct bmpInfo info;        ///< The bitmap's header.
    char path[FS_PATH_MAX + 1]; ///< The file.
    uint16_t width;             ///< Pixels drawn across.
    uint16_t height;            ///< Rows drawn.
    uint8_t row[];              ///< info.rowBytes bytes.
};

static struct imageView *iv;

static int readHeader(const char *path, struct bmpInfo *info)
{
    uint8_t hdr[BMP_HEADER_READ];
    struct fsFile *file;
    int ret = fs_open(&file, path, FS_O_READ);

    if (ret < 0)
        return ret;

    ret = fs_read(file, hdr, sizeof(hdr));
    fs_close(file);
    if (ret < 0)
        return ret;

    return bmp_parse(hdr, (size_t)ret, info);
}

/*
 * The largest size of the picture that fits the screen, keeping its shape.
 */
static void fitScreen(struct imageView *v)
{
    const uint32_t w = v->info.width;
    const uint32_t h = v->info.height;

    if ((w * CONFIG_SCREEN_HEIGHT) > (h * CONFIG_SCREEN_WIDTH)) {
        v->width = CONFIG_SCREEN_WIDTH;
        v->height = (uint16_t)((h * CONFIG_SCREEN_WIDTH) / w);
    } else {
        v->height = CONFIG_SCREEN_HEIGHT;
        v->width = (uint16_t)((w * CONFIG_SCREEN_HEIGHT) / h);
    }

    if (v->width == 0)
        v->width = 1;
    if (v->height == 0)
        v->height = 1;
}

int _ui_imageOpen(const char *path)
{
    struct bmpInfo info;
    int ret = readHeader(path, &info);

    // A file that is not a bitmap, as one this viewer does not read
    if (ret == -EINVAL)
        ret = -ENOTSUP;
    if (ret < 0)
        return ret;

    free(iv);
    iv = malloc(sizeof(struct imageView) + info.rowBytes);
    if (iv == NULL)
        return -ENOMEM;

    iv->info = info;
    strncpy(iv->path, path, FS_PATH_MAX);
    iv->path[FS_PATH_MAX] = '\0';
    fitScreen(iv);

    return 0;
}

void _ui_imageClose(void)
{
    free(iv);
    iv = NULL;
}

bool _ui_imageKey(const kbd_msg_t msg)
{
    return (msg.keys & (KEY_ESC | KEY_ENTER)) == 0;
}

bool _ui_isImage(const char *name)
{
    const size_t len = strlen(name);
    const char *ext = name + len - 4;

    return (len > 4) && (ext[0] == '.') && ((ext[1] | 0x20) == 'b')
        && ((ext[2] | 0x20) == 'm') && ((ext[3] | 0x20) == 'p');
}

static color_t rgb565(const uint16_t p)
{
    const color_t c = {
        (uint8_t)((p >> 8) & 0xF8),
        (uint8_t)((p >> 3) & 0xFC),
        (uint8_t)((p << 3) & 0xF8),
        255,
    };

    return c;
}

static int readRow(struct fsFile *file, const uint16_t row)
{
    const struct bmpInfo *info = &iv->info;
    const uint16_t fileRow = info->topDown ? row :
                                             (uint16_t)(info->height - 1 - row);
    int ret = fs_seek(file, info->dataOffset + (fileRow * info->rowBytes));

    if (ret == 0)
        ret = fs_read(file, iv->row, info->rowBytes);
    if ((ret >= 0) && ((uint32_t)ret < info->rowBytes))
        ret = -EIO;

    return (ret < 0) ? ret : 0;
}

/*
 * Each row drawn reads the row of the file under it, once per row of the
 * file: the picture is never held whole.
 */
static int drawPicture(void)
{
    struct fsFile *file;
    const int16_t left = (int16_t)((CONFIG_SCREEN_WIDTH - iv->width) / 2);
    const int16_t top = (int16_t)((CONFIG_SCREEN_HEIGHT - iv->height) / 2);
    int32_t loaded = -1;
    int ret = fs_open(&file, iv->path, FS_O_READ);

    if (ret < 0)
        return ret;

    for (uint16_t y = 0; (y < iv->height) && (ret == 0); y++) {
        const uint16_t sy =
            (uint16_t)(((uint32_t)y * iv->info.height) / iv->height);
        if (sy != loaded) {
            ret = readRow(file, sy);
            loaded = sy;
        }

        for (uint16_t x = 0; (x < iv->width) && (ret == 0); x++) {
            const uint16_t sx =
                (uint16_t)(((uint32_t)x * iv->info.width) / iv->width);
            const point_t pos = { (int16_t)(left + x), (int16_t)(top + y) };
            gfx_setPixel(pos, rgb565(bmp_pixel565(&iv->info, iv->row, sx)));
        }
    }

    fs_close(file);
    return ret;
}

void _ui_drawImage(void)
{
    gfx_clearScreen();
    if (iv == NULL)
        return;

    if (drawPicture() < 0)
        gfx_print(layout.line3_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Cannot read");
}

bool _ui_imageShow(const char *path)
{
    if (_ui_imageOpen(path) < 0)
        return false;

    const bool shown = (drawPicture() == 0);
    _ui_imageClose();
    if (!shown)
        gfx_clearScreen();

    return shown;
}

#endif // CONFIG_FILE_BROWSER
