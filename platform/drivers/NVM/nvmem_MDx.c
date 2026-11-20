/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include "calibration/calibInfo_MDx.h"
#include "core/nvmem_device.h"
#include "drivers/SPI/spi_stm32.h"
#include <string.h>
#include "wchar.h"
#include "core/utils.h"
#include "drivers/NVM/W25Qx.h"
#include "hwconfig.h"

static const struct W25QxCfg eflashCfg =
{
    #ifdef PLATFORM_MD9600
    .spi = &spi2,
    #else
    .spi = &nvm_spi,
    #endif
    .cs  = { FLASH_CS }
};

W25Qx_DEVICE_DEFINE(eflash, eflashCfg)
W25Qx_SECREG_DEFINE(secReg, eflashCfg)

#ifndef CONFIG_SETTINGS_FILE
/*
 * Settings and VFO, in sector 11 of the internal flash (RM0090, table 5),
 * where nvmem_settings_MDx.c keeps them. The area is read only, so that a
 * host can back it up: only nvmem_settings_MDx.c writes it.
 */
#define SETTINGS_ADDRESS 0x080E0000U
#define SETTINGS_SIZE    0x20000U

static int settingsRead(const struct nvmDevice *dev, uint32_t address,
                        void *data, size_t len)
{
    (void) dev;

    memcpy(data, (const void *) address, len);

    return 0;
}

static const struct nvmOps settingsOps =
{
    .read  = settingsRead,
    .write = NULL,
    .erase = NULL,
    .sync  = NULL,
};

static const struct nvmInfo settingsInfo =
{
    .write_size   = 0,
    .erase_size   = 0,
    .erase_cycles = 0,
    .device_info  = NVM_FLASH,
};

static const struct nvmDevice settingsFlash =
{
    .priv = NULL,
    .ops  = &settingsOps,
    .info = &settingsInfo,
};
#endif // CONFIG_SETTINGS_FILE

static const struct nvmDescriptor nvmDevices[] =
{
    {
        .name       = "External flash",
        .dev        = &eflash,
        .baseAddr   = 0x00000000,
        .size       = 0x1000000,    // 16 MB, 128 Mbit
        .nbPart     = 0,
        .partitions = NULL
    },
    {
        .name       = "Cal. data 1",
        .dev        = &secReg,
        .baseAddr   = 0x1000,
        .size       = 0x100,        // 256 byte
        .nbPart     = 0,
        .partitions = NULL
    },
    {
        .name       = "Cal. data 2",
        .dev        = &secReg,
        .baseAddr   = 0x2000,
        .size       = 0x100,        // 256 byte
        .nbPart     = 0,
        .partitions = NULL
    },
    {
        .name       = "Hw info",
        .dev        = &secReg,
        .baseAddr   = 0x3000,
        .size       = 0x100,        // 256 byte
        .nbPart     = 0,
        .partitions = NULL
    },
#ifndef CONFIG_SETTINGS_FILE
    {
        .name       = "Settings",
        .dev        = &settingsFlash,
        .baseAddr   = SETTINGS_ADDRESS,
        .size       = SETTINGS_SIZE,
        .nbPart     = 0,
        .partitions = NULL
    },
#endif
};

const struct nvmTable nvmTab = {
    .areas = nvmDevices,
    .nbAreas = ARRAY_SIZE(nvmDevices),
};

void nvm_init()
{
    #ifndef PLATFORM_MD9600
    gpio_setMode(FLASH_CLK, ALTERNATE | ALTERNATE_FUNC(5));
    gpio_setMode(FLASH_SDO, ALTERNATE | ALTERNATE_FUNC(5));
    gpio_setMode(FLASH_SDI, ALTERNATE | ALTERNATE_FUNC(5));

    spiStm32_init(&nvm_spi, 21000000, 0);
    #endif

    W25Qx_init(&eflash);
}

void nvm_terminate()
{
    W25Qx_terminate(&eflash);
}

void nvm_readCalibData(void *buf)
{
    uint32_t freqs[18];

    // Common calibration data between single and dual-band radios
    struct CalData *calib = ((struct CalData *) buf);

    // Security register 1: base address 0x1000
    nvm_devRead(&secReg, 0x1009, &(calib->freqAdjustMid), 1);
    nvm_devRead(&secReg, 0x1010, calib->txHighPower, 9);
    nvm_devRead(&secReg, 0x1020, calib->txLowPower, 9);
    nvm_devRead(&secReg, 0x1030, calib->rxSensitivity, 9);

    // Security register 2: base address 0x2000
    nvm_devRead(&secReg, 0x2030, calib->sendIrange, 9);
    nvm_devRead(&secReg, 0x2040, calib->sendQrange, 9);
    nvm_devRead(&secReg, 0x2070, calib->analogSendIrange, 9);
    nvm_devRead(&secReg, 0x2080, calib->analogSendQrange, 9);
    nvm_devRead(&secReg, 0x20b0, ((uint8_t *) &freqs), 72);

    /*
     * Frequency stored in calibration data is divided by ten: so, after
     * bcdToBin conversion, we have something like 40'135'000. To ajdust
     * things, frequency has to be multiplied by ten.
     */
    for(uint8_t i = 0; i < 9; i++)
    {
        calib->rxFreq[i] = ((freq_t) bcdToBin(freqs[2*i])) * 10;
        calib->txFreq[i] = ((freq_t) bcdToBin(freqs[2*i+1])) * 10;
    }

    // Calibration data for dual-band radios only
    #ifndef PLATFORM_MD3x0
    mduv3x0Calib_t *cal = (mduv3x0Calib_t *) buf;
    struct CalData *vhfCal = &(cal->vhfCal);

    // Security register 1: base address 0x1000
    nvm_devRead(&secReg, 0x100c, (&vhfCal->freqAdjustMid), 1);
    nvm_devRead(&secReg, 0x1019, vhfCal->txHighPower, 5);
    nvm_devRead(&secReg, 0x1029, vhfCal->txLowPower, 5);
    nvm_devRead(&secReg, 0x1039, vhfCal->rxSensitivity, 5);

    // Security register 2: base address 0x2000
    nvm_devRead(&secReg, 0x2039, vhfCal->sendIrange, 5);
    nvm_devRead(&secReg, 0x2049, vhfCal->sendQrange, 5);
    nvm_devRead(&secReg, 0x2079, vhfCal->analogSendIrange, 5);
    nvm_devRead(&secReg, 0x2089, vhfCal->analogSendQrange, 5);
    nvm_devRead(&secReg, 0x2000, ((uint8_t *) &freqs), 40);

    /*
     * Mid power, UHF and VHF. Offsets from UHFMidPowerCal and VHFMidPowerCal
     * in the CalibrationData_t layout of OpenGD77 (MDUV380 firmware,
     * application/source/functions/calibration.c, release 20260130).
     */
    nvm_devRead(&secReg, 0x2090, cal->uhfCal.txMidPower, 9);
    nvm_devRead(&secReg, 0x2099, vhfCal->txMidPower, 5);

    // Stored divided by ten, as the UHF ones
    for(uint8_t i = 0; i < 5; i++)
    {
        vhfCal->rxFreq[i] = ((freq_t) bcdToBin(freqs[2*i])) * 10;
        vhfCal->txFreq[i] = ((freq_t) bcdToBin(freqs[2*i+1])) * 10;
    }
    #endif
}

void nvm_readHwInfo(hwInfo_t *info)
{
    uint16_t freqMin = 0;
    uint16_t freqMax = 0;

    // Security register 3: base address 0x3000
    nvm_devRead(&secReg, 0x3000, info->name, 8);
    nvm_devRead(&secReg, 0x3014, &freqMin, 2);
    nvm_devRead(&secReg, 0x3016, &freqMax, 2);
    #ifdef PLATFORM_MD9600
    nvm_devRead(&secReg, 0x3035, &info->hw_version, 1);
    #else
    nvm_devRead(&secReg, 0x301D, &info->hw_version, 1);
    #endif

    // Ensure correct null-termination of device name by removing the 0xff.
    for(uint8_t i = 0; i < sizeof(info->name); i++)
    {
        if(info->name[i] == 0xFF)
            info->name[i] = '\0';
    }
    #ifdef CONFIG_RADIO_NAME
    strcpy(info->name, CONFIG_RADIO_NAME);
    #endif

    freqMin = ((uint16_t) bcdToBin(freqMin))/10;
    freqMax = ((uint16_t) bcdToBin(freqMax))/10;

    #ifdef PLATFORM_MD3x0
    // Single band device, either VHF or UHF
    if(freqMin < 200)
    {
        info->vhf_maxFreq = freqMax;
        info->vhf_minFreq = freqMin;
        info->vhf_band    = 1;
    }
    else
    {
        info->uhf_maxFreq = freqMax;
        info->uhf_minFreq = freqMin;
        info->uhf_band    = 1;
    }
    #else
    // For dual band devices load the remaining data
    uint16_t vhf_freqMin = 0;
    uint16_t vhf_freqMax = 0;

    nvm_devRead(&secReg, 0x3018, &vhf_freqMin, 2);
    nvm_devRead(&secReg, 0x301a, &vhf_freqMax, 2);

    info->vhf_minFreq = ((uint16_t) bcdToBin(vhf_freqMin))/10;
    info->vhf_maxFreq = ((uint16_t) bcdToBin(vhf_freqMax))/10;
    info->uhf_minFreq = freqMin;
    info->uhf_maxFreq = freqMax;
    info->vhf_band = 1;
    info->uhf_band = 1;
    #endif
}

/**
 * TODO: functions temporarily implemented in "nvmem_settings_MDx.c"

int nvm_readVFOChannelData(channel_t *channel)
int nvm_readSettings(settings_t *settings)
int nvm_writeSettings(const settings_t *settings)

*/
