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

/* Speaker through the HR_C6000 DAC, which plays at 8 kHz whatever the
 * stream's rate */
#define CONFIG_SPEAKER_RATE_MAX 8000

/* Device supports an optional GPS chip */
#define CONFIG_GPS
#define CONFIG_APRS
#define CONFIG_APRS_AUTO        /* APRS beacons and acknowledgements */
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
 * from the HR_C6000, and the FM receive audio, de-emphasised and 8 kHz, over
 * the same I2S (CONFIG_RX_TAP_I2S, docs/specs/stock-rx-tap.md): enough for
 * the voice band data modes, not for M17 and System Fusion.
 */
#ifdef CONFIG_MCU_AUDIO_MOD
#define CONFIG_M17     /* Device supports M17 mode               */
#define CONFIG_YSF     /* System Fusion V/D mode 2, needs DMR    */
#define CONFIG_NXDN    /* NXDN voice, needs CONFIG_DMR           */
#define CONFIG_DSTAR   /* D-STAR, needs CONFIG_DMR             */
#define CONFIG_P25     /* P25 phase 1, who calls: receive only */
#define CONFIG_RX_ALL  /* Any mode on a channel: docs/specs/all-modes.md */
#define CONFIG_HOTSPOT /* Modem of a PC: docs/specs/mmdvm.md, CONFIG_PARROT */
#define CONFIG_PACKET_FAST /* APRS mode at 4800 baud, FSK      */
#define CONFIG_SONDE   /* Weather balloons, needs CONFIG_APRS    */
#define CONFIG_OOK_RX  /* Keyed remotes and sensors, CONFIG_OOK  */
#define CONFIG_DATA_RX /* Software demodulation of data modes    */
#else
#define CONFIG_RX_TAP_I2S /* RX audio over I2S, unverified on radio */
#define CONFIG_DATA_RX    /* Software demodulation of data modes    */
#endif

/*
 * CONFIG_M17_CHIP and CONFIG_YSF_CHIP (off by default, set here or with -D)
 * send M17 and System Fusion through the HR_C6000's own modem and receive
 * them from its FM demodulator (docs/specs/digital-on-stock.md). Symbols go
 * out in halves of two 144-symbol timeslots, the baseband comes in at 8 kHz
 * in the 256-sample halves of the FM copy (docs/hardware-facts.md section
 * 4a). Without the mod it is the only path for these modes; with the mod a
 * debug setting chooses it at run time instead of the MCU path, the default.
 */
#if defined(CONFIG_M17_CHIP) || defined(CONFIG_YSF_CHIP)
#define CONFIG_CHIP_MODEM /* interfaces/chip_modem.h */
#ifndef CONFIG_MCU_AUDIO_MOD
#define CONFIG_CHIP_MODEM_ONLY
#endif
#define CONFIG_HRC6000_SYMBOLS
#define CONFIG_HRC6000_FMCOPY
#define CONFIG_SYMBOL_TX_HALF 288
#define CONFIG_BASEBAND_RX_HALF 256
#endif

#ifdef CONFIG_M17_CHIP
#define CONFIG_M17
#endif
#ifdef CONFIG_YSF_CHIP
#define CONFIG_YSF
#endif

/*
 * M17 and YSF from the MCU: below about 100 Hz this radio sends 1.7 times the
 * deviation of the rest, measured with an SDR. The modulators take it back.
 */
#ifdef PLATFORM_MDUV3x0P
#define CONFIG_TX_LOW_SHELF
#define CONFIG_TX_LOW_SHELF_EXCESS 1.7f
#define CONFIG_TX_LOW_SHELF_HZ 100
#endif

/* Deviation of M17, YSF and DMR set in the menu, core/settings.h */
#define CONFIG_DEVIATION_SETTINGS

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
#define CONFIG_SSTV_RX /* SSTV picture receive, needs CONFIG_DATA_RX */
#define CONFIG_SMS_HISTORY

/*
 * Host link on the USB serial port (core/hostlink.h, scripts/rtxctl.py). In
 * debug builds printf shares the port, its text between the link's frames.
 */
#define CONFIG_HOSTLINK

/*
 * Name of the radio on USB (usbd_desc.c), beside the manufacturer OpenRTX. The
 * Plus says MD-UV380 in its factory data, as the radio without a Plus does:
 * CONFIG_RADIO_NAME takes the place of that everywhere.
 */
#ifdef PLATFORM_MDUV3x0P
#define CONFIG_RADIO_NAME  "MD-UV390 Plus"
#define CONFIG_USB_PRODUCT CONFIG_RADIO_NAME
#else
#define CONFIG_USB_PRODUCT "MD-UV380"
#endif
#define CONFIG_CPS_EDIT
#define CONFIG_BOOTLOADER_ENTRY /* Reboot into DFU, platform.c */
#define CONFIG_CRASH_LOG        /* Last crash, crash_log.h        */
#define CONFIG_TRACE            /* Events kept across a reset     */
#define CONFIG_WATCHDOG         /* Reset when frozen, watchdog.h  */
#define CONFIG_USB_SOUND        /* USB sound card, core/usb_sound.h */
#define CONFIG_DCS     /* DCS codes on FM, AT1846S CDCSS     */
#define CONFIG_RSSI_CAL         /* Squelch in dBm, RSSI offsets     */
#define CONFIG_TONE_TAIL        /* FM CTCSS/DCS tone tail         */
#define CONFIG_ROGER_BEEP       /* FM roger beep, AT1846S tone    */
#define CONFIG_SELCALL          /* FM 5-tone ID, core/selcall.h   */
#define CONFIG_PIN_LOCK         /* Power-on PIN, Settings > Security */
#define CONFIG_RX_SAVE          /* Receiver asleep when quiet, rx_watch.h */
#define CONFIG_STANDBY          /* On with the knob off, core/standby.h */
#define CONFIG_TONE_SEARCH      /* FM CTCSS search, radio_probeRxCtcss() */
#define CONFIG_NOISE_SQUELCH    /* Squelch on audio noise, AT1846S */
#define CONFIG_BAND_SCOPE       /* Band scope, OpMode_Scope      */
#define CONFIG_FOX_HUNT         /* Fox hunt screen, ui_foxhunt.c */
#define CONFIG_BEEP_VOLUME      /* platform_setBeepVolume()      */
#define CONFIG_SCAN             /* Channel scan, core/scan.h      */
#define CONFIG_DUAL_WATCH       /* A/B sides, core/dualwatch.h    */
#define CONFIG_DMR_ROAM         /* Repeater roaming, core/dmr_roam.h */
#define CONFIG_MASTER_TX_POWER
#define CONFIG_FORCE_POWER_OFF
#define CONFIG_FM_MIC_GAIN      /* FM microphone gain setting      */

/*
 * TX frequency shifts, user settings with these defaults: DMR is shifted up
 * 3 kHz, POCSAG on the Plus 6 kHz (radio_UV3x0.cpp).
 */
#define CONFIG_TX_FREQ_SHIFT
#define CONFIG_FREQ_TRIM        /* Reference oscillator trim, core/freq_trim.h */
#define CONFIG_DMR_TX_SHIFT_HZ 3000
#ifdef PLATFORM_MDUV3x0P
#define CONFIG_POCSAG_TX_SHIFT_HZ 6000
/*
 * Carrier below the FM one in the other modes sent through the HR_C6000
 * analog path, on the Plus: about 6.3 kHz, measured with an SDR at 433.5
 * and 169.4375 MHz (radio_UV3x0.cpp, analogTxShifted()).
 */
#define CONFIG_ANALOG_TX_SHIFT_HZ 6300
#endif

/*
 * Flash file system (core/fs.h) over NVM area 0, the whole 16 MB W25Q128.
 * Mounted at boot only if a volume is there: the TYT codeplug stays in
 * place until the user migrates it (rtxctl.py migrate), and nothing formats
 * the flash on its own.
 */
#define CONFIG_FLASH_FS
#define CONFIG_FLASH_FS_AREA 0

/* Waypoints of the GPS screen, core/waypoints.h; needs CONFIG_FLASH_FS */
#define CONFIG_WAYPOINTS

/* Trip computer of the GPS screen, core/gps_trip.h */
#define CONFIG_GPS_TRIP
#define CONFIG_GPS_SKY /* Satellites page: docs/specs/comfort.md */

/* Main menu > Files, ui_files.c; needs CONFIG_FLASH_FS */
#define CONFIG_FILE_BROWSER

/* File transfer between radios, core/xfer.h; needs CONFIG_FILE_BROWSER */
#define CONFIG_FILE_TRANSFER

/* Voice recorder, core/recorder.h; needs CONFIG_FLASH_FS */
#define CONFIG_VOICE_RECORDER

/*
 * FM TX audio can go microphone to MCU to the HR_C6000 line input
 * (rec_fmTx), so the recorder hears it: core/audio_loop.h
 */
#define CONFIG_FM_TX_MCU
#define CONFIG_MIC_VOX /* Speech keys FM, core/mic_vox.h */
#define CONFIG_MIC_COMP /* Voice compressor, core/mic_comp.h */
#define CONFIG_DTMF_KEYS      /* DTMF typed in FM TX, core/dtmf_keys.h */
#define CONFIG_FM_ADMIT       /* PTT refused on a busy FM channel */
#define CONFIG_BATTERY_WARN   /* Beeps when the battery runs low */
#define CONFIG_CHANNEL_DIR    /* Talkaround, reverse: core/channel_dir.h */
#define CONFIG_CHANNEL_TOOLS /* docs/specs/channel-tools.md */

/* MONI + a key saves the screen to /screens, core/screenshot.h */
#define CONFIG_SCREENSHOT

/* Tools menu: calculator, ciphers, RF calculations, unit conversions */
#define CONFIG_TOOLS

/* Games menu, docs/specs/games.md; needs a screen of 160x128 */
#define CONFIG_GAMES

/* Ping and packets heard in the Tools menu, docs/specs/net-tools.md */
#define CONFIG_NET_TOOLS
#define CONFIG_NET_CLIENTS

/* Tools > More tools, ui/ui_field.h */
#define CONFIG_FIELD_TOOLS
#define CONFIG_TOTP /* One-time codes: docs/specs/one-time-codes.md */
#define CONFIG_MORSE_TRAINER /* docs/specs/morse-trainer.md */
#define CONFIG_MISSED_CALLS /* docs/specs/missed-calls.md */
#define CONFIG_OVER_REPORT /* docs/specs/over-report.md */
#define CONFIG_PROFILES /* docs/specs/settings-profiles.md */
#define CONFIG_SHORTCUTS /* Digits: docs/specs/shortcuts.md */
#define CONFIG_ZONE_PLACES /* docs/specs/zone-places.md */
#define CONFIG_EMCOM /* PACE, schedules, net control: docs/specs/emcom.md */
#define CONFIG_LONE_WORKER /* Timer: docs/specs/lone-worker.md */
#define CONFIG_TX_LOCK    /* Receive only: docs/specs/tx-lock.md */
#define CONFIG_AUTO_TX /* Limit: docs/specs/auto-tx.md */
#define CONFIG_MAP        /* Offline map from a file: docs/specs/map.md */
#define CONFIG_FOX_EAR    /* Fox hunt tone for turning: docs/specs/fox-hunt.md */
#define CONFIG_CONVERTER  /* Shown offset: docs/specs/converter.md */
#define CONFIG_TX_IN_MENUS /* docs/specs/tx-everywhere.md */
#define CONFIG_RX_FILTER  /* Equalizer, notch: docs/specs/rx-filter.md */
#define CONFIG_FM_RX_FILTER /* ... on FM voice, needs CONFIG_RX_FILTER */
#ifdef CONFIG_MCU_AUDIO_MOD
#define CONFIG_FM_RX_FLAT true /* SOURCE_RTX is the discriminator */
#endif
#define CONFIG_BATTERY_LOG /* Time left, history: docs/specs/comfort.md */
#define CONFIG_THEME_AUTO /* Night theme by itself: docs/specs/comfort.md */
#define CONFIG_VOLUME_GAIN /* Steps and range: docs/specs/volume.md */
#define CONFIG_SAFE_START /* Quiet after power-on: docs/specs/comfort.md */
#define CONFIG_IDLE_OFF /* Off when nobody uses it: docs/specs/comfort.md */
#define CONFIG_FOX_HISTORY /* Level over time: docs/specs/comfort.md */
#define CONFIG_BOOT_PICTURE /* /config/boot.bmp: docs/specs/comfort.md */
#define CONFIG_QR_CODE /* Position, callsign: docs/specs/comfort.md */
#define CONFIG_AUDIO_SPECTRUM /* Of FM reception: docs/specs/comfort.md */
#define CONFIG_SATELLITES /* Passes, Doppler: docs/specs/satellites.md */
#define CONFIG_RADAR      /* APRS stations around: docs/specs/radar.md */

/* Scripts on the radio, core/script_run.h, docs/specs/automation.md */
#define CONFIG_SCRIPT

/*
 * Relays: the parrot repeater and the text gateway, docs/specs/parrot.md and
 * gateway.md. Needs CONFIG_HOSTLINK,
 * CONFIG_SCRIPT and CONFIG_VOICE_RECORDER.
 */
#define CONFIG_PARROT

/* Encrypted texts, docs/specs/message-encryption.md */
#define CONFIG_MSG_CRYPT

/*
 * Settings and VFO in /config/settings.ini, only there: the MCU settings
 * sector belongs to the program (linker script). Without a volume the radio
 * runs with the defaults and saves nothing.
 */
#define CONFIG_SETTINGS_FILE
#define CONFIG_SETTINGS_INI

/* The inbox in /sms/inbox/ while a volume is mounted, sms_history_file.h */
#define CONFIG_SMS_FILE

/* Voice prompts from /voice/prompts.vpc first, core/voice_data.h */
#define CONFIG_VP_VOLUME

/*
 * Text read aloud with the words of /voice/words.vpw, core/voice_words.h;
 * needs CONFIG_FLASH_FS
 */
#define CONFIG_VOICE_WORDS

/* DMR user database in /db/users.bin, core/userdb.h */
#define CONFIG_USER_DB

/*
 * USB Files (Settings > Radio): the USB port shows the flash file system to
 * the PC as an MTP device instead of the serial port, see
 * docs/specs/mtp.md. Needs CONFIG_FLASH_FS.
 */
#define CONFIG_USB_MTP

/*
 * USB Network (main menu): the USB port is a network card, for IP packets to
 * other radios, see docs/specs/ip-over-dmr.md. Needs CONFIG_DMR.
 */
#define CONFIG_USB_NET

/* Web pages and small services on it, docs/specs/net-services.md */
#define CONFIG_NET_SERVICES

/* Event log of the overs on the file system, core/eventlog.h */
#define CONFIG_EVENT_LOG

/* Repeater shifts of the band plans, core/bandplan.h */
#define CONFIG_BANDPLAN

/* TX status line and TX timer, ui/default/ui_main.c */
#define CONFIG_TX_STATUS

/* M17 extras, docs/specs/m17-extras.md: BERT, destinations, busy wait */
#define CONFIG_M17_BERT
#define CONFIG_M17_DEST
#define CONFIG_M17_BUSY_WAIT
#define CONFIG_M17_IP /* docs/specs/ip-over-m17.md */
#define CONFIG_M17_FAST /* docs/specs/m17-fast.md */

/*
 * Received SSTV pictures saved to /sstv (core/sstv_save.h), as the "SSTV
 * Save" setting says (off by default). Needs CONFIG_SSTV_RX and
 * CONFIG_FLASH_FS.
 */
#define CONFIG_SSTV_SAVE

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
