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

/* Squelch in dBm, per-band RSSI offsets, core/rssi.h */
#define CONFIG_RSSI_CAL

/* Band scope, rtx/OpMode_Scope.cpp */
#define CONFIG_BAND_SCOPE

/* Fox hunt screen, ui_foxhunt.c */
#define CONFIG_FOX_HUNT

/* Beep volume apart from the speaker, platform_setBeepVolume() */
#define CONFIG_BEEP_VOLUME

/* Deviation of the digital modes set in the menu, core/settings.h */
#define CONFIG_DEVIATION_SETTINGS

/* Channel scan, core/scan.h */
#define CONFIG_SCAN

/* A/B sides and dual watch, core/dualwatch.h */
#define CONFIG_DUAL_WATCH

/* M17 extras, docs/specs/m17-extras.md: BERT, destinations, busy wait */
#define CONFIG_M17_BERT
#define CONFIG_M17_DEST
#define CONFIG_M17_BUSY_WAIT
#define CONFIG_M17_IP /* docs/specs/ip-over-m17.md */
#define CONFIG_M17_FAST /* docs/specs/m17-fast.md */

/*
 * Flash file system (core/fs.h) on NVM area 1, the emulated external flash
 * of platform/drivers/NVM/nvmem_linux.c
 */
#define CONFIG_FLASH_FS
#define CONFIG_FLASH_FS_AREA 1

/* Event log of the overs on the file system, core/eventlog.h */
#define CONFIG_EVENT_LOG

/* Repeater shifts of the band plans, core/bandplan.h */
#define CONFIG_BANDPLAN

/* TX status line and TX timer, ui/default/ui_main.c */
#define CONFIG_TX_STATUS

/* Settings and VFO in /sys/settings.bin, core/settings_file.h */
#define CONFIG_SETTINGS_FILE
#define CONFIG_SETTINGS_INI

/* Voice prompts from /voice/prompts.vpc first, core/voice_data.h */
#define CONFIG_VP_VOLUME

/*
 * Text read aloud with the words of /voice/words.vpw, core/voice_words.h;
 * needs CONFIG_FLASH_FS
 */
#define CONFIG_VOICE_WORDS

/* DMR user database in /db/users.bin, core/userdb.h */
#define CONFIG_USER_DB

/* Codeplug editing on the radio, ui_cpsedit.c */
#define CONFIG_CPS_EDIT

/* Waypoints of the GPS screen, core/waypoints.h; needs CONFIG_FLASH_FS */
#define CONFIG_WAYPOINTS

/* Trip computer of the GPS screen, core/gps_trip.h */
#define CONFIG_GPS_TRIP
#define CONFIG_GPS_SKY /* Satellites page: docs/specs/comfort.md */

/* Main menu > Files, ui_files.c; needs CONFIG_FLASH_FS */
#define CONFIG_FILE_BROWSER

/* Any mode on a channel; needs CONFIG_HOSTLINK, CONFIG_VOICE_RECORDER */
#define CONFIG_RX_ALL

/* Modem of a hotspot program, docs/specs/mmdvm.md; needs CONFIG_PARROT */
#define CONFIG_HOTSPOT

/* File transfer between radios, core/xfer.h; needs CONFIG_FILE_BROWSER */
#define CONFIG_FILE_TRANSFER
#define CONFIG_PIN_LOCK
#define CONFIG_STANDBY
#define CONFIG_RX_SAVE

/* Voice recorder, core/recorder.h; needs CONFIG_FLASH_FS */
#define CONFIG_VOICE_RECORDER

/* FM TX through the MCU (rec_fmTx), to /tmp/tx.raw: core/audio_loop.h */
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

/* Trace of the last events, core/trace.h */
#define CONFIG_TRACE

/* Tools menu: calculator, ciphers, RF calculations, unit conversions */
#define CONFIG_TOOLS
#define CONFIG_GAMES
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
#define CONFIG_TX_LOCK /* Receive only: docs/specs/tx-lock.md */
#define CONFIG_AUTO_TX /* Limit: docs/specs/auto-tx.md */
#define CONFIG_MAP        /* Offline map from a file: docs/specs/map.md */
#define CONFIG_FOX_EAR    /* Fox hunt tone for turning: docs/specs/fox-hunt.md */
#define CONFIG_CONVERTER /* Shown offset: docs/specs/converter.md */
#define CONFIG_TX_IN_MENUS /* docs/specs/tx-everywhere.md */
#define CONFIG_RX_FILTER    /* Equalizer, notch: docs/specs/rx-filter.md */
#define CONFIG_FM_RX_FILTER /* ... on FM voice, needs CONFIG_RX_FILTER */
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

/* Services of the USB network, docs/specs/net-services.md */
#define CONFIG_NET_SERVICES

/* Messenger (ui_messenger.c) and its modes, inbox in /sms/inbox/ */
#define CONFIG_POCSAG
#define CONFIG_SSTV
#define CONFIG_SMS_HISTORY
#define CONFIG_SMS_FILE

/* Receive from the RX audio file, /tmp/baseband.raw: SSTV pictures, saved */
#define CONFIG_DATA_RX
#define CONFIG_RTTY
#define CONFIG_SSTV_RX
#define CONFIG_SSTV_SAVE

#ifdef __cplusplus
}
#endif

#endif /* HWCONFIG_H */
