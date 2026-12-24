/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef EEEP_H
#define EEEP_H

#include "interfaces/nvmem.h"

/**
 * Driver for Emulated EEPROM, providing a means to store recurrent data without
 * stressing too much the same sector of a NOR or NAND flash memory.
 */

/**
 * Device driver and information block for EEEPROM memory.
 */
extern const struct nvmOps  eeep_ops;
extern const struct nvmInfo eeep_info;

/**
 * Largest payload of one record, in bytes. The record size field is one byte
 * and 0xFF is reserved for a header that was never written.
 */
#define EEEP_RECORD_MAX     (254)

/**
 * Most distinct virtual addresses a partition holds: a page swap copies at most
 * this many live records.
 */
#define EEEP_MAX_ENTRIES    (8)

/**
 * Number of records, and so of virtual addresses, taken by an object of the
 * given size stored with eeep_writeObject(): one header plus the data records.
 *
 * @param len: object size, in bytes.
 */
#define EEEP_OBJECT_RECORDS(len) (1 + (((len) + EEEP_RECORD_MAX - 1) \
                                       / EEEP_RECORD_MAX))

/**
 * Driver private data.
 */
struct eeepData
{
    const struct nvmDevice    *nvm;         ///< Underlying NVM device
    const struct nvmPartition *part;        ///< Memory partition used for EEPROM emulation
    uint32_t                  readAddr;     ///< Physical start address for EEEPROM reads
    uint32_t                  writeAddr;    ///< Physical start address for EEEPROM writes
};

/**
 * Instantiate a EEEPROM NVM device.
 *
 * @param name: device name.
 * @param path: full path of the file used for data storage.
 * @param size: size of the storage file, in bytes.
 */
#define EEEP_DEVICE_DEFINE(name)        \
static struct eeepData eeepData_##name; \
struct nvmDevice name =                 \
{                                       \
    .priv = &eeepData_##name,           \
    .ops  = &eeep_ops,                  \
    .info = &eeep_info,                 \
};

/**
 * Initialize an EEEP driver instance.
 *
 * @param dev: pointer to device descriptor.
 * @param nvm: index of the underlying NVM device used for data storage.
 * @param part: NVM partition used for data storage.
 * @return zero on success, a negative error code otherwise.
 */
int eeep_init(const struct nvmDevice *dev, const uint32_t nvm,
              const uint32_t part);

/**
 * Store an object of any size, split across EEEP_OBJECT_RECORDS(len) records
 * at consecutive virtual addresses: a header with the size and a CRC of the
 * whole object at virtAddr, then the data in records of EEEP_RECORD_MAX bytes
 * from virtAddr + 1. The header is written last, so an interrupted write is
 * caught by eeep_readObject() as a CRC mismatch.
 *
 * @param dev: pointer to the EEEP device descriptor.
 * @param virtAddr: virtual address of the object header.
 * @param data: object to store.
 * @param len: object size, in bytes, at most UINT16_MAX.
 * @return zero on success, a negative error code otherwise.
 */
int eeep_writeObject(const struct nvmDevice *dev, const uint16_t virtAddr,
                     const void *data, const size_t len);

/**
 * Load an object stored with eeep_writeObject(). The object is valid only if
 * the stored size equals len and the CRC matches; on failure the content of
 * data is undefined.
 *
 * @param dev: pointer to the EEEP device descriptor.
 * @param virtAddr: virtual address of the object header.
 * @param data: buffer for the object.
 * @param len: expected object size, in bytes.
 * @return zero on success, -ENOENT if a record is missing, -EBADMSG if the
 * size or the CRC do not match, another negative error code otherwise.
 */
int eeep_readObject(const struct nvmDevice *dev, const uint16_t virtAddr,
                    void *data, const size_t len);

/**
 * Shut down an EEEP driver instance.
 *
 * @param dev: pointer to device descriptor.
 * @return zero on success, a negative error code otherwise.
 */
int eeep_terminate(const struct nvmDevice *dev);

#endif /* EEEP_H */
