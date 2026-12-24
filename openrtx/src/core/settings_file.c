/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/settings_file.h"
#include "core/crc.h"
#include "core/fs.h"
#include "core/utils.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define SETTINGS_FILE_MAGIC 0x4654534FU ///< "OSTF", little endian.
#define SETTINGS_FILE_VERSION 1

/*
 * Bound of what a file may hold, so that a damaged header cannot ask for a
 * large allocation: well above both structures.
 */
#define PAYLOAD_MAX 4096U

/**
 * Header of the settings file, little endian as both kinds of target.
 */
struct settingsFileHeader {
    uint32_t magic;        ///< SETTINGS_FILE_MAGIC.
    uint16_t version;      ///< SETTINGS_FILE_VERSION.
    uint16_t settingsSize; ///< Bytes of settings_t that follow.
    uint16_t channelSize;  ///< Bytes of the VFO channel after them.
    uint16_t crc;          ///< CRC-16/CCITT of the bytes after the header.
    uint32_t reserved;     ///< 0.
};

BUILD_ASSERT(sizeof(struct settingsFileHeader) == 16, settingsHeaderSize);

static bool headerValid(const struct settingsFileHeader *header,
                        const int fileSize)
{
    const size_t payload = header->settingsSize + header->channelSize;

    return (header->magic == SETTINGS_FILE_MAGIC)
        && (header->version == SETTINGS_FILE_VERSION)
        && (header->settingsSize > 0) && (header->channelSize > 0)
        && (payload <= PAYLOAD_MAX)
        && ((size_t)fileSize == (sizeof(*header) + payload));
}

static size_t smaller(const size_t a, const size_t b)
{
    return (a < b) ? a : b;
}

/*
 * Read and check one file: -ENOENT when it is not there, -EBADMSG when it
 * does not check, -EIO for a read error.
 */
static int readFile(const char *path, settings_t *settings, channel_t *vfo)
{
    struct settingsFileHeader header;
    struct fsFile *file;
    uint8_t *payload = NULL;

    int ret = fs_open(&file, path, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = fs_read(file, &header, sizeof(header));
    if (ret != (int)sizeof(header)) {
        ret = (ret < 0) ? -EIO : -EBADMSG;
        goto close;
    }

    if (headerValid(&header, fs_size(file)) == false) {
        ret = -EBADMSG;
        goto close;
    }

    const size_t size = header.settingsSize + header.channelSize;
    payload = malloc(size);
    if (payload == NULL) {
        ret = -ENOMEM;
        goto close;
    }

    ret = fs_read(file, payload, size);
    if (ret != (int)size) {
        ret = (ret < 0) ? -EIO : -EBADMSG;
        goto close;
    }

    if (crc_ccitt(payload, size) != header.crc) {
        ret = -EBADMSG;
        goto close;
    }

    memcpy(settings, payload, smaller(sizeof(*settings), header.settingsSize));
    memcpy(vfo, payload + header.settingsSize,
           smaller(sizeof(*vfo), header.channelSize));
    ret = 0;

close:
    fs_close(file);
    free(payload);
    return ret;
}

int settingsFile_load(settings_t *settings, channel_t *vfo)
{
    if (fs_isMounted() == false)
        return -ENODEV;

    int ret = readFile(SETTINGS_FILE_PATH, settings, vfo);
    if (ret == 0)
        return 0;

    // Kept for a look from the PC; the next save writes a new file
    if (ret == -EBADMSG)
        fs_rename(SETTINGS_FILE_PATH, SETTINGS_FILE_BAD_PATH);

    // A save cut between its close and its rename
    ret = readFile(SETTINGS_FILE_TMP_PATH, settings, vfo);
    if (ret == -ENOMEM)
        return ret;

    return (ret == 0) ? 0 : -ENOENT;
}

static int writeAll(struct fsFile *file, const void *data, const size_t size)
{
    const int ret = fs_write(file, data, size);
    if (ret < 0)
        return ret;

    return (ret == (int)size) ? 0 : -ENOSPC;
}

int settingsFile_save(const settings_t *settings, const channel_t *vfo)
{
    struct settingsFileHeader header = {
        .magic = SETTINGS_FILE_MAGIC,
        .version = SETTINGS_FILE_VERSION,
        .settingsSize = sizeof(*settings),
        .channelSize = sizeof(*vfo),
        .crc = crc_ccittUpdate(crc_ccitt(settings, sizeof(*settings)), vfo,
                               sizeof(*vfo)),
        .reserved = 0,
    };
    struct fsFile *file;

    int ret = fs_mkdir(SETTINGS_FILE_DIR);
    if ((ret < 0) && (ret != -EEXIST))
        return ret;

    ret = fs_open(&file, SETTINGS_FILE_TMP_PATH,
                  FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret < 0)
        return ret;

    ret = writeAll(file, &header, sizeof(header));
    if (ret == 0)
        ret = writeAll(file, settings, sizeof(*settings));
    if (ret == 0)
        ret = writeAll(file, vfo, sizeof(*vfo));

    const int closed = fs_close(file);
    if (ret == 0)
        ret = closed;
    if (ret == 0)
        ret = fs_rename(SETTINGS_FILE_TMP_PATH, SETTINGS_FILE_PATH);

    return ret;
}
