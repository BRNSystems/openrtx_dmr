/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "hwconfig.h"
#include "core/bmp.h"
#include "core/fs.h"
#include "core/graphics.h"
#include "core/screenshot.h"

#define PREFIX "scr"
#define SUFFIX ".bmp"
#define DIGITS 4
#define TMP_PATH SCREENSHOT_DIR "/shot.tmp"

int32_t screenshot_number(const char *name)
{
    const size_t prefix = strlen(PREFIX);
    int32_t number = 0;

    if ((strlen(name) != (prefix + DIGITS + strlen(SUFFIX)))
        || (strncmp(name, PREFIX, prefix) != 0)
        || (strcmp(name + prefix + DIGITS, SUFFIX) != 0))
        return -1;

    for (size_t i = prefix; i < (prefix + DIGITS); i++) {
        if ((name[i] < '0') || (name[i] > '9'))
            return -1;
        number = (number * 10) + (name[i] - '0');
    }

    return number;
}

/*
 * The highest number in the directory, 0 when there is none.
 */
static int highestNumber(void)
{
    struct fsDir *dir;
    struct fsInfo info;
    int32_t highest = 0;
    int ret = fs_dirOpen(&dir, SCREENSHOT_DIR);

    if (ret < 0)
        return ret;

    while ((ret = fs_dirRead(dir, &info)) == 1) {
        const int32_t number = screenshot_number(info.name);
        if ((info.type == FS_TYPE_FILE) && (number > highest))
            highest = number;
    }

    fs_dirClose(dir);
    return (ret < 0) ? ret : (int)highest;
}

#ifdef CONFIG_PIX_FMT_RGB565
static int writePicture(void)
{
    uint8_t header[BMP_HEADER_565];
    struct fsFile *file;
    const size_t pixels = CONFIG_SCREEN_WIDTH * CONFIG_SCREEN_HEIGHT * 2;
    int ret = fs_open(&file, TMP_PATH, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);

    if (ret < 0)
        return ret;

    bmp_header565(header, CONFIG_SCREEN_WIDTH, CONFIG_SCREEN_HEIGHT);
    ret = fs_write(file, header, sizeof(header));
    // The framebuffer holds RGB565 in the CPU's order, little endian
    if (ret >= 0)
        ret = fs_write(file, gfx_framebuffer(), pixels);

    const int closed = fs_close(file);
    if (ret >= 0)
        ret = closed;
    if (ret < 0)
        fs_remove(TMP_PATH);

    return (ret < 0) ? ret : 0;
}
#endif

int screenshot_save(char *name)
{
#ifdef CONFIG_PIX_FMT_RGB565
    char path[sizeof(SCREENSHOT_DIR) + SCREENSHOT_NAME_MAX];
    char file[SCREENSHOT_NAME_MAX];

    if (!fs_isMounted())
        return -ENODEV;

    int ret = fs_mkdir(SCREENSHOT_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    ret = highestNumber();
    if (ret < 0)
        return ret;
    if (ret >= SCREENSHOT_MAX)
        return -ENOSPC;

    snprintf(file, sizeof(file), PREFIX "%04d" SUFFIX, ret + 1);
    snprintf(path, sizeof(path), SCREENSHOT_DIR "/%s", file);

    ret = writePicture();
    if (ret == 0)
        ret = fs_rename(TMP_PATH, path);
    if ((ret == 0) && (name != NULL))
        memcpy(name, file, sizeof(file));

    return ret;
#else
    (void)name;
    return -ENOTSUP;
#endif
}
