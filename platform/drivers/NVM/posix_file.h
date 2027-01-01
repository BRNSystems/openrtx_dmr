/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef POSIX_FILE_H
#define POSIX_FILE_H

#include "interfaces/nvmem.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Device driver for file-based nonvolatile memory storage. The driver
 * implementation is based on the POSIX syscalls for file management.
 */

/**
 * Driver configuration data structure.
 */
struct nvmFileDevice {
    const void *priv;           ///< Device driver private data
    const struct nvmOps *ops;   ///< Device operations
    const struct nvmInfo *info; ///< Device info
    int fd;                     ///< File descriptor
};

/**
 * Driver API functions and info.
 */
extern const struct nvmOps posix_file_ops;
extern const struct nvmInfo posix_file_info;

/**
 * Instantiate a POSIX file storage NVM device.
 *
 * @param name: device name.
 */
#define POSIX_FILE_DEVICE_DEFINE(name)   \
    static struct nvmFileDevice name = { \
        .ops = &posix_file_ops,          \
        .info = &posix_file_info,        \
        .fd = -1,                        \
    };

/**
 * A file behaving as NOR flash: erased in POSIX_FLASH_ERASE_SIZE units to
 * 0xFF, and a write can only clear bits, as on a W25Q. For the flash file
 * system of the emulator and the unit tests.
 */
extern const struct nvmOps posix_flash_ops;
extern const struct nvmInfo posix_flash_info;

#define POSIX_FLASH_ERASE_SIZE 4096 ///< Erase unit, as a W25Q sector.

/**
 * Instantiate a POSIX file storage NVM device behaving as NOR flash.
 *
 * @param name: device name.
 */
#define POSIX_FLASH_DEVICE_DEFINE(name)  \
    static struct nvmFileDevice name = { \
        .ops = &posix_flash_ops,         \
        .info = &posix_flash_info,       \
        .fd = -1,                        \
    };

/**
 * What the write or erase stopped by a power cut leaves in the flash.
 */
enum posixFlashCut {
    POSIX_CUT_HALF = 0, ///< Half of a write; an erase changes nothing.
    POSIX_CUT_NONE,     ///< Nothing of it.
    POSIX_CUT_ALL,      ///< All of it, but nobody was told.
    POSIX_CUT_NOISE,    ///< Some of the bits, half of an erase.
    POSIX_CUT_KINDS,    ///< Number of kinds.
};

/**
 * Choose what later power cuts leave; POSIX_CUT_HALF at the start.
 *
 * @param kind: enum posixFlashCut.
 */
void posixFlash_cutKind(const enum posixFlashCut kind);

/**
 * Power cut of the NOR flash devices, for the unit tests: after ops more
 * writes and erases, the next one fails with -EIO, leaving what
 * posixFlash_cutKind() chose, and so does every one after it, changing
 * nothing, until the next call. Reads keep working.
 *
 * @param ops: operations that still complete, or a negative value for no
 * cut (the default).
 */
void posixFlash_cutAfter(const long ops);

/**
 * @return true if the power cut set by posixFlash_cutAfter() happened.
 */
bool posixFlash_cutHappened(void);

/**
 * Initialize a POSIX file driver instance. A flash device's file is
 * extended with erased bytes (0xFF), any other with zeroes.
 * This function allows also to override the path of the file used for data
 * storage, where necessary.
 *
 * @param dev: pointer to device descriptor.
 * @param fileName: full path of the file used for data storage.
 * @param size: file size.
 * @return a negative value on error, 1 if a new file has been created and 0
 * if an already existing file has been used.
 */
int posixFile_init(struct nvmFileDevice *dev, const char *fileName,
                   const size_t size);

/**
 * Shut down a POSIX file driver instance.
 *
 * @param dev: pointer to device descriptor.
 * @param maxSize: maximum size for the storage file, in bytes.
 * @return zero on success, a negative error code otherwise.
 */
int posixFile_terminate(struct nvmFileDevice *dev);

#ifdef __cplusplus
}
#endif

#endif /* POSIX_FILE_H */
