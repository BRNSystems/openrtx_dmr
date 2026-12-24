/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/sms_history_file.h"
#include "core/fs.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define NO_SECTOR -1
#define ERASED 0xFFU
#define PATH_SIZE (sizeof(SMS_HISTORY_FILE_INBOX) + sizeof("/NN.tmp"))

/**
 * The sector last read, as the flash would hold it.
 */
struct sectorCopy {
    uint32_t generation;                   ///< fs_generation() when read.
    int16_t sector;                        ///< Sector held, or NO_SECTOR.
    uint8_t data[SMS_HISTORY_SECTOR_SIZE]; ///< Its bytes, 0xFF past the file.
};

/*
 * "/sms/inbox/NN" and "/sms/inbox/NN.tmp".
 */
static void sectorPath(char *path, const size_t sector, const bool tmp)
{
    static const char hex[] = "0123456789ABCDEF";
    const size_t dirLen = strlen(SMS_HISTORY_FILE_INBOX);

    memcpy(path, SMS_HISTORY_FILE_INBOX, dirLen);
    path[dirLen] = '/';
    path[dirLen + 1] = hex[(sector >> 4) & 0x0F];
    path[dirLen + 2] = hex[sector & 0x0F];
    path[dirLen + 3] = '\0';
    if (tmp)
        strcpy(path + dirLen + 3, ".tmp");
}

static int loadSector(struct sectorCopy *copy, const size_t sector)
{
    const uint32_t generation = fs_generation();
    if ((copy->sector == (int16_t)sector) && (copy->generation == generation))
        return 0;

    char path[PATH_SIZE];
    struct fsFile *file;

    copy->sector = NO_SECTOR;
    memset(copy->data, ERASED, sizeof(copy->data));
    sectorPath(path, sector, false);

    int ret = fs_open(&file, path, FS_O_READ);
    if (ret == 0) {
        ret = fs_read(file, copy->data, sizeof(copy->data));
        fs_close(file);
    }

    // No file: an erased sector
    if ((ret < 0) && (ret != -ENOENT))
        return ret;

    copy->sector = (int16_t)sector;
    copy->generation = generation;
    return 0;
}

/*
 * Write the copy to its file, without the erased bytes at its end.
 */
static int storeSector(struct sectorCopy *copy)
{
    char path[PATH_SIZE];
    char tmp[PATH_SIZE];
    struct fsFile *file;

    size_t used = sizeof(copy->data);
    while ((used > 0) && (copy->data[used - 1] == ERASED))
        used--;

    int ret = fs_mkdir(SMS_HISTORY_FILE_DIR);
    if ((ret == 0) || (ret == -EEXIST))
        ret = fs_mkdir(SMS_HISTORY_FILE_INBOX);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    sectorPath(path, copy->sector, false);
    sectorPath(tmp, copy->sector, true);
    ret = fs_open(&file, tmp, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret < 0)
        return ret;

    ret = fs_write(file, copy->data, used);
    if ((ret >= 0) && (ret != (int)used))
        ret = -ENOSPC;

    const int closed = fs_close(file);
    if (ret >= 0)
        ret = closed;
    if (ret == 0)
        ret = fs_rename(tmp, path);

    return ret;
}

/*
 * The ring reads and writes records and the tail of a sector, never across
 * two sectors.
 */
static bool inOneSector(const uint32_t offset, const size_t length)
{
    const uint32_t end = SMS_HISTORY_SECTOR_SIZE * SMS_HISTORY_SECTOR_COUNT;

    return (length <= SMS_HISTORY_SECTOR_SIZE) && (offset < end)
        && ((offset / SMS_HISTORY_SECTOR_SIZE)
            == ((offset + length - 1) / SMS_HISTORY_SECTOR_SIZE));
}

static int fileRead(void *context, const uint32_t offset, void *data,
                    const size_t length)
{
    struct sectorCopy *copy = context;

    if (!inOneSector(offset, length))
        return -EINVAL;

    const int ret = loadSector(copy, offset / SMS_HISTORY_SECTOR_SIZE);
    if (ret < 0)
        return ret;

    memcpy(data, copy->data + (offset % SMS_HISTORY_SECTOR_SIZE), length);
    return 0;
}

static int fileWrite(void *context, const uint32_t offset, const void *data,
                     const size_t length)
{
    struct sectorCopy *copy = context;
    const uint8_t *bytes = data;

    if (!inOneSector(offset, length))
        return -EINVAL;

    int ret = loadSector(copy, offset / SMS_HISTORY_SECTOR_SIZE);
    if (ret < 0)
        return ret;

    // As on the flash: a write only clears bits
    uint8_t *dest = copy->data + (offset % SMS_HISTORY_SECTOR_SIZE);
    for (size_t i = 0; i < length; i++)
        dest[i] &= bytes[i];

    ret = storeSector(copy);

    // Read back from the file next time, whatever it now holds
    if (ret < 0)
        copy->sector = NO_SECTOR;
    else
        copy->generation = fs_generation();

    return ret;
}

static int fileErase(void *context, const uint32_t offset, const size_t length)
{
    struct sectorCopy *copy = context;
    char path[PATH_SIZE];

    if (((offset % SMS_HISTORY_SECTOR_SIZE) != 0)
        || ((length % SMS_HISTORY_SECTOR_SIZE) != 0))
        return -EINVAL;

    const size_t first = offset / SMS_HISTORY_SECTOR_SIZE;
    const size_t end = first + (length / SMS_HISTORY_SECTOR_SIZE);
    if (end > SMS_HISTORY_SECTOR_COUNT)
        return -EINVAL;

    copy->sector = NO_SECTOR;
    for (size_t sector = first; sector < end; sector++) {
        sectorPath(path, sector, false);
        const int ret = fs_remove(path);
        if ((ret < 0) && (ret != -ENOENT))
            return ret;
    }

    return 0;
}

int sms_history_file_init(struct sms_history_store *store)
{
    static const struct sms_history_storage storage = {
        .read = fileRead,
        .write = fileWrite,
        .erase = fileErase,
    };

    struct sectorCopy *copy = malloc(sizeof(*copy));
    if (copy == NULL)
        return -ENOMEM;

    copy->sector = NO_SECTOR;
    copy->generation = 0;

    const int ret = sms_history_init(store, &storage, copy);
    if (ret < 0)
        free(copy);

    return ret;
}

void sms_history_file_terminate(struct sms_history_store *store)
{
    free(store->context);
    store->context = NULL;
}
