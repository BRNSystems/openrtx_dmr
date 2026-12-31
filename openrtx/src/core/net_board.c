/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_board.h"
#include "core/fs.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <string.h>

#define GAP_MS 10000 ///< Between two notes: each erases a block of flash.

static uint32_t lastAdd; ///< When the last note was written, 0: none.

/*
 * Number of the newest note, 0 for an empty file.
 */
static int newest(struct fsFile *file, uint32_t *number)
{
    uint32_t found;

    *number = 0;
    for (size_t i = 0; i < NET_BOARD_NOTES; i++) {
        int ret = fs_seek(file, i * sizeof(struct netNote));
        if (ret == 0)
            ret = fs_read(file, &found, sizeof(found));
        if (ret < 0)
            return ret;
        if (ret < (int)sizeof(found))
            break;
        if (found > *number)
            *number = found;
    }

    return 0;
}

int netBoard_read(const size_t index, struct netNote *note)
{
    struct fsFile *file;
    uint32_t number;

    int ret = fs_open(&file, NET_BOARD_FILE, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = newest(file, &number);
    if ((ret == 0) && ((index >= NET_BOARD_NOTES) || (index >= number)))
        ret = -ENOENT;
    if (ret == 0) {
        number -= index;
        ret = fs_seek(file, (number % NET_BOARD_NOTES) * sizeof(*note));
    }
    if (ret == 0)
        ret = fs_read(file, note, sizeof(*note));
    fs_close(file);

    if (ret < 0)
        return ret;
    if ((ret != sizeof(*note)) || (note->number != number))
        return -ENOENT;

    note->name[NET_BOARD_NAME_SIZE - 1] = '\0';
    note->text[NET_BOARD_TEXT_SIZE - 1] = '\0';
    return 0;
}

int netBoard_add(struct netNote *note, const uint32_t now)
{
    struct fsFile *file;
    uint32_t number;

    if (note->text[0] == '\0')
        return -EINVAL;
    if (rtx_isTransmitting())
        return -EBUSY;
    if ((lastAdd != 0) && ((now - lastAdd) < GAP_MS))
        return -EAGAIN;

    fs_mkdir(NET_BOARD_DIR);
    int ret = fs_open(&file, NET_BOARD_FILE,
                      FS_O_READ | FS_O_WRITE | FS_O_CREATE);
    if (ret < 0)
        return ret;

    ret = newest(file, &number);
    if (ret == 0) {
        note->number = number + 1;
        memset(note->reserved, 0x00, sizeof(note->reserved));
        ret = fs_seek(file, (note->number % NET_BOARD_NOTES) * sizeof(*note));
    }
    if (ret == 0)
        ret = fs_write(file, note, sizeof(*note));
    const int closed = fs_close(file);

    if (ret < 0)
        return ret;
    lastAdd = (now != 0) ? now : 1;
    return closed;
}
