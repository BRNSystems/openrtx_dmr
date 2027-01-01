/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/nvmem.h"
#include <limits.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include "posix_file.h"

int posixFile_init(struct nvmFileDevice *dev, const char *fileName,
                   const size_t size)
{
    // Test if file exists, if it doesn't create it.
    int flags = O_RDWR;
    int ret = access(fileName, F_OK);
    if (ret != 0)
        flags |= O_CREAT | O_EXCL;

    // Open file
    int fd = open(fileName, flags, S_IRUSR | S_IWUSR);
    if (fd < 0)
        return fd;

    struct stat st;
    if (fstat(fd, &st) < 0) {
        close(fd);
        return -errno;
    }

    // Truncate to size, pad with zeroes if extending.
    ftruncate(fd, size);

    // Flash starts erased
    if ((dev->info->device_info & NVM_ERASE) && ((size_t)st.st_size < size)) {
        uint8_t erased[POSIX_FLASH_ERASE_SIZE];

        memset(erased, 0xFF, sizeof(erased));
        lseek(fd, st.st_size, SEEK_SET);
        for (size_t pos = st.st_size; pos < size;) {
            size_t n = size - pos;
            if (n > sizeof(erased))
                n = sizeof(erased);
            if (write(fd, erased, n) != (ssize_t)n) {
                close(fd);
                return -EIO;
            }
            pos += n;
        }
    }

    dev->fd = fd;

    return (flags & O_CREAT) ? 1 : 0;
}

int posixFile_terminate(struct nvmFileDevice *dev)
{
    if (dev->fd < 0)
        return -EBADF;

    fsync(dev->fd);
    close(dev->fd);

    dev->fd = -1;

    return 0;
}

static int nvm_api_read(const struct nvmDevice *dev, uint32_t offset,
                        void *data, size_t len)
{
    struct nvmFileDevice *pDev = (struct nvmFileDevice *)(dev);
    int ret;

    if (pDev->fd < 0)
        return -EBADF;

    lseek(pDev->fd, offset, SEEK_SET);
    ret = read(pDev->fd, data, len);
    if (ret < 0)
        return errno;

    return 0;
}

static int nvm_api_write(const struct nvmDevice *dev, uint32_t offset,
                         const void *data, size_t len)
{
    struct nvmFileDevice *pDev = (struct nvmFileDevice *)(dev);
    int ret;

    if (pDev->fd < 0)
        return -EBADF;

    lseek(pDev->fd, offset, SEEK_SET);
    ret = write(pDev->fd, data, len);
    if (ret < 0)
        return errno;

    return 0;
}

/**
 * What a power cut leaves of a write or an erase.
 */
enum powerState {
    POWER_ON,  ///< The operation completes.
    POWER_CUT, ///< The power fails during the operation.
    POWER_OFF, ///< The power is gone: nothing happens.
};

static long cutBudget = -1; ///< Writes and erases left before the cut.
static bool cutDone;        ///< The cut operation happened.
static enum posixFlashCut cutKind = POSIX_CUT_HALF; ///< What a cut leaves.

void posixFlash_cutKind(const enum posixFlashCut kind)
{
    cutKind = kind;
}

void posixFlash_cutAfter(const long ops)
{
    cutBudget = ops;
    cutDone = false;
}

bool posixFlash_cutHappened(void)
{
    return cutDone;
}

/*
 * Count a write or an erase against the power cut budget.
 */
static enum powerState powerState(void)
{
    if (cutBudget < 0)
        return POWER_ON;
    if (cutBudget > 0) {
        cutBudget--;
        return POWER_ON;
    }
    if (cutDone)
        return POWER_OFF;

    cutDone = true;
    return POWER_CUT;
}

/*
 * Bits a write stopped half way did not reach, the same at every run.
 */
static uint8_t noiseByte(const uint32_t offset)
{
    return (uint8_t)((offset * 2654435761U) >> 24);
}

/*
 * NOR flash: a write ANDs the data into what is there, an erase sets the
 * unit to 0xFF.
 */
static int flash_api_write(const struct nvmDevice *dev, uint32_t offset,
                           const void *data, size_t len)
{
    struct nvmFileDevice *pDev = (struct nvmFileDevice *)(dev);
    const uint8_t *src = data;
    uint8_t buf[256];

    if (pDev->fd < 0)
        return -EBADF;

    const enum powerState power = powerState();
    if ((power == POWER_OFF)
        || ((power == POWER_CUT) && (cutKind == POSIX_CUT_NONE)))
        return -EIO;
    if ((power == POWER_CUT) && (cutKind == POSIX_CUT_HALF))
        len /= 2;
    const bool noise = (power == POWER_CUT) && (cutKind == POSIX_CUT_NOISE);

    while (len > 0) {
        size_t n = (len > sizeof(buf)) ? sizeof(buf) : len;

        if (pread(pDev->fd, buf, n, offset) != (ssize_t)n)
            return -EIO;

        for (size_t i = 0; i < n; i++)
            buf[i] &= noise ? (src[i] | noiseByte(offset + i)) : src[i];

        if (pwrite(pDev->fd, buf, n, offset) != (ssize_t)n)
            return -EIO;

        offset += n;
        src += n;
        len -= n;
    }

    return (power == POWER_CUT) ? -EIO : 0;
}

static int flash_api_erase(const struct nvmDevice *dev, uint32_t offset,
                           size_t size)
{
    struct nvmFileDevice *pDev = (struct nvmFileDevice *)(dev);
    uint8_t erased[POSIX_FLASH_ERASE_SIZE];

    if (pDev->fd < 0)
        return -EBADF;

    const enum powerState power = powerState();
    if ((power == POWER_OFF)
        || ((power == POWER_CUT) && (cutKind <= POSIX_CUT_NONE)))
        return -EIO;

    memset(erased, 0xFF, sizeof(erased));
    if ((power == POWER_CUT) && (cutKind == POSIX_CUT_NOISE)) {
        pwrite(pDev->fd, erased, sizeof(erased) / 2, offset);
        return -EIO;
    }

    for (size_t done = 0; done < size; done += sizeof(erased)) {
        ssize_t ret = pwrite(pDev->fd, erased, sizeof(erased), offset + done);
        if (ret != (ssize_t)sizeof(erased))
            return -EIO;
    }

    return (power == POWER_CUT) ? -EIO : 0;
}

const struct nvmOps posix_file_ops = {
    .read = nvm_api_read,
    .write = nvm_api_write,
    .erase = NULL,
    .sync = NULL,
};

const struct nvmInfo posix_file_info = {
    .write_size = 1,
    .erase_size = 1,
    .erase_cycles = INT_MAX,
    .device_info = NVM_FILE | NVM_WRITE,
};

const struct nvmOps posix_flash_ops = {
    .read = nvm_api_read,
    .write = flash_api_write,
    .erase = flash_api_erase,
    .sync = NULL,
};

const struct nvmInfo posix_flash_info = {
    .write_size = 1,
    .erase_size = POSIX_FLASH_ERASE_SIZE,
    .erase_cycles = 100000,
    .device_info = NVM_FLASH | NVM_WRITE | NVM_ERASE,
};
