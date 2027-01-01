/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FS_H
#define FS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Flash file system: littlefs over the whole NVM area CONFIG_FLASH_FS_AREA
 * (interfaces/nvmem.h), see docs/specs/flash-files.md.
 *
 * Functions return 0, or a byte count, on success and a negative errno value
 * on failure: -ENODEV while no volume is mounted, -EIO for a device error or
 * a corrupt volume. One mutex serialises every call, so any thread may use
 * them, but a call may wait for the flash: never call them from the rtx
 * thread.
 *
 * Memory: nothing until fs_mount(), which allocates the volume's buffers;
 * fs_unmount() frees them. Each open file or directory is one more
 * allocation, freed when it is closed.
 */

#define FS_NAME_MAX 63  ///< Bytes of a file name, without the NUL.
#define FS_PATH_MAX 127 ///< Bytes of a path, without the NUL.

/**
 * Flags of fs_open(), OR-ed together.
 */
enum fsOpenFlag {
    FS_O_READ = 0x01,   ///< Open for reading.
    FS_O_WRITE = 0x02,  ///< Open for writing.
    FS_O_CREATE = 0x04, ///< Create the file if it does not exist.
    FS_O_EXCL = 0x08,   ///< With FS_O_CREATE, fail if it exists.
    FS_O_TRUNC = 0x10,  ///< Truncate the file to zero bytes.
    FS_O_APPEND = 0x20, ///< Every write goes to the end of the file.
};

/**
 * Types of directory entries.
 */
enum fsType {
    FS_TYPE_FILE = 1, ///< Regular file.
    FS_TYPE_DIR = 2,  ///< Directory.
};

/**
 * A directory entry.
 */
struct fsInfo {
    uint32_t size;              ///< Bytes of a file, 0 for a directory.
    uint8_t type;               ///< enum fsType.
    char name[FS_NAME_MAX + 1]; ///< Name, NUL terminated.
};

/**
 * Space of the volume.
 */
struct fsUsage {
    uint32_t blockSize;  ///< Bytes of a block, the erase unit.
    uint32_t blockCount; ///< Blocks of the volume.
    uint32_t blocksUsed; ///< Blocks in use.
};

struct fsFile;
struct fsDir;

/**
 * Mount the volume. A blank or corrupt volume is never formatted here.
 *
 * @return 0 on success, -ENODEV if the area holds no valid volume, -EBUSY if
 * already mounted, -ENOMEM, -EINVAL if the area does not suit a volume.
 */
int fs_mount(void);

/**
 * Unmount the volume and free its buffers.
 *
 * @return 0 on success, -ENODEV if not mounted, -EBUSY while files or
 * directories are open.
 */
int fs_unmount(void);

/**
 * Erase the volume's contents: write a new, empty volume over the whole area
 * and mount it. Only on an explicit request of the user.
 *
 * @return 0 on success, -EBUSY while files or directories are open, or the
 * errors of fs_mount().
 */
int fs_format(void);

/**
 * @return true while a volume is mounted.
 */
bool fs_isMounted(void);

/**
 * A counter for the users that keep a copy of a file in RAM: it changes at
 * every mount, unmount, format, remove and rename, whether it succeeded or
 * not, so a copy taken under an older value may be stale. Writes into an
 * open file do not change it: a file replaced through a rename does.
 *
 * @return the current value.
 */
uint32_t fs_generation(void);

/**
 * Open a file.
 *
 * @param file: set to the open file.
 * @param path: absolute path.
 * @param flags: enum fsOpenFlag values.
 * @return 0 on success, a negative errno value otherwise.
 */
int fs_open(struct fsFile **file, const char *path, const uint8_t flags);

/**
 * Close a file, committing what was written, and free it.
 *
 * @param file: open file.
 * @return 0 on success, a negative errno value otherwise; the file is freed
 * in any case.
 */
int fs_close(struct fsFile *file);

/**
 * Close a file without storing what was written since it was opened or last
 * closed: the volume keeps the file as it was then. Writes nothing to the
 * flash.
 *
 * @param file: open file, freed.
 */
void fs_discard(struct fsFile *file);

/**
 * Read from the current position.
 *
 * @param file: open file.
 * @param buf: destination.
 * @param len: bytes to read.
 * @return bytes read, 0 at the end of the file, or a negative errno value.
 */
int fs_read(struct fsFile *file, void *buf, const size_t len);

/**
 * Write at the current position, or at the end with FS_O_APPEND.
 *
 * @param file: file open with FS_O_WRITE (littlefs asserts it).
 * @param buf: data.
 * @param len: bytes to write.
 * @return bytes written, or a negative errno value.
 */
int fs_write(struct fsFile *file, const void *buf, const size_t len);

/**
 * Move the current position.
 *
 * @param file: open file.
 * @param offset: position from the start of the file.
 * @return 0 on success, a negative errno value otherwise.
 */
int fs_seek(struct fsFile *file, const uint32_t offset);

/**
 * @param file: open file.
 * @return bytes in the file, or a negative errno value.
 */
int fs_size(struct fsFile *file);

/**
 * Cut the file to size bytes, or extend it with zeros. The position does
 * not move.
 *
 * @param file: file open with FS_O_WRITE.
 * @param size: new size in bytes.
 * @return 0 on success, a negative errno value otherwise.
 */
int fs_truncate(struct fsFile *file, const uint32_t size);

/**
 * Put what was written so far on the flash: a power cut leaves the file as it
 * is now. Costs a copy of its last block, so not after every write.
 *
 * @param file: open file.
 * @return 0, or a negative errno value.
 */
int fs_sync(struct fsFile *file);

/**
 * Remove a file or an empty directory.
 *
 * @param path: absolute path.
 * @return 0 on success, a negative errno value otherwise (-ENOTEMPTY).
 */
int fs_remove(const char *path);

/**
 * Rename a file or directory; an existing file at newPath is replaced.
 *
 * @param oldPath: absolute path.
 * @param newPath: absolute path.
 * @return 0 on success, a negative errno value otherwise.
 */
int fs_rename(const char *oldPath, const char *newPath);

/**
 * Create a directory.
 *
 * @param path: absolute path.
 * @return 0 on success, a negative errno value otherwise (-EEXIST).
 */
int fs_mkdir(const char *path);

/**
 * Type and size of a file or directory.
 *
 * @param path: absolute path.
 * @param info: filled on success.
 * @return 0 on success, a negative errno value otherwise (-ENOENT).
 */
int fs_stat(const char *path, struct fsInfo *info);

/**
 * Open a directory, to list it.
 *
 * @param dir: set to the open directory.
 * @param path: absolute path.
 * @return 0 on success, a negative errno value otherwise.
 */
int fs_dirOpen(struct fsDir **dir, const char *path);

/**
 * Read the next entry of a directory, skipping "." and "..".
 *
 * @param dir: open directory.
 * @param info: filled with the entry.
 * @return 1 if an entry was read, 0 at the end, or a negative errno value.
 */
int fs_dirRead(struct fsDir *dir, struct fsInfo *info);

/**
 * Close a directory and free it.
 *
 * @param dir: open directory.
 * @return 0 on success, a negative errno value otherwise.
 */
int fs_dirClose(struct fsDir *dir);

/**
 * Space of the volume.
 *
 * @param usage: filled on success.
 * @return 0 on success, a negative errno value otherwise.
 */
int fs_usage(struct fsUsage *usage);

#ifdef __cplusplus
}
#endif

#endif // FS_H
