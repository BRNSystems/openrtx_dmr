/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HWCONFIG_H
#define HWCONFIG_H

#include "stm32f4xx.h"
#include "pinmap.h"

#ifdef __cplusplus

// Export the HR_C6000 driver only for C++ sources
#include "drivers/baseband/HR_C6000.h"

extern HR_C6000 C6000;

extern "C" {
#endif

enum AdcChannel {
    ADC_VOL_CH = 0,
    ADC_VBAT_CH = 1,
    ADC_MIC_CH = 3,
};

extern const struct gpsDevice gps;
extern const struct spiCustomDevice c6000_spi;
extern const struct spiDevice nvm_spi;
extern const struct spiDevice c6000_vspi;
extern const struct Adc adc1;

/* Device has a working real time clock */
#define CONFIG_RTC

/* Device supports an optional GPS chip */
#define CONFIG_GPS
#define CONFIG_APRS
#define CONFIG_GPS_STM32_USART1
#define CONFIG_NMEA_RBUF_SIZE 128

/* Screen dimensions */
#define CONFIG_SCREEN_WIDTH 160
#define CONFIG_SCREEN_HEIGHT 128

/* Screen pixel format */
#define CONFIG_PIX_FMT_RGB565

/* Battery type */
#define CONFIG_BAT_LIION
#define CONFIG_BAT_NCELLS 2

/*
 * CONFIG_MCU_AUDIO_MOD is set by the _mod targets, for radios with the M17
 * hardware modification: microphone to the MCU ADC (PA3) and demodulated RF
 * from the HR_C6000 to PC3. Without it the MCU gets the microphone over I2S
 * from the HR_C6000 (DMR only) and receives no RF audio at all, so the modes
 * demodulated in software (M17, System Fusion, data modes RX) are left out.
 */
#ifdef CONFIG_MCU_AUDIO_MOD
#define CONFIG_M17     /* Device supports M17 mode               */
#define CONFIG_YSF     /* System Fusion V/D mode 2, needs DMR    */
#define CONFIG_DATA_RX /* Software demodulation of data modes    */
#endif

/* Device supports DMR mode (proof of concept, needs the TYT codec image) */
#define CONFIG_DMR
#define CONFIG_RTTY
#define CONFIG_POCSAG
/*
 * POCSAG TX level and pre-compensation, measured on an MD-UV380 Plus with an
 * SDR (four pages, all codewords decoded with a matching receiver model): only
 * ~25% of the deviation follows the baseband at once, the rest with a 5-8 ms
 * time constant, the two-point modulator's low-frequency path. Gain 3.05
 * (781, Q8) and 1.55 ms flatten it; the peak drive is 7x the steady level,
 * so 4580 gives about +-4.4 kHz with a 32000 peak sample.
 */
#define CONFIG_POCSAG_TX_AMPLITUDE 4580
#define CONFIG_POCSAG_TX_COMP_GAIN 781
#define CONFIG_POCSAG_TX_COMP_TAU_US 1550
#define CONFIG_POCSAG_TX_INVERTED 1
#define CONFIG_OOK
#define CONFIG_CW
#define CONFIG_SSTV
#define CONFIG_SMS_HISTORY

/*
 * Host link on the USB serial port (core/hostlink.h, scripts/rtxctl.py). In
 * debug builds printf shares the port, its text between the link's frames.
 */
#define CONFIG_HOSTLINK
#define CONFIG_CPS_EDIT
#define CONFIG_BOOTLOADER_ENTRY /* Reboot into DFU, platform.c */
#define CONFIG_CRASH_LOG        /* Last crash, crash_log.h        */
#define CONFIG_DCS     /* DCS codes on FM, AT1846S CDCSS     */
#define CONFIG_MASTER_TX_POWER
#define CONFIG_FORCE_POWER_OFF

/*
 * Flash file system (core/fs.h) over NVM area 0, the whole 16 MB W25Q128.
 * Mounted at boot only if a volume is there: the TYT codeplug stays in
 * place until the user migrates it (rtxctl.py migrate), and nothing formats
 * the flash on its own.
 */
#define CONFIG_FLASH_FS
#define CONFIG_FLASH_FS_AREA 0

/*
 * USB disk (core/msc.h, Settings > Radio > USB Disk): the USB port shows a
 * disk kept as files on the flash file system instead of the serial port.
 * Needs CONFIG_FLASH_FS. Off until checked on a radio
 * (docs/progress/m11-littlefs.md "Radio checks").
 */
// #define CONFIG_USB_MSC

/* TX power levels, in mW: the Plus 10W offers 1W, 5W and 10W */
#ifdef PLATFORM_MDUV3x0P
#define CONFIG_TX_POWER_LOW 1000
#define CONFIG_TX_POWER_MID 5000
#define CONFIG_TX_POWER_HIGH 10000
#endif

/* Microphone audio input: ADC with the mod, 8 kHz I2S samples without */
#ifdef CONFIG_MCU_AUDIO_MOD
#define CONFIG_MIC_GAIN 32
#define CONFIG_MIC_OVERSAMPLE 8
#else
#define CONFIG_MIC_GAIN 1
#define CONFIG_MIC_OVERSAMPLE 1
#endif

/*
 * To enable pwm for display backlight dimming uncomment this directive.
 *
 * WARNING: backlight pwm is disabled by default because it generates a
 * continuous tone in the speaker and headphones.
 *
 * This issue cannot be solved in any way because it derives from how the
 * MD-UV380 mcu pins are used: to have a noiseless backlight pwm, the control
 * pin has to be connected to a mcu pin having between its alternate functions
 * an output compare channel of one of the timers. With this configuration, the
 * pwm signal can completely generated in hardware and its frequency can be well
 * above 22kHz, which is the upper limit for human ears.
 *
 * In the MD-UV380 radio, display backlight is connected to PD8, which is not
 * connected to any of the available output compare channels. Thus, the pwm
 * signal generation is managed inside the TIM11 ISR by toggling the backlight
 * pin and its frequency has to be low (~250Hz) to not put too much overehad on
 * the processor due to timer ISR triggering at an high rate.
 *
 * #define CONFIG_SCREEN_BRIGHTNESS
 */

#ifdef __cplusplus
}
#endif

#endif /* HWCONFIG_H */
