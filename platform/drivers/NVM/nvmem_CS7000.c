/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include "calibration/calibInfo_CS7000.h"
#include "core/nvmem_access.h"
#include "drivers/SPI/spi_bitbang.h"
#include "drivers/SPI/spi_stm32.h"
#include <string.h>
#include "wchar.h"
#include "core/utils.h"
#include "core/crc.h"
#include "drivers/NVM/W25Qx.h"
#include "drivers/NVM/eeep.h"

static const struct W25QxCfg cfg =
{
    .spi = (const struct spiDevice *) &flash_spi,
    .cs  = { FLASH_CS }
};

W25Qx_DEVICE_DEFINE(eflash, cfg)
EEEP_DEVICE_DEFINE(eeep)

const struct nvmPartition memPartitions[] =
{
    {
        .offset = 0x0000,   // First partition, calibration and other OEM data
        .size   = 32768     // 32kB
    },
#ifdef PLATFORM_CS7000P
    {
        .offset = 0x1000000,// Second partition EEEP storage
        .size   = 16384     // 16kB
    },
    {
        .offset = 0x100C000,// Third partition, available memory
        .size   = 0xFF4000
    }
#else
    {
        .offset = 0x8000,   // Second partition EEEP storage
        .size   = 16384     // 16kB
    },
    {
        .offset = 0xC000,   // Third partition, available memory
        .size   = 0xFF4000
    }
#endif
};

static const struct nvmDescriptor extMem[] =
{
    {
        .name       = "External flash",
        .dev        = &eflash,
        .baseAddr   = 0x00000000,
#ifdef PLATFORM_CS7000P
        .size       = 0x2000000,        // 32 MB, 256 Mbit
#else
        .size       = 0x1000000,        // 16 MB, 128 Mbit
#endif
        .nbPart     = sizeof(memPartitions)/sizeof(struct nvmPartition),
        .partitions = memPartitions
    },
    {
        .name       = "Virtual EEPROM",
        .dev        = &eeep,
        .baseAddr   = 0x00000000,
        .size       = 0xFFFFFFFF,       // Dummy value, this device has no physical size
        .nbPart     = 0,
        .partitions = NULL
    }
};

const struct nvmTable nvmTab = {
    .areas = extMem,
    .nbAreas = ARRAY_SIZE(extMem),
};

/*
 * Virtual EEPROM layout. settings_t is larger than one EEEP record, so it is
 * stored as an EEEP object: a header at SETTINGS_ADDR, data records at the
 * following addresses. Firmware from when settings_t fitted one record left a
 * plain record at SETTINGS_ADDR: its size does not match the object header
 * and it reads as invalid, so defaults are loaded and the next save replaces
 * it.
 *
 * SETTINGS_MAX bounds the size of settings_t. Four data records plus the
 * header and the VFO keep six of the EEEP_MAX_ENTRIES virtual addresses in
 * use, and about 1.2 kB of live data, well inside one EEEP page: a W25Qx
 * sector, 4 kB (Winbond W25Q128JV and W25Q256JV datasheets, Sector Erase
 * instruction 20h, the erase unit; SECT_SIZE in W25Qx.c), so a page swap
 * always leaves room for the next record.
 */
#define VFO_ADDR            (0x0001)
#define SETTINGS_ADDR       (0x0002)
#define SETTINGS_RECORDS    (4)
#define SETTINGS_MAX        (SETTINGS_RECORDS * EEEP_RECORD_MAX)

BUILD_ASSERT(sizeof(settings_t) <= SETTINGS_MAX, settingsFitEeep);
BUILD_ASSERT(sizeof(channel_t) <= EEEP_RECORD_MAX, vfoFitsEeepRecord);
BUILD_ASSERT((1 + EEEP_OBJECT_RECORDS(SETTINGS_MAX)) <= EEEP_MAX_ENTRIES,
             settingsFitEeepEntries);

static uint16_t settingsCrc;
static uint16_t vfoCrc;

void nvm_init()
{
#ifdef PLATFORM_CS7000P
    gpio_setMode(FLASH_CLK, ALTERNATE | ALTERNATE_FUNC(5));
    gpio_setMode(FLASH_SDI, ALTERNATE | ALTERNATE_FUNC(5));
    gpio_setMode(FLASH_SDO, ALTERNATE | ALTERNATE_FUNC(5));
    spiStm32_init(&flash_spi, 25000000, 0);
#else
    spiBitbang_init(&flash_spi);
#endif
    W25Qx_init(&eflash);
    eeep_init(&eeep, 0, 1);
}

void nvm_terminate()
{
    eeep_terminate(&eeep);
    W25Qx_terminate(&eflash);
#ifdef PLATFORM_CS7000P
    spiStm32_terminate(&flash_spi);
#else
    spiBitbang_terminate(&flash_spi);
#endif
}

void nvm_readCalibData(void *buf)
{
    struct CS7000Calib *calData = (struct CS7000Calib *) buf;

    nvm_read(0, 1, 0x1000, &(calData->txCalFreq),      sizeof(calData->txCalFreq));
    nvm_read(0, 1, 0x1020, &(calData->rxCalFreq),      sizeof(calData->rxCalFreq));
    nvm_read(0, 1, 0x1044, &(calData->rxSensitivity),  sizeof(calData->rxSensitivity));
    nvm_read(0, 1, 0x106C, &(calData->txHighPwr),      sizeof(calData->txHighPwr));
    nvm_read(0, 1, 0x1074, &(calData->txMiddlePwr),    sizeof(calData->txMiddlePwr));
    nvm_read(0, 1, 0x10C4, &(calData->txDigitalPathQ), sizeof(calData->txDigitalPathQ));
    nvm_read(0, 1, 0x10CC, &(calData->txAnalogPathI),  sizeof(calData->txAnalogPathI));
    nvm_read(0, 1, 0x10DC, &(calData->errorRate),      sizeof(calData->errorRate));

    for(int i = 0; i < 8; i++)
    {
        calData->txCalFreq[i] = __builtin_bswap32(calData->txCalFreq[i]);
        calData->rxCalFreq[i] = __builtin_bswap32(calData->rxCalFreq[i]);
    }
}

void nvm_readHwInfo(hwInfo_t *info)
{
    (void) info;
}

int nvm_readVfoChannelData(channel_t *channel)
{
    memset(channel, 0x00, sizeof(channel_t));
    int ret = nvm_read(1, 0, VFO_ADDR, channel, sizeof(channel_t));
    if(ret < 0)
        return ret;

    vfoCrc = crc_ccitt(channel, sizeof(channel_t));

    return 0;
}

int nvm_readSettings(settings_t *settings)
{
    int ret = eeep_readObject(&eeep, SETTINGS_ADDR, settings,
                              sizeof(settings_t));
    if(ret < 0)
        return ret;

    settingsCrc = crc_ccitt(settings, sizeof(settings_t));

    return 0;
}

int nvm_writeSettings(const settings_t *settings)
{
    uint16_t crc = crc_ccitt(settings, sizeof(settings_t));
    if(crc == settingsCrc)
        return 0;

    int ret = eeep_writeObject(&eeep, SETTINGS_ADDR, settings,
                               sizeof(settings_t));
    if(ret < 0)
        return ret;

    settingsCrc = crc;

    return 0;
}

int nvm_writeSettingsAndVfo(const settings_t *settings, const channel_t *vfo)
{
    uint16_t crc = crc_ccitt(vfo, sizeof(channel_t));
    if(crc != vfoCrc)
    {
        int ret = nvm_write(1, 0, VFO_ADDR, vfo, sizeof(channel_t));
        if(ret < 0)
            return ret;

        vfoCrc = crc;
    }

    return nvm_writeSettings(settings);
}
