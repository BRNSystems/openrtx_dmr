/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_fs.h"
#include "core/config_file.h"
#include "core/fs.h"
#include "core/hostlink.h"
#include "core/eventlog.h"
#include "core/log.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define INFO_BYTES 12     ///< Block size, block count, blocks used.
#define ENTRY_BYTES 6     ///< Type (1), size (4), name length (1).
#define STAT_BYTES 5      ///< Type (1), size (4).
#define LIST_ARG_BYTES 2  ///< First entry.
#define READ_ARG_BYTES 6  ///< Offset (4), length (2).
#define WRITE_ARG_BYTES 5 ///< Offset (4), path length (1).
#define LIST_RESP_MAX HOSTLINK_FS_READ_MAX

/**
 * The file being written, open between two chunks: opening it for each one
 * makes littlefs copy its last block and write its directory every time.
 */
struct upload {
    struct fsFile *file;
    long long lastChunk; ///< When the last chunk came, getTick().
    uint32_t size;       ///< Where the next one goes.
    char path[];
};

static struct upload *upload; ///< NULL: none.
static int lateError;         ///< Of a file closed after its last answer.

/*
 * Copy a path out of the payload, NUL terminated: absolute, with no NUL in
 * it, up to FS_PATH_MAX bytes.
 */
static int getPath(char *path, const uint8_t *src, const size_t len)
{
    if ((len == 0) || (len > FS_PATH_MAX) || (src[0] != '/'))
        return -EINVAL;

    if (memchr(src, '\0', len) != NULL)
        return -EINVAL;

    memcpy(path, src, len);
    path[len] = '\0';

    return 0;
}

static int cmdInfo(const size_t len, uint8_t *resp, size_t *respLen)
{
    struct fsUsage usage;

    if (len != 0)
        return -EINVAL;

    int ret = fs_usage(&usage);
    if (ret < 0)
        return ret;

    putLe32(resp, usage.blockSize);
    putLe32(resp + 4, usage.blockCount);
    putLe32(resp + 8, usage.blocksUsed);
    *respLen = INFO_BYTES;

    return 0;
}

static int cmdList(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
    char path[FS_PATH_MAX + 1];
    struct fsInfo info;
    struct fsDir *dir;

    if (len <= LIST_ARG_BYTES)
        return -EINVAL;

    int ret = getPath(path, arg + LIST_ARG_BYTES, len - LIST_ARG_BYTES);
    if (ret < 0)
        return ret;

    ret = fs_dirOpen(&dir, path);
    if (ret < 0)
        return ret;

    // The entries before the first one asked for are skipped
    size_t skip = getLe16(arg);
    size_t n = 0;
    while ((ret = fs_dirRead(dir, &info)) == 1) {
        if (skip > 0) {
            skip--;
            continue;
        }

        size_t nameLen = strlen(info.name);
        if ((n + ENTRY_BYTES + nameLen) > LIST_RESP_MAX)
            break;

        resp[n] = info.type;
        putLe32(resp + n + 1, info.size);
        resp[n + 5] = nameLen;
        memcpy(resp + n + ENTRY_BYTES, info.name, nameLen);
        n += ENTRY_BYTES + nameLen;
    }

    int closed = fs_dirClose(dir);
    if (ret < 0)
        return ret;
    if (closed < 0)
        return closed;

    *respLen = n;
    return 0;
}

static int cmdStat(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
    char path[FS_PATH_MAX + 1];
    struct fsInfo info;

    int ret = getPath(path, arg, len);
    if (ret < 0)
        return ret;

    ret = fs_stat(path, &info);
    if (ret < 0)
        return ret;

    resp[0] = info.type;
    putLe32(resp + 1, info.size);
    *respLen = STAT_BYTES;

    return 0;
}

static int cmdRead(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
    char path[FS_PATH_MAX + 1];
    struct fsFile *file;

    if (len <= READ_ARG_BYTES)
        return -EINVAL;

    size_t count = getLe16(arg + 4);
    if ((count == 0) || (count > HOSTLINK_FS_READ_MAX))
        return -EINVAL;

    int ret = getPath(path, arg + READ_ARG_BYTES, len - READ_ARG_BYTES);
    if (ret < 0)
        return ret;

    ret = fs_open(&file, path, FS_O_READ);
    if (ret < 0)
        return ret;

    ret = fs_seek(file, getLe32(arg));
    if (ret == 0)
        ret = fs_read(file, resp, count);

    int closed = fs_close(file);
    if (ret < 0)
        return ret;
    if (closed < 0)
        return closed;

    *respLen = ret;
    return 0;
}

/*
 * Close the file being written: only now are its new bytes part of it.
 */
static int closeUpload(void)
{
    if (upload == NULL)
        return 0;

    int ret = fs_close(upload->file);
    free(upload);
    upload = NULL;

    return ret;
}

void hostlink_fsRelease(void)
{
    int ret = closeUpload();
    if (ret < 0) {
        lateError = ret;
        log_write(LOG_LEVEL_WARN, "fs", "file from the PC not stored: %d", ret);
    }
}

void hostlink_fsPoll(const long long now)
{
    if ((upload != NULL) && ((now - upload->lastChunk) >= HOSTLINK_FS_IDLE_MS))
        hostlink_fsRelease();
}

static int takeLateError(void)
{
    int ret = lateError;
    lateError = 0;
    return ret;
}

/*
 * Keep an open file for the next chunk, or close it.
 */
static int keepOpen(struct fsFile *file, const char *path, const uint32_t size)
{
    const size_t pathBytes = strlen(path) + 1;

    upload = malloc(sizeof(*upload) + pathBytes);
    if (upload == NULL)
        return fs_close(file);

    upload->file = file;
    upload->lastChunk = getTick();
    upload->size = size;
    memcpy(upload->path, path, pathBytes);

    return 0;
}

/*
 * Write the next chunk to the open file. One shorter than it could be is the
 * last.
 */
static int writeNext(const uint8_t *data, const size_t len)
{
    int ret = fs_write(upload->file, data, len);
    if ((ret < 0) || (len < HOSTLINK_FS_WRITE_MAX)) {
        int closed = closeUpload();
        return (ret < 0) ? ret : closed;
    }

    upload->size += len;
    upload->lastChunk = getTick();
    return 0;
}

/*
 * Offset 0 starts the file anew; any other offset appends, and must be where
 * the file ends, so that a lost or repeated chunk is noticed. The first chunk
 * is stored at once: that gives the room of the old file back.
 */
static int cmdWrite(const uint8_t *arg, const size_t len)
{
    char path[FS_PATH_MAX + 1];
    struct fsFile *file;

    if (len <= WRITE_ARG_BYTES)
        return -EINVAL;

    size_t pathLen = arg[4];
    if ((WRITE_ARG_BYTES + pathLen) > len)
        return -EINVAL;

    size_t dataLen = len - WRITE_ARG_BYTES - pathLen;
    if (dataLen > HOSTLINK_FS_WRITE_MAX)
        return -EINVAL;

    int ret = getPath(path, arg + WRITE_ARG_BYTES, pathLen);
    if (ret < 0)
        return ret;

    if (rtx_isTransmitting())
        return -EBUSY;

    const uint32_t offset = getLe32(arg);
    const uint8_t *data = arg + WRITE_ARG_BYTES + pathLen;
    if ((upload != NULL) && (offset != 0) && (offset == upload->size)
        && (strcmp(path, upload->path) == 0))
        return writeNext(data, dataLen);

    // Another file, another place in it, or a new start
    hostlink_fsRelease();
    ret = takeLateError();
    if ((ret < 0) && (offset != 0))
        return ret;

    uint8_t flags = FS_O_WRITE;
    if (offset == 0)
        flags |= FS_O_CREATE | FS_O_TRUNC;
    else
        flags |= FS_O_APPEND;

    ret = fs_open(&file, path, flags);
    if (ret < 0)
        return ret;

    ret = fs_size(file);
    if ((ret >= 0) && ((uint32_t)ret != offset))
        ret = -EINVAL;

    if (ret >= 0)
        ret = fs_write(file, data, dataLen);

    if ((ret >= 0) && (offset != 0) && (dataLen == HOSTLINK_FS_WRITE_MAX))
        return keepOpen(file, path, offset + dataLen);

    int closed = fs_close(file);
    if (ret < 0)
        return ret;

    return closed;
}

static int cmdRemove(const uint8_t *arg, const size_t len)
{
    char path[FS_PATH_MAX + 1];

    int ret = getPath(path, arg, len);
    if (ret < 0)
        return ret;

    if (rtx_isTransmitting())
        return -EBUSY;

    return fs_remove(path);
}

static int cmdMkdir(const uint8_t *arg, const size_t len)
{
    char path[FS_PATH_MAX + 1];

    int ret = getPath(path, arg, len);
    if (ret < 0)
        return ret;

    if (rtx_isTransmitting())
        return -EBUSY;

    return fs_mkdir(path);
}

static int cmdRename(const uint8_t *arg, const size_t len)
{
    char oldPath[FS_PATH_MAX + 1];
    char newPath[FS_PATH_MAX + 1];

    const uint8_t *nul = memchr(arg, '\0', len);
    if (nul == NULL)
        return -EINVAL;

    size_t oldLen = nul - arg;
    int ret = getPath(oldPath, arg, oldLen);
    if (ret == 0)
        ret = getPath(newPath, nul + 1, len - oldLen - 1);
    if (ret < 0)
        return ret;

    if (rtx_isTransmitting())
        return -EBUSY;

#ifdef CONFIG_SETTINGS_INI
    // The radio must not write over it before the PC has it read
    if (strcmp(newPath, CONFIG_SETTINGS_PATH) == 0) {
        state_holdSettings(true);
        ret = fs_rename(oldPath, newPath);
        if (ret < 0)
            state_holdSettings(false);
        return ret;
    }
#endif

    return fs_rename(oldPath, newPath);
}

static int cmdFormat(const uint8_t *arg, const size_t len)
{
    const size_t wordLen = strlen(HOSTLINK_FS_FORMAT_WORD);

    if ((len != wordLen) || (memcmp(arg, HOSTLINK_FS_FORMAT_WORD, len) != 0))
        return -EINVAL;

    if (rtx_isTransmitting())
        return -EBUSY;

#ifdef CONFIG_SETTINGS_INI
    // No file may be open: a save of the settings ends first
    state_holdSettings(true);
#endif
    int ret = fs_format();
#ifdef CONFIG_SETTINGS_INI
    state_holdSettings(false);
#endif
    if (ret == 0)
        log_write(LOG_LEVEL_WARN, "fs", "formatted from the host link");

    return ret;
}

static int cmdUnmount(const size_t len)
{
    if (len != 0)
        return -EINVAL;

    log_write(LOG_LEVEL_WARN, "fs", "unmounted from the host link");
    log_flush();
#ifdef CONFIG_EVENT_LOG
    eventlog_flush();
#endif

#ifdef CONFIG_SETTINGS_INI
    state_holdSettings(true);
#endif
    const int ret = fs_unmount();
#ifdef CONFIG_SETTINGS_INI
    state_holdSettings(false);
#endif

    return ret;
}

int hostlink_fsCommand(const uint8_t cmd, const uint8_t *arg, const size_t len,
                       uint8_t *resp, size_t *respLen)
{
    *respLen = 0;

    if (cmd != HOSTLINK_CMD_FS_WRITE) {
        hostlink_fsRelease();
        const int ret = takeLateError();
        if ((ret < 0) && (cmd != HOSTLINK_CMD_FS_FORMAT))
            return ret;
    }

    switch (cmd) {
        case HOSTLINK_CMD_FS_INFO:
            return cmdInfo(len, resp, respLen);
        case HOSTLINK_CMD_FS_LIST:
            return cmdList(arg, len, resp, respLen);
        case HOSTLINK_CMD_FS_STAT:
            return cmdStat(arg, len, resp, respLen);
        case HOSTLINK_CMD_FS_READ:
            return cmdRead(arg, len, resp, respLen);
        case HOSTLINK_CMD_FS_WRITE:
            return cmdWrite(arg, len);
        case HOSTLINK_CMD_FS_REMOVE:
            return cmdRemove(arg, len);
        case HOSTLINK_CMD_FS_MKDIR:
            return cmdMkdir(arg, len);
        case HOSTLINK_CMD_FS_RENAME:
            return cmdRename(arg, len);
        case HOSTLINK_CMD_FS_FORMAT:
            return cmdFormat(arg, len);
        case HOSTLINK_CMD_FS_UNMOUNT:
            return cmdUnmount(len);
        default:
            return -ENOTSUP;
    }
}
