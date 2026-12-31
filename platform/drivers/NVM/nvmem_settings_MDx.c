/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/nvmem.h"
#include <string.h>
#include <errno.h>
#include "core/cps.h"
#include "core/crc.h"
#include "core/utils.h"
#include "flash.h"
#include "hwconfig.h"

#ifdef CONFIG_SETTINGS_FILE

/*
 * Settings and VFO are files on the external flash (core/config_file.h). The
 * sector is part of the program area: never read or written as settings.
 */
int nvm_readVfoChannelData(channel_t *channel)
{
    (void) channel;

    return -ENODEV;
}

int nvm_readSettings(settings_t *settings)
{
    (void) settings;

    return -ENODEV;
}

int nvm_writeSettingsAndVfo(const settings_t *settings, const channel_t *vfo)
{
    (void) settings;
    (void) vfo;

    return -ENODEV;
}

#else

/*
 * Data structures defining the memory layout used for saving and restore
 * of user settings and VFO configuration.
 */
typedef struct
{
    uint16_t   crc;
    settings_t settings;
    channel_t  vfoData;
}
__attribute__((packed)) dataBlock_t;

#define FLAG_WORDS 32

typedef struct
{
    uint32_t    magic;
    uint32_t    flags[FLAG_WORDS];
    dataBlock_t data[];
}
__attribute__((packed)) memory_t;

/*
 * Settings live in sector 11 of the STM32F405 flash, 128 kB at 0x080E0000
 * (RM0090, table 5). The number of blocks is bounded both by the sector size
 * and by the usage flags, one bit per block.
 */
#define SETTINGS_SECTOR      11
#define SETTINGS_SECTOR_SIZE 0x20000U
#define SECTOR_BLOCKS        ((SETTINGS_SECTOR_SIZE - sizeof(memory_t)) \
                              / sizeof(dataBlock_t))
#define FLAG_BLOCKS          (FLAG_WORDS * 32U)
#define NUM_BLOCKS           ((SECTOR_BLOCKS < FLAG_BLOCKS) ? SECTOR_BLOCKS \
                                                            : FLAG_BLOCKS)

/*
 * Fewer blocks per erase wear the sector out sooner: below this, settings_t
 * and channel_t have grown too large for the sector and the layout has to
 * change.
 */
#define MIN_BLOCKS           64U

BUILD_ASSERT(NUM_BLOCKS >= MIN_BLOCKS, settingsSectorTooSmall);
BUILD_ASSERT((sizeof(memory_t) + (NUM_BLOCKS * sizeof(dataBlock_t)))
             <= SETTINGS_SECTOR_SIZE, settingsBlocksFitSector);

static const uint32_t MEM_MAGIC   = 0x584E504F;    // "OPNX"
static const uint32_t baseAddress = 0x080E0000;
memory_t *memory = ((memory_t *) baseAddress);


/**
 * \internal
 * Utility function to find the currently active data block inside memory, that
 * is the one containing the last saved settings. Blocks containing legacy data
 * are marked with numbers starting from 4096.
 *
 * @return number currently active data block or -1 if memory data is invalid.
 */
static int findActiveBlock()
{
    // Check for invalid memory data
    if(memory->magic != MEM_MAGIC)
        return -1;

    uint16_t block = 0;
    uint16_t bit   = 0;

    // Find the first 32-bit block not full of zeroes
    for(; block < FLAG_WORDS; block++)
    {
        if(memory->flags[block] != 0x00000000)
        {
            break;
        }
    }

    // Find the last zero within a block
    for(; bit < 32; bit++)
    {
        if((memory->flags[block] & (1 << bit)) != 0)
        {
            break;
        }
    }

    block = (block * 32) + bit;

    // No block written yet, or more blocks flagged than the sector holds
    if((block == 0) || (block > NUM_BLOCKS))
        return -1;

    block -= 1;

    // Check data validity
    uint16_t crc = crc_ccitt(&(memory->data[block].settings),
                             sizeof(settings_t) + sizeof(channel_t));
    if(crc != memory->data[block].crc)
        return -2;

    return block;
}


int nvm_readVfoChannelData(channel_t *channel)
{
    int block = findActiveBlock();

    // Invalid data found
    if(block < 0) return -1;

    memcpy(channel, &(memory->data[block].vfoData), sizeof(channel_t));

    return 0;
}

int nvm_readSettings(settings_t *settings)
{
    int block = findActiveBlock();

    // Invalid data found
    if(block < 0) return -1;

    memcpy(settings, &(memory->data[block].settings), sizeof(settings_t));

    return 0;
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

    uint32_t flag = ~(1U << (block % 32));
    flash_write((uint32_t) &(memory->flags[block / 32]), &flag,
                sizeof(uint32_t));

    if((memcmp(&(memory->data[block]), data, sizeof(dataBlock_t)) != 0)
       || (findActiveBlock() != block))
        return -EIO;

    return 0;
}

int nvm_writeSettingsAndVfo(const settings_t *settings, const channel_t *vfo)
{
    int      block   = findActiveBlock();
    uint16_t prevCrc = 0;

    dataBlock_t tmpBlock;
    memcpy((&tmpBlock.settings), settings, sizeof(settings_t));
    memcpy((&tmpBlock.vfoData), vfo, sizeof(channel_t));
    tmpBlock.crc = crc_ccitt(&(tmpBlock.settings),
                             sizeof(settings_t) + sizeof(channel_t));

    /*
     * Memory never initialised or save space finished: erase all the sector.
     */
    if((block < 0) || ((uint32_t)(block + 1) >= NUM_BLOCKS))
    {
        int ret = resetSector();
        if(ret < 0)
            return ret;

        block = 0;
    }
    else
    {
        prevCrc = memory->data[block].crc;
        block += 1;

        // New data is equal to the old one, avoid saving
        if(tmpBlock.crc == prevCrc)
            return 0;
    }

    int ret = writeBlock(block, &tmpBlock);

    /*
     * The next block was not clean, for instance left over by an interrupted
     * or failed write: every later save would fail in the same place. Start
     * over on a freshly erased sector.
     */
    if((ret < 0) && (block != 0))
    {
        ret = resetSector();
        if(ret == 0)
            ret = writeBlock(0, &tmpBlock);
    }

    return ret;
}

#endif // CONFIG_SETTINGS_FILE
