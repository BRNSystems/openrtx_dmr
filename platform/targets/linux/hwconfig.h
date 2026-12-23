/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HWCONFIG_H
#define HWCONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/* Module17 hardware info flags, required by Module17 UI emulator target */
enum Mod17Flags {
    MOD17_FLAGS_HMI_PRESENT = 1,
    MOD17_FLAGS_SOFTPOT = 2,
};

/* Screen has adjustable brightness */
#define CONFIG_SCREEN_BRIGHTNESS

/* Battery type */
#define CONFIG_BAT_LIPO
#define CONFIG_BAT_NCELLS 2

/* Device supports M17 mode */
#define CONFIG_M17

/* Host link on a pseudo-terminal, see platform/mcu/x86_64/drivers/usb_vcom.c */
#define CONFIG_HOSTLINK

/*
 * Flash file system (core/fs.h) on NVM area 1, the emulated external flash
 * of platform/drivers/NVM/nvmem_linux.c
 */
#define CONFIG_FLASH_FS
#define CONFIG_FLASH_FS_AREA 1

#ifdef __cplusplus
}
#endif

#endif /* HWCONFIG_H */
