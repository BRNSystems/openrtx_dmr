/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/scan_list.h"
#include "core/cps_edit.h"
#include "core/fs.h"
#include <errno.h>
#include <string.h>

#define SCAN_LIST_DIR "/cps"

int scanList_read(const uint16_t list, uint32_t *channels, const size_t max)
{
    struct fsFile *file;
    uint16_t record[SCAN_LIST_MAX];

    if (list == 0)
        return -ENOENT;

    int ret = fs_open(&file, SCAN_LIST_PATH, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = fs_seek(file, (list - 1) * sizeof(record));
    if (ret >= 0)
        ret = fs_read(file, record, sizeof(record));
    fs_close(file);
    if (ret < 0)
        return ret;
    if ((size_t)ret < sizeof(record))
        return -ENOENT;

    size_t count = 0;
    while ((count < SCAN_LIST_MAX) && (count < max) && (record[count] != 0)) {
        channels[count] = record[count] - 1U;
        count++;
    }

    return (int)count;
}

int scanList_write(const uint16_t list, const uint32_t *channels,
                   const size_t count)
{
    struct fsFile *file;
    uint16_t record[SCAN_LIST_MAX] = { 0 };

    if (list == 0)
        return -EINVAL;
    if (count > SCAN_LIST_MAX)
        return -ENOSPC;

    for (size_t i = 0; i < count; i++) {
        if (channels[i] >= UINT16_MAX)
            return -EINVAL;
        record[i] = (uint16_t)(channels[i] + 1U);
    }

    int ret = fs_mkdir(SCAN_LIST_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    ret = fs_open(&file, SCAN_LIST_PATH, FS_O_WRITE | FS_O_CREATE);
    if (ret < 0)
        return ret;

    // Past the end the file system fills the gap with zeros: empty lists
    ret = fs_seek(file, (list - 1) * sizeof(record));
    if (ret >= 0)
        ret = fs_write(file, record, sizeof(record));
    if ((ret >= 0) && ((size_t)ret != sizeof(record)))
        ret = -EIO;

    // The data is in the file once it is closed
    const int closed = fs_close(file);

    return (ret < 0) ? ret : closed;
}

int scanList_dropChannel(const uint32_t channel)
{
    uint32_t channels[SCAN_LIST_MAX];
    int ret = 0;

    for (uint16_t list = 1; ret == 0; list++) {
        ret = scanList_read(list, channels, SCAN_LIST_MAX);
        if (ret < 0)
            break;

        uint16_t count = (uint16_t)ret;
        ret = 0;
        if (cpsEdit_listDrop(channels, &count, channel) > 0)
            ret = scanList_write(list, channels, count);
    }

    return (ret == -ENOENT) ? 0 : ret;
}
