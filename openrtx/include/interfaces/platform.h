/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PLATFORM_H
#define PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "core/datetime.h"
#include "hwconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Standard interface for device-specific hardware.
 * This interface handles:
 * - LEDs
 * - Battery voltage read
 * - Microphone level
 * - Volume and channel selectors
 * - Screen backlight control
 */

/**
 * \enum led_t Enumeration type for platform LED control. To allow for a wide
 * platform support, LEDs are identified by their color.
 */
typedef enum
{
        GREEN = 0,
        RED,
        YELLOW,
        WHITE,
} led_t;

/**
 * \struct hwInfo_t Data structure collecting all the hardware-dependent
 * information: UHF and VHF band support, manufacturer-assigned hardware name
 * and LCD driver type.
 */
typedef struct
{
    char     name[16];      /* Name of the model, NUL terminated.               */

    uint16_t hw_version;    /* Hardware version number                          */
    uint16_t flags;         /* Device-specific flags                            */

    uint8_t  _unused  : 6,
             uhf_band : 1,  /* Device allows UHF band operation.                */
             vhf_band : 1;  /* Device allows VHF band operation.                */

    uint16_t uhf_maxFreq;   /* Upper bound for UHF band, in MHz.                */
    uint16_t uhf_minFreq;   /* Lower bound for UHF band, in MHz.                */

    uint16_t vhf_maxFreq;   /* Upper bound for VHF band, in MHz.                */
    uint16_t vhf_minFreq;   /* Lower bound for VHF band, in MHz.                */

} hwInfo_t;

struct gpsDevice;

/**
 * This function handles device hardware initialization.
 * Usually called at power-on
 */
void platform_init();

/**
 * This function handles device hardware de-initialization.
 * Usually called at power-down
 */
void platform_terminate();

/**
 * Report of the previous run, on targets with CONFIG_CRASH_LOG: the cause of
 * the last reset and the error that caused it, if one was recorded.
 *
 * @param buf: destination, null terminated.
 * @param len: size of buf, at least 1.
 * @return the length of the report, without the null byte.
 */
size_t platform_crashReport(char *buf, size_t len);

/**
 * Restart into the bootloader's USB firmware update mode, on targets with
 * CONFIG_BOOTLOADER_ENTRY. The radio stays in that mode, at every power on,
 * until a firmware is written. The caller makes sure the radio does not
 * transmit.
 *
 * @return only on failure, a negative errno value.
 */
int platform_rebootToBootloader(void);

/**
 * Immediately remove the platform power hold without saving state.
 */
void platform_forcePowerOff(void);

/**
 * This function reads and returns the current battery voltage in millivolt.
 */
uint16_t platform_getVbat();

/**
 * This function reads and returns the current microphone input level as a
 * normalised value between 0 and 255.
 */
uint8_t platform_getMicLevel();

/**
 * This function reads and returns the current volume selector level as a
 * normalised value between 0 and 255.
 */
uint8_t platform_getVolumeLevel();

/**
 * This function reads and returns the current channel selector level.
 */
int8_t platform_getChSelector();

/**
 * This function reads and returns the current PTT status.
 */
bool platform_getPttStatus();

/**
 * This function reads and returns the current status of the power on/power off
 * button or switch.
 * @return true if power is enabled, false otherwise.
 */
bool platform_pwrButtonStatus();

/**
 * This function turns on the selected led.
 * @param led: which led to control
 */
void platform_ledOn(led_t led);

/**
 * This function turns off the selected led.
 * @param led: which led to control
 */
void platform_ledOff(led_t led);

/**
 * This function emits a tone of the specified frequency from the speaker.
 * @param freq: desired frequency
 */
void platform_beepStart(uint16_t freq);

/**
 * This function stops emitting a tone.
 */
void platform_beepStop();

/**
 * Set the volume of the beeps, apart from the volume of the speaker. Only on
 * targets with CONFIG_BEEP_VOLUME.
 *
 * @param volume: 1 - 255 on the scale of state.volume, a knob position; 0
 * to follow the speaker volume again.
 */
void platform_setBeepVolume(const uint8_t volume);

#ifdef CONFIG_RTC
/**
 * Get current UTC date and time.
 * @return structure of type datetime_t with current clock and calendar values.
 */
datetime_t platform_getCurrentTime();

/**
 * Set date and time to a given value.
 * @param t: struct of type datetime_t, holding the new time to be set.
 */
void platform_setTime(datetime_t t);
#endif

/**
 * This function returns a pointer to a data structure containing all the
 * hardware information.
 * WARNING: calling code must ensure that free() is never called on the returned
 * pointer!
 * @return pointer to device's hardware information.
 */
const hwInfo_t *platform_getHwInfo();

#ifdef CONFIG_GPS
/**
 * Detect and initialize the on-board GPS.
 * @return a GPS device handle or NULL if no device has been detected.
 */
const struct gpsDevice *platform_initGps();
#endif

#ifdef CONFIG_VIBRATION
/**
 * This function turns on the vibration motor.
 */
void platform_vibrateOn();

/**
 * This function turns off the vibration motor.
 */
void platform_vibrateOff();
#endif

#ifdef __cplusplus
}
#endif

#endif /* PLATFORM_H */
