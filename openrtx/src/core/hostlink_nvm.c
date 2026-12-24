/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_nvm.h"
#include "hwconfig.h"
#ifdef CONFIG_FLASH_FS
#include "core/fs.h"
#endif
#include "core/hostlink.h"
#include "core/nvmem_access.h"
#include "core/utils.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <string.h>

#define AREA_ARG_BYTES 5 ///< Area (1), offset (4).
#define INFO_BYTES 9     ///< Size (4), erase unit (4), flags (1).
#define NAME_MAX_BYTES (HOSTLINK_NVM_READ_MAX - INFO_BYTES)

static int cmdInfo(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
    if (len != 1)
        return -EINVAL;

    const struct nvmDescriptor *desc = nvm_getDesc(arg[0]);
    if (desc == NULL)
        return -ENOENT;

    const struct nvmInfo *info = desc->dev->info;
    uint8_t flags = 0;
    if (desc->dev->ops->write != NULL)
        flags |= HOSTLINK_NVM_WRITE;
    if (desc->dev->ops->erase != NULL)
        flags |= HOSTLINK_NVM_ERASE;

    size_t nameLen = strnlen(desc->name, NAME_MAX_BYTES);

    putLe32(resp, desc->size);
    putLe32(resp + 4, info->erase_size);
    resp[8] = flags;
    memcpy(resp + INFO_BYTES, desc->name, nameLen);
    *respLen = INFO_BYTES + nameLen;

    return 0;
}

static int cmdRead(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
    if (len != (AREA_ARG_BYTES + 2))
        return -EINVAL;

    size_t count = getLe16(arg + AREA_ARG_BYTES);
    if ((count == 0) || (count > HOSTLINK_NVM_READ_MAX))
        return -EINVAL;

    int ret = nvm_read(arg[0], 0, getLe32(arg + 1), resp, count);
    if (ret == 0)
        *respLen = count;

    return ret;
}

/*
 * Erase and write: the NVM layer refuses areas without those operations
 * (core/nvmem_device.h), the PC must not change the flash while the radio
 * transmits, nor the area under a mounted file system (FS_UNMOUNT first).
 */
static int changeAllowed(const uint8_t area)
{
    if (rtx_getCurrentStatus().opStatus == TX)
        return -EBUSY;

#ifdef CONFIG_FLASH_FS
    if ((area == CONFIG_FLASH_FS_AREA) && fs_isMounted())
        return -EBUSY;
#else
    (void)area;
#endif

    return 0;
}

static int cmdErase(const uint8_t *arg, const size_t len)
{
    if (len != AREA_ARG_BYTES)
        return -EINVAL;

    const struct nvmDescriptor *desc = nvm_getDesc(arg[0]);
    if (desc == NULL)
        return -ENOENT;

    int ret = changeAllowed(arg[0]);
    if (ret < 0)
        return ret;

    return nvm_erase(arg[0], 0, getLe32(arg + 1), desc->dev->info->erase_size);
}

static int cmdWrite(const uint8_t *arg, const size_t len)
{
    if ((len <= AREA_ARG_BYTES)
        || (len > (AREA_ARG_BYTES + HOSTLINK_NVM_WRITE_MAX)))
        return -EINVAL;

    if (nvm_getDesc(arg[0]) == NULL)
        return -ENOENT;

    int ret = changeAllowed(arg[0]);
    if (ret < 0)
        return ret;

    return nvm_write(arg[0], 0, getLe32(arg + 1), arg + AREA_ARG_BYTES,
                     len - AREA_ARG_BYTES);
}

int hostlink_nvmCommand(const uint8_t cmd, const uint8_t *arg, const size_t len,
                        uint8_t *resp, size_t *respLen)
{
    *respLen = 0;

    switch (cmd) {
        case HOSTLINK_CMD_NVM_INFO:
            return cmdInfo(arg, len, resp, respLen);
        case HOSTLINK_CMD_NVM_READ:
            return cmdRead(arg, len, resp, respLen);
        case HOSTLINK_CMD_NVM_ERASE:
            return cmdErase(arg, len);
        case HOSTLINK_CMD_NVM_WRITE:
            return cmdWrite(arg, len);
        default:
            return -ENOTSUP;
    }
}
