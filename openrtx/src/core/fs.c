/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/fs.h"
#include "core/nvmem_access.h"
#include "interfaces/nvmem.h"
#include "hwconfig.h"
#include <errno.h>
#include <lfs.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#if LFS_NAME_MAX != FS_NAME_MAX
#error littlefs must be built with LFS_NAME_MAX equal to FS_NAME_MAX
#endif

/*
 * Geometry: read and program in 16-byte units, cache one W25Q page, scan
 * 1024 blocks per lookahead pass, move metadata after 500 erases. Each
 * pass walks the whole volume: with 128 blocks, a 45 KB test file on
 * a fragmented 16 MB volume took up to 14500 reads, with 1024 up to 2700
 * (docs/progress/rate16k-stall.md).
 */
#define IO_SIZE 16
#define CACHE_SIZE 256
#define LOOKAHEAD_SIZE 128
#define BLOCK_CYCLES 500

/**
 * A mounted volume, with its buffers, in one allocation.
 */
struct fsVolume {
    lfs_t lfs;             ///< littlefs state.
    struct lfs_config cfg; ///< Block device and geometry.
    uint8_t buffers[];     ///< Read cache, program cache, lookahead.
};

struct fsFile {
    lfs_file_t file;            ///< littlefs file.
    struct lfs_file_config cfg; ///< Points to cache.
    uint8_t cache[CACHE_SIZE];  ///< The file's cache.
};

struct fsDir {
    lfs_dir_t dir; ///< littlefs directory.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct fsVolume *volume;
static size_t openCount;    ///< Open files and directories.
static uint32_t generation; ///< Counts the changes of fs_generation().

/*
 * After a program that failed littlefs keeps the page in its program cache,
 * and asserts when the next one goes elsewhere: a reset of the radio. What was
 * in it is lost anyway.
 */
static void dropProgramCache(void)
{
    if (volume != NULL)
        volume->lfs.pcache.block = (lfs_block_t)-1; // LFS_BLOCK_NULL of lfs.c
}

/*
 * The errno value of the result of a call to littlefs, under the mutex.
 */
static int errnoOf(const int err)
{
    if (err >= 0)
        return err;

    if (err == LFS_ERR_IO)
        dropProgramCache();

    switch (err) {
        case LFS_ERR_NOENT:
            return -ENOENT;
        case LFS_ERR_EXIST:
            return -EEXIST;
        case LFS_ERR_NOTDIR:
            return -ENOTDIR;
        case LFS_ERR_ISDIR:
            return -EISDIR;
        case LFS_ERR_NOTEMPTY:
            return -ENOTEMPTY;
        case LFS_ERR_BADF:
            return -EBADF;
        case LFS_ERR_FBIG:
            return -EFBIG;
        case LFS_ERR_INVAL:
            return -EINVAL;
        case LFS_ERR_NOSPC:
            return -ENOSPC;
        case LFS_ERR_NOMEM:
            return -ENOMEM;
        case LFS_ERR_NAMETOOLONG:
            return -ENAMETOOLONG;
        default:
            return -EIO;
    }
}

/*
 * Block device: the NVM area, block n at n times the erase unit. The NVM
 * layer returns negative errno values, which littlefs passes up as they are:
 * report them all as an I/O error.
 */
static int bdRead(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                  void *buffer, lfs_size_t size)
{
    uint32_t addr = (block * c->block_size) + off;

    if (nvm_read(CONFIG_FLASH_FS_AREA, 0, addr, buffer, size) < 0)
        return LFS_ERR_IO;

    return 0;
}

static int bdProg(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                  const void *buffer, lfs_size_t size)
{
    uint32_t addr = (block * c->block_size) + off;

    if (nvm_write(CONFIG_FLASH_FS_AREA, 0, addr, buffer, size) < 0)
        return LFS_ERR_IO;

    return 0;
}

static int bdErase(const struct lfs_config *c, lfs_block_t block)
{
    uint32_t addr = block * c->block_size;

    if (nvm_erase(CONFIG_FLASH_FS_AREA, 0, addr, c->block_size) < 0)
        return LFS_ERR_IO;

    return 0;
}

static int bdSync(const struct lfs_config *c)
{
    (void)c;

    return 0;
}

/*
 * Allocate the volume and describe the area to littlefs.
 */
static int volumeAlloc(void)
{
    const struct nvmDescriptor *desc = nvm_getDesc(CONFIG_FLASH_FS_AREA);
    if (desc == NULL)
        return -EINVAL;

    size_t blockSize = desc->dev->info->erase_size;
    if ((blockSize < CACHE_SIZE) || ((blockSize % CACHE_SIZE) != 0)
        || ((desc->size / blockSize) < 2))
        return -EINVAL;

    volume = malloc(sizeof(*volume) + (2 * CACHE_SIZE) + LOOKAHEAD_SIZE);
    if (volume == NULL)
        return -ENOMEM;

    memset(&volume->cfg, 0, sizeof(volume->cfg));
    volume->cfg.read = bdRead;
    volume->cfg.prog = bdProg;
    volume->cfg.erase = bdErase;
    volume->cfg.sync = bdSync;
    volume->cfg.read_size = IO_SIZE;
    volume->cfg.prog_size = IO_SIZE;
    volume->cfg.block_size = blockSize;
    volume->cfg.block_count = desc->size / blockSize;
    volume->cfg.block_cycles = BLOCK_CYCLES;
    volume->cfg.cache_size = CACHE_SIZE;
    volume->cfg.lookahead_size = LOOKAHEAD_SIZE;
    volume->cfg.read_buffer = volume->buffers;
    volume->cfg.prog_buffer = volume->buffers + CACHE_SIZE;
    volume->cfg.lookahead_buffer = volume->buffers + (2 * CACHE_SIZE);

    return 0;
}

static void volumeFree(void)
{
    free(volume);
    volume = NULL;
}

/*
 * A rename to another directory takes littlefs two commits. After a power
 * cut between them it hides the entry next to the old name, a directory
 * and all it holds too, until something is written: finished here, before
 * the settings are looked for (docs/specs/power-cut.md).
 */
int fs_mount(void)
{
    int ret;

    pthread_mutex_lock(&mutex);

    if (volume != NULL) {
        ret = -EBUSY;
        goto out;
    }

    ret = volumeAlloc();
    if (ret < 0)
        goto out;

    ret = lfs_mount(&volume->lfs, &volume->cfg);
    if (ret < 0) {
        ret = (ret == LFS_ERR_CORRUPT) ? -ENODEV : errnoOf(ret);
        volumeFree();
    } else if (lfs_fs_mkconsistent(&volume->lfs) < 0) {
        // What it would have finished is finished by the next write
        dropProgramCache();
    }

    generation++;

out:
    pthread_mutex_unlock(&mutex);
    return ret;
}

int fs_unmount(void)
{
    int ret = 0;

    pthread_mutex_lock(&mutex);

    if (volume == NULL)
        ret = -ENODEV;
    else if (openCount > 0)
        ret = -EBUSY;

    if (ret == 0) {
        ret = errnoOf(lfs_unmount(&volume->lfs));
        volumeFree();
        generation++;
    }

    pthread_mutex_unlock(&mutex);
    return ret;
}

int fs_format(void)
{
    int ret = 0;

    pthread_mutex_lock(&mutex);

    if (openCount > 0) {
        ret = -EBUSY;
        goto out;
    }

    if (volume != NULL)
        lfs_unmount(&volume->lfs);
    else
        ret = volumeAlloc();

    if (ret < 0)
        goto out;

    ret = lfs_format(&volume->lfs, &volume->cfg);
    if (ret == 0)
        ret = lfs_mount(&volume->lfs, &volume->cfg);

    generation++;

    if (ret < 0) {
        ret = errnoOf(ret);
        volumeFree();
    }

out:
    pthread_mutex_unlock(&mutex);
    return ret;
}

uint32_t fs_generation(void)
{
    pthread_mutex_lock(&mutex);
    uint32_t ret = generation;
    pthread_mutex_unlock(&mutex);

    return ret;
}

bool fs_isMounted(void)
{
    pthread_mutex_lock(&mutex);
    bool mounted = (volume != NULL);
    pthread_mutex_unlock(&mutex);

    return mounted;
}

static int lfsFlags(const uint8_t flags)
{
    int lfs = 0;

    if (flags & FS_O_READ)
        lfs |= LFS_O_RDONLY;
    if (flags & FS_O_WRITE)
        lfs |= LFS_O_WRONLY;
    if (flags & FS_O_CREATE)
        lfs |= LFS_O_CREAT;
    if (flags & FS_O_EXCL)
        lfs |= LFS_O_EXCL;
    if (flags & FS_O_TRUNC)
        lfs |= LFS_O_TRUNC;
    if (flags & FS_O_APPEND)
        lfs |= LFS_O_APPEND;

    return lfs;
}

int fs_open(struct fsFile **file, const char *path, const uint8_t flags)
{
    struct fsFile *f = malloc(sizeof(*f));
    if (f == NULL)
        return -ENOMEM;

    memset(&f->cfg, 0, sizeof(f->cfg));
    f->cfg.buffer = f->cache;

    pthread_mutex_lock(&mutex);

    int ret = -ENODEV;
    if (volume != NULL) {
        ret = errnoOf(lfs_file_opencfg(&volume->lfs, &f->file, path,
                                       lfsFlags(flags), &f->cfg));
    }

    if (ret == 0)
        openCount++;

    pthread_mutex_unlock(&mutex);

    if (ret < 0) {
        free(f);
        f = NULL;
    }

    *file = f;
    return ret;
}

/*
 * Files and directories keep the volume mounted while they are open (see
 * fs_unmount()), so the calls below need not check it.
 */
int fs_close(struct fsFile *file)
{
    pthread_mutex_lock(&mutex);
    int ret = errnoOf(lfs_file_close(&volume->lfs, &file->file));
    openCount--;
    pthread_mutex_unlock(&mutex);

    free(file);
    return ret;
}

void fs_discard(struct fsFile *file)
{
    pthread_mutex_lock(&mutex);
    // As after a failed write: littlefs drops such a file as it closes it
    file->file.flags |= LFS_F_ERRED;
    lfs_file_close(&volume->lfs, &file->file);
    openCount--;
    pthread_mutex_unlock(&mutex);

    free(file);
}

int fs_read(struct fsFile *file, void *buf, const size_t len)
{
    pthread_mutex_lock(&mutex);
    int ret = errnoOf(lfs_file_read(&volume->lfs, &file->file, buf, len));
    pthread_mutex_unlock(&mutex);

    return ret;
}

int fs_write(struct fsFile *file, const void *buf, const size_t len)
{
    pthread_mutex_lock(&mutex);
    int ret = errnoOf(lfs_file_write(&volume->lfs, &file->file, buf, len));
    pthread_mutex_unlock(&mutex);

    return ret;
}

int fs_seek(struct fsFile *file, const uint32_t offset)
{
    pthread_mutex_lock(&mutex);
    int ret =
        errnoOf(lfs_file_seek(&volume->lfs, &file->file, offset, LFS_SEEK_SET));
    pthread_mutex_unlock(&mutex);

    return (ret < 0) ? ret : 0;
}

int fs_size(struct fsFile *file)
{
    pthread_mutex_lock(&mutex);
    int ret = errnoOf(lfs_file_size(&volume->lfs, &file->file));
    pthread_mutex_unlock(&mutex);

    return ret;
}

int fs_truncate(struct fsFile *file, const uint32_t size)
{
    pthread_mutex_lock(&mutex);
    int ret = errnoOf(lfs_file_truncate(&volume->lfs, &file->file, size));
    pthread_mutex_unlock(&mutex);

    return ret;
}

int fs_sync(struct fsFile *file)
{
    pthread_mutex_lock(&mutex);
    int ret = errnoOf(lfs_file_sync(&volume->lfs, &file->file));
    pthread_mutex_unlock(&mutex);

    return ret;
}

int fs_remove(const char *path)
{
    pthread_mutex_lock(&mutex);

    int ret = -ENODEV;
    if (volume != NULL)
        ret = errnoOf(lfs_remove(&volume->lfs, path));

    generation++;

    pthread_mutex_unlock(&mutex);
    return ret;
}

int fs_rename(const char *oldPath, const char *newPath)
{
    pthread_mutex_lock(&mutex);

    int ret = -ENODEV;
    if (volume != NULL)
        ret = errnoOf(lfs_rename(&volume->lfs, oldPath, newPath));

    generation++;

    pthread_mutex_unlock(&mutex);
    return ret;
}

int fs_mkdir(const char *path)
{
    pthread_mutex_lock(&mutex);

    int ret = -ENODEV;
    if (volume != NULL)
        ret = errnoOf(lfs_mkdir(&volume->lfs, path));

    pthread_mutex_unlock(&mutex);
    return ret;
}

static void infoOf(const struct lfs_info *li, struct fsInfo *info)
{
    bool dir = (li->type == LFS_TYPE_DIR);

    info->type = dir ? FS_TYPE_DIR : FS_TYPE_FILE;
    info->size = dir ? 0 : li->size;
    memcpy(info->name, li->name, sizeof(info->name));
}

int fs_stat(const char *path, struct fsInfo *info)
{
    struct lfs_info li;

    pthread_mutex_lock(&mutex);

    int ret = -ENODEV;
    if (volume != NULL)
        ret = errnoOf(lfs_stat(&volume->lfs, path, &li));

    pthread_mutex_unlock(&mutex);

    if (ret == 0)
        infoOf(&li, info);

    return ret;
}

int fs_dirOpen(struct fsDir **dir, const char *path)
{
    struct fsDir *d = malloc(sizeof(*d));
    if (d == NULL)
        return -ENOMEM;

    pthread_mutex_lock(&mutex);

    int ret = -ENODEV;
    if (volume != NULL)
        ret = errnoOf(lfs_dir_open(&volume->lfs, &d->dir, path));

    if (ret == 0)
        openCount++;

    pthread_mutex_unlock(&mutex);

    if (ret < 0) {
        free(d);
        d = NULL;
    }

    *dir = d;
    return ret;
}

int fs_dirRead(struct fsDir *dir, struct fsInfo *info)
{
    struct lfs_info li;
    int ret;

    pthread_mutex_lock(&mutex);

    do {
        ret = errnoOf(lfs_dir_read(&volume->lfs, &dir->dir, &li));
    } while ((ret > 0)
             && ((strcmp(li.name, ".") == 0) || (strcmp(li.name, "..") == 0)));

    pthread_mutex_unlock(&mutex);

    if (ret > 0) {
        infoOf(&li, info);
        ret = 1;
    }

    return ret;
}

int fs_dirClose(struct fsDir *dir)
{
    pthread_mutex_lock(&mutex);
    int ret = errnoOf(lfs_dir_close(&volume->lfs, &dir->dir));
    openCount--;
    pthread_mutex_unlock(&mutex);

    free(dir);
    return ret;
}

int fs_usage(struct fsUsage *usage)
{
    pthread_mutex_lock(&mutex);

    int ret = -ENODEV;
    if (volume != NULL) {
        ret = errnoOf(lfs_fs_size(&volume->lfs));
        if (ret >= 0) {
            usage->blockSize = volume->cfg.block_size;
            usage->blockCount = volume->cfg.block_count;
            usage->blocksUsed = ret;
            ret = 0;
        }
    }

    pthread_mutex_unlock(&mutex);
    return ret;
}
