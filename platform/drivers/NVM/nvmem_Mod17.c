/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/nvmem.h"
#include "calibration/calibInfo_Mod17.h"
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include "core/crc.h"
#include "core/utils.h"
#include "drivers/NVM/block_flags.h"
#include "core/cps.h"
#include "core/dcs.h"
#include "flash.h"

/*
 * Data structures defining the memory layout used for saving and restore
 * of user settings and VFO configuration.
 */
typedef struct
{
    uint16_t     crc;
    settings_t   settings;
    mod17Calib_t calibration;
}
__attribute__((packed)) dataBlock_t;

#define FLAG_WORDS 32

/*
 * Not packed: its members are all 32-bit words, so the layout is the same,
 * and the flags can be passed by pointer without an unaligned access.
 */
typedef struct
{
    uint32_t    magic;
    uint32_t    flags[FLAG_WORDS];
    dataBlock_t data[];
}
memory_t;

// Blocks start right after the flags, as when memory_t was packed
BUILD_ASSERT(offsetof(memory_t, data) == ((1 + FLAG_WORDS) * sizeof(uint32_t)),
             settingsLayoutUnchanged);

/*
 * Settings live in sector 11 of the STM32F405 flash, 128 kB at 0x080E0000
 * (RM0090, table 5). The number of blocks is bounded both by the sector size
 * and by the usage flags, one bit per block, so the wrap point follows the
 * size of the data block.
 */
#define SETTINGS_SECTOR      11
#define SETTINGS_SECTOR_SIZE 0x20000U
#define SECTOR_BLOCKS        ((SETTINGS_SECTOR_SIZE - sizeof(memory_t)) \
                              / sizeof(dataBlock_t))
#define FLAG_BLOCKS          (FLAG_WORDS * BLOCK_FLAGS_PER_WORD)
#define NUM_BLOCKS           ((SECTOR_BLOCKS < FLAG_BLOCKS) ? SECTOR_BLOCKS \
                                                            : FLAG_BLOCKS)

/*
 * Fewer blocks per erase wear the sector out sooner: below this, settings_t
 * has grown too large for the sector and the layout has to change.
 */
#define MIN_BLOCKS           64U

BUILD_ASSERT(NUM_BLOCKS >= MIN_BLOCKS, settingsSectorTooSmall);
BUILD_ASSERT((sizeof(memory_t) + (NUM_BLOCKS * sizeof(dataBlock_t)))
             <= SETTINGS_SECTOR_SIZE, settingsBlocksFitSector);

static const uint32_t MEM_MAGIC   = 0x584E504F;    // "OPNX"
static const uint32_t baseAddress = 0x080E0000;
memory_t *memory = ((memory_t *) baseAddress);

mod17Calib_t mod17CalData;   // Calibration data, to be saved and loaded

const struct nvmTable nvmTab = {
    .areas = NULL,
    .nbAreas = 0,
};

/**
 * \internal
 * Utility function to find the currently active data block inside memory, that
 * is the one containing the last saved settings.
 *
 * @return number of the currently active data block, -ENOENT if the sector
 * holds no valid block, -EBADMSG if the block fails its CRC.
 */
static int findActiveBlock()
{
    // Check for invalid memory data
    if(memory->magic != MEM_MAGIC)
        return -ENOENT;

    size_t used = blockFlags_count(memory->flags, FLAG_WORDS);

    // No block written yet, or more blocks flagged than the sector holds
    if((used == 0) || (used > NUM_BLOCKS))
        return -ENOENT;

    size_t block = used - 1;

    // Check data validity
    const size_t crcLen = sizeof(settings_t) + sizeof(mod17Calib_t);
    uint16_t crc = crc_ccitt(&(memory->data[block].settings), crcLen);
    if(crc != memory->data[block].crc)
        return -EBADMSG;

    return block;
}

/**
 * \internal
 * Erase the settings sector and mark it as initialised.
 *
 * @return 0 on success, -EIO on failure.
 */
static int resetSector()
{
    if(flash_eraseSector(SETTINGS_SECTOR) == false)
        return -EIO;

    flash_write((uint32_t) &(memory->magic), &MEM_MAGIC, sizeof(MEM_MAGIC));
    if(memory->magic != MEM_MAGIC)
        return -EIO;

    return 0;
}

/**
 * \internal
 * Write a data block, mark it as used and check that it reads back as the
 * active one.
 *
 * @param block: index of the block, must be erased.
 * @param data: block content.
 * @return 0 on success, -EIO on failure.
 */
static int writeBlock(const int block, const dataBlock_t *data)
{
    flash_write((uint32_t) &(memory->data[block]), data, sizeof(dataBlock_t));

    uint32_t flag = ~(1U << (block % BLOCK_FLAGS_PER_WORD));
    flash_write((uint32_t) &(memory->flags[block / BLOCK_FLAGS_PER_WORD]),
                &flag, sizeof(uint32_t));

    if((memcmp(&(memory->data[block]), data, sizeof(dataBlock_t)) != 0)
       || (findActiveBlock() != block))
        return -EIO;

    return 0;
}

void nvm_init()
{

}

void nvm_terminate()
{

}

void nvm_readCalibData(void *buf)
{
    (void) buf;
}

void nvm_readHwInfo(hwInfo_t *info)
{
    (void) info;
}

int nvm_readVfoChannelData(channel_t *channel)
{
    // Module 17 has no channels: just load default values for it
    channel->mode         = OPMODE_M17;
    channel->bandwidth    = BW_12_5;
    channel->power        = 1.0;
    channel->rx_frequency = 430000000;
    channel->tx_frequency = 430000000;
    channel->fm.rxToneEn  = 0; //disabled
    channel->fm.rxTone    = 0; //and no ctcss/dcs selected
    channel->fm.txToneEn  = 0;
    channel->fm.txTone    = 0;
    channel->fm.rxToneType = TONE_CTCSS;
    channel->fm.txToneType = TONE_CTCSS;

    return 0;
}

int nvm_readSettings(settings_t *settings)
{
    int block = findActiveBlock();

    // Invalid data found
    if(block < 0)
        return block;

    memcpy(settings,      &(memory->data[block].settings),    sizeof(settings_t));
    memcpy(&mod17CalData, &(memory->data[block].calibration), sizeof(mod17Calib_t));

    return 0;
}

int nvm_writeSettings(const settings_t *settings)
{
    int block = findActiveBlock();

    dataBlock_t tmpBlock;
    memcpy((&tmpBlock.settings),    settings,      sizeof(settings_t));
    memcpy((&tmpBlock.calibration), &mod17CalData, sizeof(mod17Calib_t));

    const size_t crcLen = sizeof(settings_t) + sizeof(mod17Calib_t);
    tmpBlock.crc = crc_ccitt(&(tmpBlock.settings), crcLen);

    /*
     * Memory never initialised or save space finished: erase all the sector.
     */
    if((block < 0) || ((size_t)(block + 1) >= NUM_BLOCKS))
    {
        int ret = resetSector();
        if(ret < 0)
            return ret;

        block = 0;
    }
    else
    {
        // New data is equal to the old one, avoid saving
        if(tmpBlock.crc == memory->data[block].crc)
            return 0;

        block += 1;
    }

    int ret = writeBlock(block, &tmpBlock);

    /*
     * The next block was not clean, for instance left over by an interrupted
     * write: every later save would fail in the same place. Start over on a
     * freshly erased sector.
     */
    if((ret < 0) && (block != 0))
    {
        ret = resetSector();
        if(ret == 0)
            ret = writeBlock(0, &tmpBlock);
    }

    return ret;
}

int nvm_writeSettingsAndVfo(const settings_t *settings, const channel_t *vfo)
{
    (void) vfo;
    return nvm_writeSettings(settings);
}
