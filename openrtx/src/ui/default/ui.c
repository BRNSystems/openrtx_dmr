/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The graphical user interface (GUI) works by splitting the screen in
 * horizontal rows, with row height depending on vertical resolution.
 *
 * The general screen layout is composed by an upper status bar at the
 * top of the screen and a lower status bar at the bottom.
 * The central portion of the screen is filled by two big text/number rows
 * And a small row.
 *
 * Below is shown the row height for two common display densities.
 *
 *        160x128 display (MD380)            Recommended font size
 *      ┌─────────────────────────┐
 *      │  top_status_bar (16px)  │  8 pt (11 px) font with 2 px vertical padding
 *      │      top_pad (4px)      │  4 px padding
 *      │      Line 1 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 2 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │                         │
 *      │      Line 3 (40px)      │  16 pt (xx px) font with 6 px vertical padding
 *      │ RSSI+squelch bar (20px) │  20 px
 *      │      bottom_pad (4px)   │  4 px padding
 *      └─────────────────────────┘
 *
 *         128x64 display (GD-77)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      │      top_pad (1px)      │  1 px padding
 *      │      Line 1 (10px)      │  6 pt (9 px) font without vertical padding
 *      │      Line 2 (10px)      │  6 pt (9 px) font with 2 px vertical padding
 *      │      Line 3 (18px)      │  12 pt (xx px) font with 0 px vertical padding
 *      │ RSSI+squelch bar (11px) │  11 px
 *      │      bottom_pad (1px)   │  1 px padding
 *      └─────────────────────────┘
 *
 *         128x48 display (RD-5R)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      ├─────────────────────────┤  1 px line
 *      │      Line 2 (10px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 3 (18px)      │  8 pt (11 px) font with 4 px vertical padding
 *      └─────────────────────────┘
 */

#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include "ui/ui_default.h"
#include "ui/ui_scan.h"
#include "ui/ui_dual.h"
#include "ui/ui_field.h"
#include "rtx/rtx.h"
#include "interfaces/platform.h"
#include "interfaces/display.h"
#include "interfaces/cps_io.h"
#ifdef CONFIG_SCRIPT
#include "core/script_run.h"
#endif
#include "core/callsign_id.h"
#include "core/converter.h"
#include "core/tune_target.h"
#include "core/dmr_call.h"
#include "core/cps_edit.h"
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include <string.h>
#include <strings.h>
#include "core/trace.h"
#include "core/battery.h"
#include "core/position.h"
#include "core/theme_auto.h"
#include "core/input.h"
#include "core/gps.h"
#include "core/utils.h"
#include "core/usb_sound.h"
#include "core/mesh.h"
#include "core/mic_vox.h"
#include "core/dcs.h"
#include "core/tone_search.h"
#include "core/code_squelch.h"
#include "core/roger_beep.h"
#include "core/dtmf_keys.h"
#include "core/freq_trim.h"
#include "core/selcall.h"
#include "core/fm_rxid.h"
#include "protocols/data/same.h"
#include "core/rssi.h"
#include "hwconfig.h"
#include "core/gateway.h"
#include "core/hostlink.h"
#include "core/voicePromptUtils.h"
#include "core/beeps.h"
#ifdef CONFIG_POCSAG
#include "protocols/data/pocsag.h"
#endif
#ifdef CONFIG_RTTY
#include "protocols/data/rtty_sms.h"
#endif
#ifdef CONFIG_SMS_HISTORY
#include "core/msg_contacts.h"
#include "core/msg_crypt.h"
#endif
#ifdef CONFIG_CW
#include "protocols/data/cw.h"
#include "protocols/data/dtmf.h"
#endif
#ifdef CONFIG_FLASH_FS
#include "core/log.h"
#endif
#ifdef CONFIG_VOICE_RECORDER
#include "core/settings_table.h"
#endif
#ifdef CONFIG_SSTV
#include "protocols/data/sstv.h"
#endif
#ifdef CONFIG_SSTV_SAVE
#include "core/sstv_file.h"
#include "core/sstv_save.h"
#ifdef CONFIG_SETTINGS_INI
#include "core/codeplug_csv.h"
#include "core/usb_sync.h"
#endif
#endif
#ifdef CONFIG_BANDPLAN
#include "core/bandplan.h"
#endif
#ifdef CONFIG_NET_CLIENTS
#include "ui/ui_netclient.h"
#endif
#ifdef CONFIG_NET_TOOLS
#include "core/dmr_net.h"
#ifdef CONFIG_NET_SERVICES
#include "core/remote_status.h"
#endif
#endif
#ifdef CONFIG_EVENT_LOG
#include "core/eventlog.h"
#endif
#ifdef CONFIG_USB_MTP
#include "interfaces/usb_files.h"
#include "interfaces/usb_net.h"
#endif
#ifdef CONFIG_FILE_BROWSER
#include "core/fs.h"
#include "core/net_address.h"
#include "core/netcard.h"
#endif
#ifdef CONFIG_OOK
#include <errno.h>
#include "core/ook_presets.h"
#include "core/ook_rx.h"
#endif
#if defined(CONFIG_POCSAG) && defined(CONFIG_DATA_RX)
#include "core/pocsag_rx.h"
#endif
#ifdef CONFIG_SCREENSHOT
#include "core/file_job.h"
#include "core/screenshot.h"
#endif
#ifdef CONFIG_APRS
#include "protocols/data/aprs.h"
#endif

// The messenger's text for these modes goes in state.messengerText
#if (defined(CONFIG_POCSAG)                                   \
     && (POCSAG_MAX_MESSAGE_LENGTH > MESSENGER_TEXT_MAX))     \
    || (defined(CONFIG_RTTY)                                  \
        && (RTTY_SMS_TEXT_MAX > MESSENGER_TEXT_MAX))          \
    || (defined(CONFIG_CW) && (CW_MAX_TEXT_LENGTH > MESSENGER_TEXT_MAX)) \
    || (defined(CONFIG_APRS)                                  \
        && (APRS_MESSAGE_MAX_LENGTH > MESSENGER_TEXT_MAX))
#error A messenger text does not fit in state.messengerText
#endif

#if defined(CONFIG_OOK) || defined(CONFIG_CW)
#define PULSE_PA_LEAD_STEP_MS 100U
#define PULSE_PA_LEAD_MAX_MS  5000U
#endif

#define SQUELCH_SHOW_MS 2000 ///< Squelch on the mode line after a change.

#ifdef CONFIG_DEVIATION_SETTINGS
/*
 * Deviations to test, picked with the keys 1 to 5; the arrows step by
 * DEVIATION_FINE_HZ, by DEVIATION_STEP_HZ with # held. The first of each is
 * the default.
 */
#define DEVIATION_FINE_HZ 10U
#define DEVIATION_STEP_HZ 100U
#define DEVIATION_VARIANTS 5U
static const uint16_t m17Deviations[DEVIATION_VARIANTS] = {
    2400, 2200, 2600, 2000, 2800,
};
static const uint16_t ysfDeviations[DEVIATION_VARIANTS] = {
    2700, 1800, 2400, 3000, 2000,
};
static const uint16_t dmrDeviations[DEVIATION_VARIANTS] = {
    1944, 1800, 2100, 1700, 2300,
};
#endif

/*
 * Modes the macro menu key 5 cycles through, in order, then back to the
 * first.
 */
static const uint8_t cycleModes[] = {
    OPMODE_FM,
#ifdef CONFIG_CW
    OPMODE_CW,
#endif
#ifdef CONFIG_SSTV
    OPMODE_SSTV,
#endif
#ifdef CONFIG_RTTY
    OPMODE_RTTY,
#endif
#ifdef CONFIG_POCSAG
    OPMODE_POCSAG,
#endif
#ifdef CONFIG_OOK
    OPMODE_OOK,
#endif
#ifdef CONFIG_APRS
    OPMODE_APRS,
#endif
#ifdef CONFIG_M17
    OPMODE_M17,
#endif
#ifdef CONFIG_DMR
    OPMODE_DMR,
    OPMODE_DMR2,
#endif
#ifdef CONFIG_YSF
    OPMODE_YSF,
#endif
#ifdef CONFIG_NXDN
    OPMODE_NXDN,
#endif
#ifdef CONFIG_DSTAR
    OPMODE_DSTAR,
#endif
#ifdef CONFIG_P25
    OPMODE_P25,
#endif
#ifdef CONFIG_SONDE
    OPMODE_SONDE,
#endif
};

/*
 * Mode after a given one in cycleModes, the first for a mode not in it.
 */
static uint8_t _ui_nextMode(const uint8_t mode)
{
    for (size_t i = 0; i < ARRAY_SIZE(cycleModes); i++) {
        if (cycleModes[i] == mode)
            return cycleModes[(i + 1) % ARRAY_SIZE(cycleModes)];
    }

    return cycleModes[0];
}

#ifdef CONFIG_DMR
/*
 * Whether the cycle, from FM, has gone through DMR to reach a mode. Entering
 * DMR gives the channel the DMR defaults, in the union the FM tones share.
 */
static bool _ui_cyclePastDmr(const uint8_t mode)
{
    bool pastDmr = false;

    for (size_t i = 0; i < ARRAY_SIZE(cycleModes); i++) {
        if (cycleModes[i] == OPMODE_DMR)
            pastDmr = true;
        if (cycleModes[i] == mode)
            return pastDmr;
    }

    return false;
}
#endif

/* UI main screen functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBackground();
extern void _ui_drawMainTop(ui_state_t* ui_state);
extern void _ui_drawVFOMiddle();
extern void _ui_drawMEMMiddle();
extern void _ui_drawVFOBottom();
extern void _ui_drawMEMBottom();
extern void _ui_drawMainVFO(ui_state_t* ui_state);
extern void _ui_drawMainVFOInput(ui_state_t* ui_state);
extern void _ui_drawMainMEM(ui_state_t* ui_state);
/* UI menu functions, their implementation is in "ui_menu.c" */
extern void _ui_drawMenuTop(ui_state_t* ui_state);
extern void _ui_drawMenuBank(ui_state_t* ui_state);
extern void _ui_drawMenuChannel(ui_state_t* ui_state);
extern void _ui_drawMenuContacts(ui_state_t* ui_state);
#ifdef CONFIG_GPS
extern void _ui_drawMenuGPS(ui_state_t* ui_state);
extern void _ui_drawSettingsGPS(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsAccessibility(ui_state_t* ui_state);
extern void _ui_drawMenuSettings(ui_state_t* ui_state);
extern void _ui_drawMenuBackupRestore(ui_state_t* ui_state);
extern void _ui_drawMenuBackup(ui_state_t* ui_state);
extern void _ui_drawMenuRestore(ui_state_t* ui_state);
extern void _ui_drawMenuInfo(ui_state_t* ui_state);
extern void _ui_drawMenuAbout(ui_state_t* ui_state);
#ifdef CONFIG_RTC
extern void _ui_drawSettingsTimeDate();
extern void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsDisplay(ui_state_t* ui_state);
extern void _ui_drawSettingsM17(ui_state_t* ui_state);
#ifdef CONFIG_RTTY
extern void _ui_drawSettingsRTTY(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsFM(ui_state_t* ui_state);
#ifdef CONFIG_DMR
extern void _ui_drawSettingsDMR(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsVoicePrompts(ui_state_t* ui_state);
extern void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state);
extern void _ui_drawSettingsBootloader(const ui_state_t *ui_state);
#ifdef CONFIG_USB_MTP
extern void _ui_drawSettingsUsbFiles(void);
extern void _ui_drawUsbSyncNotice(void);
#endif
extern void _ui_drawSettingsRadio(ui_state_t* ui_state);
extern bool _ui_drawMacroMenu(ui_state_t* ui_state);
extern void _ui_reset_menu_anouncement_tracking();
// TODO: get these from ui strings / currentLanguage
const char *const menu_items[] =
{
    "Banks",
    "Channels",
    "Contacts",
#ifdef CONFIG_SMS_HISTORY
    "Messages",
#endif
#ifdef CONFIG_GPS
    "GPS",
#endif
#ifdef CONFIG_BAND_SCOPE
    "Scope",
#endif
#ifdef CONFIG_FOX_HUNT
    "Fox hunt",
#endif
#ifdef CONFIG_EVENT_LOG
    "Last heard",
#endif
#ifdef CONFIG_APRS
    "APRS",
#endif
#ifdef CONFIG_VOICE_RECORDER
    "Recorder",
#endif
#ifdef CONFIG_FILE_BROWSER
    "Files",
#endif
#ifdef CONFIG_USB_MTP
    "USB Files",
#endif
#ifdef CONFIG_USB_NET
    "USB Network",
#endif
#ifdef CONFIG_TOOLS
    "Tools",
#endif
#ifdef CONFIG_GAMES
    "Games",
#endif
    "Settings",
    "Info",
    "About",
    "Help",
};

const char *const settings_items[] =
{
    "Display",
#ifdef CONFIG_RTC
    "Time & Date",
#endif
#ifdef CONFIG_GPS
    "GPS",
#endif
    "Radio",
    "FM",
#ifdef CONFIG_SELCALL
    "Selcall",
#endif
#ifdef CONFIG_DMR
    "DMR",
    "DMR Extras",
#endif
#ifdef CONFIG_M17
    "M17",
#endif
#ifdef CONFIG_YSF
    "System Fusion",
#endif
#ifdef CONFIG_NXDN
    "NXDN",
#endif
#ifdef CONFIG_DSTAR
    "D-STAR",
#endif
#ifdef CONFIG_RX_ALL
    "All modes",
#endif
#ifdef CONFIG_RTTY
    "RTTY",
#endif
#ifdef CONFIG_POCSAG
    "POCSAG",
#endif
#ifdef CONFIG_CW
    "CW",
#endif
#if defined(CONFIG_SSTV) && !defined(CONFIG_SMS_HISTORY)
    "SSTV Source",
#endif
#ifdef CONFIG_OOK
    "OOK Remotes",
#endif
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
    "Scope & Fox",
#endif
#ifdef CONFIG_VOICE_RECORDER
    "Recorder",
#endif
#ifdef CONFIG_APRS
    "APRS",
#endif
#ifdef CONFIG_PIN_LOCK
    "Security",
#endif
    "Accessibility",
    "Save Settings",
    "Default Settings",
#ifdef CONFIG_BOOTLOADER_ENTRY
    "Bootloader",
#endif
};

const char *const display_items[] =
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    "Brightness",
#endif
#ifdef CONFIG_SCREEN_CONTRAST
    "Contrast",
#endif
    "Timer",
    "Battery Icon",
    "S-meter S9",
#ifdef UI_LARGE_HOME
    "Home screen",
#endif
    "Boot screen",
#ifdef CONFIG_BOOT_PICTURE
    "Boot time",
#endif
    "Menu memory",
#ifdef CONFIG_FILE_BROWSER
    "Text scroll",
#endif
    "Battery trim",
#ifdef CONFIG_PIX_FMT_RGB565
    "Theme",
#ifdef CONFIG_THEME_AUTO
    "Night theme on",
    "Night theme",
    "Night from",
    "Night to",
#endif
    "Bg colour",
    "Text colour",
    "Dim colour",
    "Accent colour",
    "Select colour",
    "Warn colour",
    "Bar colour",
    "Good colour",
    "Grid colour",
#endif
};

#ifdef CONFIG_GPS
const char *const settings_gps_items[] =
{
    "GPS Enabled",
#ifdef CONFIG_RTC
    "GPS Set Time",
    "UTC Timezone",
#endif
    "Format",
    "Trip bearing",
#ifdef CONFIG_FLASH_FS
    "Track log",
    "Signal log",
#endif
};
#endif

const char *const settings_radio_items[] =
{
    "Offset",
    "Direction",
    "Step",
#ifdef CONFIG_FREQ_TRIM
    "Frequency trim",
#endif
#ifdef CONFIG_MASTER_TX_POWER
    "TX Power Level",
    "Custom APC",
    "Low pwr trim",
#endif
#if defined(CONFIG_OOK) || defined(CONFIG_CW)
    "Pulse PA Hold",
    "Pulse PA Lead",
#endif
#ifdef CONFIG_DEVIATION_SETTINGS
    "M17 Deviation",
    "YSF Deviation",
    "DMR Deviation",
#endif
#ifdef CONFIG_CHIP_MODEM
#ifndef CONFIG_CHIP_MODEM_ONLY
    "Dbg Modem Path",
#endif
    "Dbg RX Inv VHF",
    "Dbg RX Inv UHF",
    "Dbg TX Invert",
    "Dbg RX Gain",
    "Dbg Idle Syms",
    "Dbg Dibits",
    "Dbg IRQ Timeout",
#endif
#ifdef CONFIG_SCAN
    "Scan resume",
    "Scan hang",
    "Scan dwell",
    "Scan low",
    "Scan high",
    "Scan PTT",
    "Scan prio.",
    "Prio. time",
    "Prio. on stop",
    "Scan guard",
    "Listen FM",
    "Listen tone",
    "Listen DMR",
    "Listen M17",
    "Listen YSF",
    "Scan delete",
    "Scan list",
#endif
#ifdef CONFIG_DUAL_WATCH
    "Dual watch",
    "DW mode",
    "DW quiet",
    "DW interval",
    "DW hold",
    "DW settle",
    "DW alert",
    "DW PTT",
    "DW list",
    "DW look at",
#endif
#ifdef CONFIG_FLASH_FS
    "Log During RX",
    "Log Period",
    "Log Level",
    "Log Buffer",
#endif
#ifdef CONFIG_YSF
    "YSF Preamble",
#endif
#ifdef CONFIG_USB_MTP
    "USB Files",
    "USB Files End",
#endif
#ifdef CONFIG_BANDPLAN
    "Shift Region",
    "Auto Shift",
#endif
#ifdef CONFIG_TX_STATUS
    "TX Status",
    "TX Timer",
    "Timer ends TX",
    "Timer alert",
    "PTT toggle",
#endif
#ifdef CONFIG_EVENT_LOG
    "Event Log",
#endif
#ifdef CONFIG_SCREENSHOT
    "Screenshot",
#endif
#ifdef CONFIG_FILE_TRANSFER
    "File receive",
    "Group spare",
    "After a break",
#endif
#ifdef CONFIG_TX_IN_MENUS
    "PTT in menus",
    "TX without PTT",
#endif
#ifdef CONFIG_MIC_COMP
    "Mic compressor",
#endif
};

#ifdef CONFIG_RTTY
const char *const settings_rtty_items[] =
{
    "SMS Mode",
    "SMS Source ID",
    "SMS Destination ID",
};
#endif

#ifdef CONFIG_POCSAG
const char *const settings_pocsag_items[] =
{
    "Destination RIC",
    "Baud Rate",
    "Own RIC",
#ifdef CONFIG_DATA_RX
#ifndef CONFIG_RX_TAP_I2S
    "Pagers",
#endif
    "RIC filter",
    "Received",
    "Save pages",
    "Merge copies",
#endif
#ifdef CONFIG_TX_FREQ_SHIFT
    "TX shift",
#endif
};
#endif

#ifdef CONFIG_OOK
const char *const ook_profile_edit_items[] =
{
    "Name",
    "Protocol",
    "Code",
    "Argument",
    "Extra",
    "Pulse us",
    "Repeats",
    "TX freq",
    "Save Profile",
    "Delete",
};
#endif

#ifdef CONFIG_CW
const char *const settings_cw_items[] =
{
    "Speed WPM",
    "Keying Mode",
};
#endif

const char *const settings_m17_items[] =
{
    "Callsign",
    "Meta Txt",
    "CAN",
    "CAN RX Check",
#ifdef CONFIG_M17_DEST
    "Destinations",
    "Cmd Send",
    "Cmd Length",
#endif
#ifdef CONFIG_M17_BERT
    "BERT",
#endif
#ifdef CONFIG_M17_BUSY_WAIT
    "Busy Wait",
#endif
#ifdef CONFIG_M17_FAST
    "IP Speed",
    "Preamble",
#endif
};

#ifdef CONFIG_DMR
const char *const settings_dmr_items[] =
{
    "DMR ID",
    "TG filter",
    "Any CC",
    "Mic gain",
#ifdef CONFIG_TX_FREQ_SHIFT
    "TX shift",
#endif
};
#endif

const char *const settings_fm_items[] =
{
    "CTCSS Tone",
    "CTCSS En.",
#ifdef CONFIG_TONE_SEARCH
    "Tone search",
    "Search for",
    "Search sets",
#endif
#ifdef CONFIG_TONE_TAIL
    "Tone tail",
    "Tail time",
    "DCS tail",
#endif
#ifdef CONFIG_ROGER_BEEP
    "Roger beep",
#endif
    "Sql hyst.",
#ifdef CONFIG_NOISE_SQUELCH
    "Sql type",
    "Noise sql",
#endif
#ifdef CONFIG_RSSI_CAL
    "Auto sql",
    "Auto margin",
    "Sql step",
#endif
#ifdef CONFIG_FM_MIC_GAIN
    "Mic gain",
#endif
#ifdef CONFIG_USB_SOUND
    "USB sound",
    "USB TX",
    "USB VOX",
    "USB spk",
    "USB 48k",
#endif
#ifdef CONFIG_MIC_VOX
    "VOX (TX)",
    "VOX hang",
#endif
#ifdef CONFIG_FM_ADMIT
    "When busy",
#endif
#ifdef CONFIG_DTMF_KEYS
    "DTMF keys",
#endif
};

const char *const settings_accessibility_items[] =
{
    "Macro Latch",
    "Voice",
    "Phonetic",
    "Long press",
    "F1 short",
    "F1 long",
    "Volume lock",
#ifdef CONFIG_CHANNEL_TOOLS
    "Channel digits",
#endif
#ifdef CONFIG_BATTERY_WARN
    "Battery beep",
#endif
#ifdef CONFIG_VOLUME_GAIN
    "Volume steps",
    "Volume range",
    "Volume low half",
#endif
};

const char *const backup_restore_items[] =
{
    "Backup",
    "Restore"
};

const char *const info_items[] =
{
    "",
    "Built",
    "Bat. Voltage",
    "Bat. Charge",
    "RSSI",
    "Used heap",
    "Band",
    "VHF",
    "UHF",
    "Hw Version",
#ifdef PLATFORM_TTWRPLUS
    "Radio",
    "Radio FW",
#endif
};

const char *const authors[] =
{
    "Niccolo' IU2KIN",
    "Silvano IU2KWO",
    "Federico IU2NUO",
    "Fred IU2NRO",
    "Joseph VK7JS",
    "Morgan ON4MOD",
    "Marco DM4RCO"
};

static const char *symbols_ITU_T_E161[] =
{
    " 0",
    ",.?1",
    "abc2ABC",
    "def3DEF",
    "ghi4GHI",
    "jkl5JKL",
    "mno6MNO",
    "pqrs7PQRS",
    "tuv8TUV",
    "wxyz9WXYZ",
    "-/*",
    "#"
};

static const char *symbols_ITU_T_E161_callsign[] =
{
    "0 ",
    "1",
    "ABC2",
    "DEF3",
    "GHI4",
    "JKL5",
    "MNO6",
    "PQRS7",
    "TUV8",
    "WXYZ9",
    "-/",
    ""
};

// Calculate number of menu entries
const uint8_t menu_num = sizeof(menu_items)/sizeof(menu_items[0]);
const uint8_t settings_num = sizeof(settings_items)/sizeof(settings_items[0]);
const uint8_t display_num = sizeof(display_items)/sizeof(display_items[0]);
#ifdef CONFIG_GPS
const uint8_t settings_gps_num = sizeof(settings_gps_items)/sizeof(settings_gps_items[0]);
#endif
const uint8_t settings_radio_num = sizeof(settings_radio_items)/sizeof(settings_radio_items[0]);

/*
 * Sections of Settings > Radio, each a list of enum settingsRadioItems
 * entries, in the order shown (user, 2026-12-24: one long list was hard to
 * find things in).
 */
static const uint8_t radioTxItems[] = {
    R_OFFSET,
    R_DIRECTION,
    R_STEP,
#ifdef CONFIG_BANDPLAN
    R_SHIFT_REGION,
    R_SHIFT_AUTO,
#endif
#ifdef CONFIG_MASTER_TX_POWER
    R_TX_POWER,
    R_TX_POWER_CUSTOM,
    R_TX_LOW_TRIM,
#endif
#if defined(CONFIG_OOK) || defined(CONFIG_CW)
    R_PULSE_PA_HOLD,
    R_PULSE_PA_LEAD,
#endif
#ifdef CONFIG_FREQ_TRIM
    R_FREQ_TRIM,
#endif
#ifdef CONFIG_TX_STATUS
    R_TX_STATUS,
    R_TX_TIMER,
    R_TX_TIMER_END,
    R_TOT_ALERT,
    R_PTT_TOGGLE,
#endif
#ifdef CONFIG_TX_IN_MENUS
    R_TX_IN_MENUS,
    R_TX_OWN,
#endif
#ifdef CONFIG_MIC_COMP
    R_MIC_COMP,
#endif
};

#ifdef CONFIG_SCAN
static const uint8_t radioScanItems[] = {
    R_SCAN_RESUME,
    R_SCAN_HANG,
    R_SCAN_DWELL,
    R_SCAN_LOWER,
    R_SCAN_UPPER,
    R_SCAN_PTT,
    R_SCAN_PRIORITY,
    R_SCAN_PRIORITY_TIME,
    R_SCAN_PRIORITY_ON_STOP,
    R_SCAN_GUARD,
    R_SCAN_LISTEN_FM,
    R_SCAN_LISTEN_TONE,
    R_SCAN_LISTEN_DMR,
    R_SCAN_LISTEN_M17,
    R_SCAN_LISTEN_YSF,
    R_SCAN_DELETE,
    R_SCAN_LIST,
};
#endif

#ifdef CONFIG_DUAL_WATCH
static const uint8_t radioDualItems[] = {
    R_DUAL_WATCH,
    R_DUAL_MODE,
    R_DUAL_QUIET,
    R_DUAL_INTERVAL,
    R_DUAL_HANG,
    R_DUAL_GUARD,
    R_DUAL_ALERT,
    R_DUAL_PTT,
    R_DUAL_LIST,
    R_DUAL_ROUND,
};
#endif

#if defined(CONFIG_FLASH_FS) || defined(CONFIG_EVENT_LOG)
static const uint8_t radioLogItems[] = {
#ifdef CONFIG_EVENT_LOG
    R_EVENT_LOG,
#endif
#ifdef CONFIG_FLASH_FS
    R_LOG_FLUSH_RX,
    R_LOG_PERIOD,
    R_LOG_LEVEL,
    R_LOG_RING,
#endif
};
#endif

#if defined(CONFIG_USB_MTP) || defined(CONFIG_SCREENSHOT)
static const uint8_t radioStorageItems[] = {
#ifdef CONFIG_USB_MTP
    R_USB_FILES,
    R_USB_FILES_END,
#endif
#ifdef CONFIG_SCREENSHOT
    R_SCREENSHOT_KEY,
#endif
};
#endif

#ifdef CONFIG_FILE_TRANSFER
static const uint8_t radioTransferItems[] = {
    R_FILE_RX,
    R_SHARE_SPARE,
    R_FILE_RETRY,
};
#endif

#if defined(CONFIG_DEVIATION_SETTINGS) || defined(CONFIG_CHIP_MODEM) \
    || defined(CONFIG_YSF)
static const uint8_t radioModemItems[] = {
#ifdef CONFIG_DEVIATION_SETTINGS
    R_M17_DEVIATION,
    R_YSF_DEVIATION,
    R_DMR_DEVIATION,
#endif
#ifdef CONFIG_YSF
    R_YSF_PREAMBLE,
#endif
#ifdef CONFIG_CHIP_MODEM
#ifndef CONFIG_CHIP_MODEM_ONLY
    R_CHIP_PATH,
#endif
    R_CHIP_RX_INV_VHF,
    R_CHIP_RX_INV_UHF,
    R_CHIP_TX_INVERT,
    R_CHIP_RX_GAIN,
    R_CHIP_IDLE,
    R_CHIP_DIBITS,
    R_CHIP_TIMEOUT,
#endif
};
#endif

static const struct {
    const char *name;
    const uint8_t *items;
    uint8_t count;
} radioSections[] = {
    { "TX & shift", radioTxItems, ARRAY_SIZE(radioTxItems) },
#ifdef CONFIG_SCAN
    { "Scan", radioScanItems, ARRAY_SIZE(radioScanItems) },
#endif
#ifdef CONFIG_DUAL_WATCH
    { "Dual watch", radioDualItems, ARRAY_SIZE(radioDualItems) },
#endif
#if defined(CONFIG_FLASH_FS) || defined(CONFIG_EVENT_LOG)
    { "Logging", radioLogItems, ARRAY_SIZE(radioLogItems) },
#endif
#if defined(CONFIG_USB_MTP) || defined(CONFIG_SCREENSHOT)
    { "USB & screen", radioStorageItems, ARRAY_SIZE(radioStorageItems) },
#endif
#ifdef CONFIG_FILE_TRANSFER
    { "File transfer", radioTransferItems, ARRAY_SIZE(radioTransferItems) },
#endif
#if defined(CONFIG_DEVIATION_SETTINGS) || defined(CONFIG_CHIP_MODEM) \
    || defined(CONFIG_YSF)
    { "Modem & debug", radioModemItems, ARRAY_SIZE(radioModemItems) },
#endif
};

uint8_t _ui_radioCount(const ui_state_t *ui_state)
{
    if (ui_state->radio_section >= ARRAY_SIZE(radioSections))
        return ARRAY_SIZE(radioSections);

    return radioSections[ui_state->radio_section].count;
}

uint8_t _ui_radioItem(const ui_state_t *ui_state, const uint8_t index)
{
    return radioSections[ui_state->radio_section].items[index];
}

const char *_ui_radioSectionName(const uint8_t index)
{
    return (index < ARRAY_SIZE(radioSections)) ? radioSections[index].name
                                               : NULL;
}
#ifdef CONFIG_RTTY
const uint8_t settings_rtty_num = sizeof(settings_rtty_items)/sizeof(settings_rtty_items[0]);
#endif
#ifdef CONFIG_POCSAG
const uint8_t settings_pocsag_num = sizeof(settings_pocsag_items) /
                                    sizeof(settings_pocsag_items[0]);
#endif
#ifdef CONFIG_OOK
const uint8_t ook_profile_edit_num = sizeof(ook_profile_edit_items) /
                                     sizeof(ook_profile_edit_items[0]);
#endif
#ifdef CONFIG_CW
const uint8_t settings_cw_num = sizeof(settings_cw_items) /
                                sizeof(settings_cw_items[0]);
#endif
#ifdef CONFIG_M17
const uint8_t settings_m17_num = sizeof(settings_m17_items)/sizeof(settings_m17_items[0]);
#endif
#ifdef CONFIG_DMR
const uint8_t settings_dmr_num = sizeof(settings_dmr_items)/sizeof(settings_dmr_items[0]);
#endif
const uint8_t settings_fm_num = sizeof(settings_fm_items) / sizeof(settings_fm_items[0]);
const uint8_t settings_accessibility_num = sizeof(settings_accessibility_items)/sizeof(settings_accessibility_items[0]);
const uint8_t backup_restore_num = sizeof(backup_restore_items)/sizeof(backup_restore_items[0]);
const uint8_t info_num = sizeof(info_items)/sizeof(info_items[0]);
const uint8_t author_num = sizeof(authors)/sizeof(authors[0]);

layout_t layout;
state_t last_state;
bool macro_latched;
static ui_state_t ui_state;
static bool macro_menu = false;
#ifdef CONFIG_TX_IN_MENUS
#define TX_MARK_WIDTH (CONFIG_SCREEN_WIDTH / 6) ///< Of the mark of TX.
static bool txMarked = false; ///< The mark is on the screen.
#endif
#ifdef CONFIG_TX_LOCK
static bool txRefused = false; ///< PTT with tx_lock on: the notice is shown.
#endif
static bool layout_ready = false;
static bool redraw_needed = true;

/*
 * The theme due: at night the one of the night. Looked at each minute, or when
 * a setting it depends on changed.
 */
static uint8_t themeDue(const state_t *now)
{
#ifdef CONFIG_THEME_AUTO
    static uint32_t seen;
    static bool night;
    const settings_t *s = &now->settings;
    const uint32_t clock = (now->time.year < 25)
                             ? 0 : datetime_toSeconds(&now->time);
    const uint32_t key = ((clock / 60U) << 12) ^ (s->nightMode << 10)
                       ^ (s->nightFrom << 5) ^ s->nightTo ^ 1U;

    if (key != seen) {
        struct position pos;
        position_get(&pos, &now->gps_data, s);
        seen = key;
        night = themeAuto_isNight(s, &pos, clock);
        redraw_needed = true;
    }
    if (night)
        return s->nightTheme;
#endif

    return now->settings.theme;
}

#ifdef CONFIG_GPS
/*
 * Enter on the GPS screen: a short press puts the trip start at the
 * position, a long press clears it.
 */
static void _ui_gpsTripKey(const bool longPress)
{
#ifdef CONFIG_WAYPOINTS
    ui_state.tripName[0] = '\0';
#endif
    if (longPress) {
        ui_state.tripSet = false;
        return;
    }

    if (gps_hasPosition(&state.gps_data) == false)
        return;

    ui_state.tripLat = state.gps_data.latitude;
    ui_state.tripLon = state.gps_data.longitude;
    ui_state.tripSet = true;
}
#endif

#define MENU_MEMORY_DEPTH 8 ///< Menu levels remembered on the way down.

/**
 * A menu level passed on the way down, and the entry it was left from.
 */
struct menuLevel {
    uint8_t screen;   ///< enum uiScreen.
    uint8_t selected; ///< Its menu_selected.
};

static struct menuLevel menuLevels[MENU_MEMORY_DEPTH];
static uint8_t menuDepth;

static bool standby = false;
static long long last_event_tick = 0;
#ifdef CONFIG_PIN_LOCK
static long long lastUseTick = 0; ///< Last key or PTT, for the key lock.
#endif
#ifdef CONFIG_SMS_HISTORY
/*
 * Messages received or sent, on the heap until the UI thread stores them
 * after the FSM ran. One FSM run handles one event: a send or a receive.
 */
#define SMS_PENDING 2U

/**
 * A message to store.
 */
struct pendingSms {
    uint32_t generation; ///< smsRxGeneration of a received one, else 0.
    struct sms_history_entry entry;
};

static struct pendingSms *pendingSms[SMS_PENDING];
static uint32_t lastSmsGeneration;
#endif
#ifdef CONFIG_RTTY
static uint8_t lastRttySmsSent; // rtxStatus_t rttySmsSent seen last
#endif
#ifdef CONFIG_APRS
static uint32_t lastAprsHeardGeneration; // rtxStatus_t aprsHeardGeneration
#endif

// UI event queue
static uint8_t evQueue_rdPos;
static uint8_t evQueue_wrPos;
static event_t evQueue[MAX_NUM_EVENTS];


static void _ui_calculateLayout(layout_t *layout)
{
    // Horizontal line height
    static const uint16_t hline_h = 1;
    // Compensate for fonts printing below the start position
    static const uint16_t text_v_offset = 1;

    // Calculate UI layout depending on vertical resolution
    // Tytera MD380, MD-UV380
    #if CONFIG_SCREEN_HEIGHT > 127

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 16;
    static const uint16_t top_pad = 4;
    static const uint16_t line1_h = 20;
    static const uint16_t line2_h = 20;
    static const uint16_t line3_h = 20;
    static const uint16_t line3_large_h = 40;
    static const uint16_t line4_h = 20;
    static const uint16_t menu_h = 16;
    static const uint16_t bottom_h = 23;
    static const uint16_t bottom_pad = top_pad;
    static const uint16_t status_v_pad = 2;
    static const uint16_t small_line_v_pad = 2;
    static const uint16_t big_line_v_pad = 6;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 8 pt
    static const fontSize_t   top_font = FONT_SIZE_8PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_8PT;
    // Text line font: 8 pt
    static const fontSize_t line1_font = FONT_SIZE_8PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line2_font = FONT_SIZE_8PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line3_font = FONT_SIZE_8PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line4_font = FONT_SIZE_8PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_8PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Frequency line font: 16 pt
    static const fontSize_t line3_large_font = FONT_SIZE_16PT;
    // Bottom bar font: 8 pt
    static const fontSize_t bottom_font = FONT_SIZE_8PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_12PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_8PT;

    // Radioddity GD-77
    #elif CONFIG_SCREEN_HEIGHT > 63

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 10;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 16;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 15;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 5, 8, 8 pt
    static const fontSize_t line1_font = FONT_SIZE_6PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_10PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Bottom bar font: 6 pt
    static const fontSize_t bottom_font = FONT_SIZE_6PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;

    // Radioddity RD-5R
    #elif CONFIG_SCREEN_HEIGHT > 47

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 0;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 18;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 0;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 16, 16
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_12PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Not present on this resolution
    static const fontSize_t line1_font = 0;
    static const fontSize_t bottom_font = 0;

    #else
    #error Unsupported vertical resolution!
    #endif

    // Calculate printing positions
    static const uint16_t top_pos   = top_h - status_v_pad - text_v_offset;
    static const uint16_t line1_pos = top_h + top_pad + line1_h - small_line_v_pad - text_v_offset;
    static const uint16_t line2_pos = top_h + top_pad + line1_h + line2_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_pos = top_h + top_pad + line1_h + line2_h + line3_h - small_line_v_pad - text_v_offset;
    static const uint16_t line4_pos = top_h + top_pad + line1_h + line2_h + line3_h + line4_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_large_pos = top_h + top_pad + line1_h + line2_h + line3_large_h - big_line_v_pad - text_v_offset;
    static const uint16_t bottom_pos = CONFIG_SCREEN_HEIGHT - bottom_pad - status_v_pad - text_v_offset;

    layout_t new_layout =
    {
        hline_h,
        top_h,
        line1_h,
        line2_h,
        line3_h,
        line3_large_h,
        line4_h,
        menu_h,
        bottom_h,
        bottom_pad,
        status_v_pad,
        horizontal_pad,
        text_v_offset,
        {horizontal_pad, top_pos},
        {horizontal_pad, line1_pos},
        {horizontal_pad, line2_pos},
        {horizontal_pad, line3_pos},
        {horizontal_pad, line3_large_pos},
        {horizontal_pad, line4_pos},
        {horizontal_pad, bottom_pos},
        top_font,
        top_symbol_size,
        line1_font,
        line1_symbol_size,
        line2_font,
        line2_symbol_size,
        line3_font,
        line3_symbol_size,
        line3_large_font,
        line4_font,
        line4_symbol_size,
        bottom_font,
        input_font,
        menu_font,
        message_font
    };

    memcpy(layout, &new_layout, sizeof(layout_t));
}

static void _ui_drawLowBatteryScreen()
{
    gfx_clearScreen();
    uint16_t bat_width = CONFIG_SCREEN_WIDTH / 2;
    uint16_t bat_height = CONFIG_SCREEN_HEIGHT / 3;
    point_t bat_pos = {CONFIG_SCREEN_WIDTH / 4, CONFIG_SCREEN_HEIGHT / 8};
    gfx_drawBattery(bat_pos, bat_width, bat_height, 10);
    point_t text_pos_1 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3};
    point_t text_pos_2 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3 + 16};

    gfx_print(text_pos_1,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT),
              currentLanguage->forEmergencyUse);
    gfx_print(text_pos_2,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT),
              currentLanguage->pressAnyButton);
}

static freq_t _ui_freq_add_digit(freq_t freq, uint8_t pos, uint8_t number)
{
    freq_t coefficient = 100;
    for(uint8_t i=0; i < FREQ_DIGITS - pos; i++)
    {
        coefficient *= 10;
    }
    return freq += number * coefficient;
}

#ifdef CONFIG_RTC
static void _ui_timedate_add_digit(datetime_t *timedate, uint8_t pos,
                                   uint8_t number)
{
    vp_flush();
    vp_queueInteger(number);
    if (pos == 2 || pos == 4)
        vp_queuePrompt(PROMPT_SLASH);
    // just indicates separation of date and time.
    if (pos==6) // start of time.
        vp_queueString("hh:mm", vpAnnounceCommonSymbols|vpAnnounceLessCommonSymbols);
    if (pos == 8)
        vp_queuePrompt(PROMPT_COLON);
    vp_play();

    switch(pos)
    {
        // Set date
        case 1:
            timedate->date += number * 10;
            break;
        case 2:
            timedate->date += number;
            break;
        // Set month
        case 3:
            timedate->month += number * 10;
            break;
        case 4:
            timedate->month += number;
            break;
        // Set year
        case 5:
            timedate->year += number * 10;
            break;
        case 6:
            timedate->year += number;
            break;
        // Set hour
        case 7:
            timedate->hour += number * 10;
            break;
        case 8:
            timedate->hour += number;
            break;
        // Set minute
        case 9:
            timedate->minute += number * 10;
            break;
        case 10:
            timedate->minute += number;
            break;
    }
}
#endif

bool _ui_freq_check_limits(freq_t freq)
{
    bool valid = false;
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(hwinfo->vhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->vhf_minFreq * 1000000) &&
           freq <= (hwinfo->vhf_maxFreq * 1000000))
        valid = true;
    }
    if(hwinfo->uhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->uhf_minFreq * 1000000) &&
           freq <= (hwinfo->uhf_maxFreq * 1000000))
        valid = true;
    }
    return valid;
}

#ifdef CONFIG_DMR
/*
 * Step the colour code of a DMR channel, wrapping within 0 - 15. Receive and
 * transmit colour codes are kept equal.
 */
static void _ui_stepDmrColorCode(channel_t *channel, const int dir)
{
    uint8_t cc = (channel->dmr.txColorCode + 16 + dir) % 16;
    channel->dmr.rxColorCode = cc;
    channel->dmr.txColorCode = cc;
}
#endif

static bool _ui_channel_valid(channel_t* channel)
{
return _ui_freq_check_limits(channel->rx_frequency) &&
       _ui_freq_check_limits(channel->tx_frequency);
}

#ifdef CONFIG_BANDPLAN
/*
 * TX frequency of the auto shift: the band plan's shift for the RX
 * frequency, simplex outside the repeater sub-bands or where the shift
 * leaves the radio's bands.
 */
static freq_t _ui_autoShiftTx(const freq_t rx)
{
    const freq_t tx = rx + bandplan_shift(rx, state.settings.bandplan_region);

    return _ui_freq_check_limits(tx) ? tx : rx;
}

/*
 * The VFO's RX frequency changed: with the auto shift on, the TX follows.
 */
static void _ui_applyAutoShift(void)
{
    if (state.settings.shift_auto && (state.ui_screen == MAIN_VFO))
        state.channel.tx_frequency =
            _ui_autoShiftTx(state.channel.rx_frequency);
}

/*
 * MONI + 0 in the VFO: simplex, plus, minus, with the band's usual offset,
 * or the one set by hand outside the 2 m and 70 cm bands. A TX frequency
 * outside the radio's bands is refused: the channel goes simplex.
 */
static void _ui_stepShift(bool *sync_rtx, const enum vpQueueFlags flags)
{
    const freq_t rx = state.channel.rx_frequency;
    const freq_t tx = state.channel.tx_frequency;
    const uint8_t dir = bandplan_nextDirection(bandplan_direction(rx, tx));
    uint32_t offset = bandplan_offset(rx, state.settings.bandplan_region);

    if (offset == 0)
        offset = (tx > rx) ? (tx - rx) : (rx - tx);

    const freq_t newTx = bandplan_txFrequency(rx, dir, offset);
    const bool refused = (dir != SHIFT_SIMPLEX)
                      && ((offset == 0) || !_ui_freq_check_limits(newTx));

    state.channel.tx_frequency = refused ? rx : newTx;
    *sync_rtx = true;

    if (refused)
        vp_announceError(flags);
    else
        vp_announceFrequencies(rx, state.channel.tx_frequency, flags);
}
#endif

/*
 * Lock the volume where the knob is now, or give it back to the knob.
 */
static void _ui_toggleVolumeLock(void)
{
    const uint8_t volume = (state.volume != 0) ? state.volume : 1;

    state.settings.volumeLock = (state.settings.volumeLock != 0) ? 0 : volume;
}

#ifdef CONFIG_OOK
static const struct ookPreset ookNewPreset = {
    .remote = {
        .name = "",
        .code = 0U,
        .pulse_us = 350U,
        .repeats = 5U,
        .protocol = OOK_PROTOCOL_EV1527,
        .argument = 0U,
        .extra = 0U,
        .configured = true,
    },
};

/*
 * Entries of the list of presets.
 */
static size_t _ui_ookEntries(void)
{
    size_t entries = ui_state.ook_presets.count + 1U;

#ifdef CONFIG_OOK_RX
    struct ookRxStatus status;
    entries += OOK_RX_ENTRY_NUM;
    if (ookRx_status(&status) == 0)
        entries += status.count;
#endif
    return entries;
}

#ifdef CONFIG_OOK_RX
/*
 * A key on an entry after New preset: 1 if preset was filled from a code
 * heard, 0 if a setting changed, negative for what cannot be sent.
 */
static int _ui_ookRxEnter(const size_t index, struct ookPreset *preset)
{
    struct ookHeard heard;

    if (index == OOK_RX_ENTRY_ON) {
        state.settings.ookRx = !state.settings.ookRx;
        return 0;
    }
    if (index == OOK_RX_ENTRY_LEVEL) {
        state.settings.ookRxLevel = (state.settings.ookRxLevel + 1U)
                                  % (OOK_RX_LEVEL_MAX + 1U);
        return 0;
    }
    if ((ookRx_get(index - OOK_RX_ENTRY_NUM, &heard) < 0)
        || !ookRx_toRemote(&heard.message, &preset->remote))
        return -ENOTSUP;

    char text[OOK_RX_TEXT_SIZE];
    ookMessage_describe(&heard.message, text, sizeof(text));
    sniprintf(preset->remote.name, sizeof(preset->remote.name), "%s", text);
    if (ookPresets_frequencyValid(state.channel.rx_frequency))
        preset->frequency = state.channel.rx_frequency;
    return 1;
}
#endif

/*
 * Make the selected preset of the list the one PTT sends.
 */
static void _ui_ookActivate(bool *sync_rtx)
{
    const struct ookPresets *list = &ui_state.ook_presets;
    const uint8_t selected = state.settings.ook_selected_profile;

    ookPresets_setActive((selected < list->count) ? &list->preset[selected]
                                                  : NULL);
    // It may have a frequency of its own
    *sync_rtx = true;
}

/*
 * Take the typed frequency, MHz with an optional point; 0 for the channel's.
 */
static bool _ui_ookSetFrequency(void)
{
    static const struct cpsField field = { .type = CPS_FIELD_FREQ };
    static const struct cpsBand all = { .min = 0, .max = UINT32_MAX };
    uint32_t hz;

    if ((cpsEdit_parse(&field, ui_state.new_ook_number, &all, 1, &hz) < 0)
        || !ookPresets_frequencyValid(hz))
        return false;

    ui_state.edit_ook_preset.frequency = hz;
    return true;
}

/*
 * Append the decimal point of a frequency being typed, after a digit.
 */
static void _ui_ookTypePoint(void)
{
    if ((ui_state.last_keypress == 0)
        || ((ui_state.input_position + 2U) >= sizeof(ui_state.new_ook_number)))
        return;

    ui_state.input_position++;
    ui_state.new_ook_number[ui_state.input_position] = '.';
    vp_announceInputChar('.');
}

/*
 * Store the preset being edited in the list and the file, and select it.
 */
static int _ui_ookSave(bool *sync_rtx)
{
    struct ookPresets *list = &ui_state.ook_presets;
    const uint8_t index = ui_state.edit_ook_profile_index;

    if (!ookPresets_valid(&ui_state.edit_ook_preset))
        return -EINVAL;

    ui_state.edit_ook_preset.remote.configured = true;
    if (index < list->count) {
        list->preset[index] = ui_state.edit_ook_preset;
    } else {
        const int ret = ookPresets_append(list, &ui_state.edit_ook_preset);
        if (ret < 0)
            return ret;
    }

    state.settings.ook_selected_profile = index;
    _ui_ookActivate(sync_rtx);
    return ookPresets_save(list);
}

/*
 * Remove the preset being edited from the list and the file.
 */
static int _ui_ookDelete(bool *sync_rtx)
{
    struct ookPresets *list = &ui_state.ook_presets;
    const uint8_t index = ui_state.edit_ook_profile_index;

    if (index >= list->count)
        return -ENOENT;

    ookPresets_remove(list, index);
    if (state.settings.ook_selected_profile > index)
        state.settings.ook_selected_profile--;
    else if (state.settings.ook_selected_profile == index)
        state.settings.ook_selected_profile = 0U;
    _ui_ookActivate(sync_rtx);
    return ookPresets_save(list);
}
#endif

#ifdef CONFIG_PIX_FMT_RGB565
/*
 * Step the theme or a custom colour of Settings > Display, wrapping around.
 * Returns false when the entry is neither.
 */
static bool _ui_stepTheme(const uint8_t item, const int8_t dir)
{
    if (item == D_THEME) {
        state.settings.theme = (state.settings.theme + THEME_COUNT + dir)
                               % THEME_COUNT;
        return true;
    }

#ifdef CONFIG_THEME_AUTO
    if ((item >= D_NIGHT) && (item <= D_NIGHT_LAST)) {
        _ui_settingsListChange(SETTING_NIGHT_MODE + item - D_NIGHT, dir > 0);
        return true;
    }
#endif

    if ((item < D_THEME_COLOR) || (item > D_THEME_LAST))
        return false;

    uint8_t *pick = &state.settings.themeCustom[item - D_THEME_COLOR];
    *pick = (*pick + PALETTE_COLORS + dir) % PALETTE_COLORS;
    return true;
}
#endif

static bool _ui_drawDarkOverlay()
{
    point_t origin = {0, 0};
    gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, CONFIG_SCREEN_HEIGHT, theme_color(THEME_BACKGROUND), true);
    return true;
}

#ifdef CONFIG_CPS_EDIT
/*
 * enum cpsKind of the codeplug list on screen.
 */
static uint8_t _ui_listKind(void)
{
    if (state.ui_screen == MENU_CHANNEL)
        return CPS_KIND_CHANNEL;
    if (state.ui_screen == MENU_CONTACTS)
        return CPS_KIND_CONTACT;

    return CPS_KIND_ZONE;
}

/*
 * Down and Enter of a codeplug list with empty slots: Down stops at the
 * last used slot, Enter on an empty channel slot does nothing.
 */
static bool _ui_cpsListOther(const kbd_msg_t msg)
{
    const uint8_t kind = _ui_listKind();
    uint16_t rows = _ui_cpsListEnd(kind);

    if (kind == CPS_KIND_ZONE)
        rows += 1;

    if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        if (((ui_state.menu_selected + 1U) < rows)
            && (ui_state.menu_selected < UINT8_MAX))
            ui_state.menu_selected += 1;
        return true;
    }

    return (msg.keys & KEY_ENTER) && (kind == CPS_KIND_CHANNEL)
        && !cpsEdit_used(kind, ui_state.menu_selected);
}
#endif

bool _ui_tuneVfo(const channel_t *channel, bool *sync_rtx)
{
    channel_t ch = *channel;

    if (!_ui_channel_valid(&ch))
        return false;

    state.channel = ch;
    state.vfo_channel = ch;
    ui_state.last_main_state = MAIN_VFO;
    *sync_rtx = true;
    return true;
}

#ifdef CONFIG_EMCOM
static channel_t *_ui_shownVfo(void);

int _ui_tuneTarget(const char *where, bool *sync_rtx)
{
    int32_t position;
    channel_t *ch = malloc(sizeof(*ch));

    if (ch == NULL)
        return -ENOMEM;

    state_ownChannel();
    int ret = tuneTarget_find(where, state.channel.power, ch, &position);
    if ((ret == 0) && !_ui_channel_valid(ch))
        ret = -ERANGE;

    if ((ret == 0) && (position < 0)) {
        _ui_tuneVfo(ch, sync_rtx);
    } else if (ret == 0) {
        // The VFO is kept when it was in use
        if (_ui_shownVfo() == &state.channel)
            state.vfo_channel = state.channel;
        state.channel = *ch;
        state.channel_index = (uint16_t)position;
        state.bank_enabled = false;
        ui_state.last_main_state = MAIN_MEM;
        *sync_rtx = true;
    }
    if (ret == 0) {
        state.ui_screen = ui_state.last_main_state;
        _ui_scheduleSkip();
    }

    free(ch);
    return ret;
}
#endif

static int _ui_fsm_loadChannel(int16_t channel_index, bool *sync_rtx)
{
    channel_t channel;
    int32_t selected_channel = channel_index;

    state_ownChannel();
        // If a bank is active, get index from current bank
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        if((channel_index < 0) || (channel_index >= bank.ch_count))
            return -1;
        channel_index = cps_readBankData(state.bank, channel_index);
    }

    int result = cps_readChannel(&channel, channel_index);
    cps_checkTones(&channel);
    // Read successful and channel is valid
    if((result != -1) && _ui_channel_valid(&channel))
    {
        // Set new channel index
        state.channel_index = selected_channel;
        // Copy channel read to state
        state.channel = channel;
        *sync_rtx = true;
    }

    return result;
}

/*
 * Tune a channel, by its position in the codeplug, and show the memory
 * screen. A zone in use stays so if the channel is in it.
 */
static void _ui_useChannel(const uint16_t pos, bool *sync_rtx)
{
    int32_t index = pos;

    // If we were in VFO mode, save VFO channel
    if (ui_state.last_main_state == MAIN_VFO)
        state.vfo_channel = state.channel;

    if (state.bank_enabled) {
        bankHdr_t zone = { 0 };

        cps_readBankHeader(&zone, state.bank);
        for (index = 0; index < zone.ch_count; index++) {
            if (cps_readBankData(state.bank, (uint16_t)index) == pos)
                break;
        }
        if (index >= zone.ch_count) {
            state.bank_enabled = false;
            index = pos;
        }
    }

    _ui_fsm_loadChannel((int16_t)index, sync_rtx);
    state.ui_screen = MAIN_MEM;
}

/*
 * Go to the first channel of a zone, 0 for all channels, on the memory
 * screen.
 */
static void _ui_useZone(const uint16_t row, bool *sync_rtx)
{
    bankHdr_t zone;

    if ((row > 0) && (cps_readBankHeader(&zone, row - 1U) < 0))
        return;

    state.bank_enabled = (row > 0);
    state.bank = row - 1U;
    // If we were in VFO mode, save VFO channel
    if (ui_state.last_main_state == MAIN_VFO)
        state.vfo_channel = state.channel;
    _ui_fsm_loadChannel(0, sync_rtx);
    state.ui_screen = MAIN_MEM;
}

#ifdef CONFIG_ZONE_PLACES
void _ui_goToZone(const uint16_t pos, bool *sync_rtx)
{
    ui_state.last_main_state = state.ui_screen;
    _ui_useZone(pos + 1U, sync_rtx);
}
#endif

/*
 * Call a contact, on a DMR channel.
 */
static void _ui_useContact(const uint16_t pos, bool *sync_rtx)
{
#ifdef CONFIG_DMR
    if (!_ui_dmrCallContact(pos))
        return;

    *sync_rtx = true;
    state.ui_screen = ui_state.last_main_state;
#else
    (void)pos;
    (void)sync_rtx;
#endif
}

#ifdef CONFIG_CHANNEL_TOOLS
/*
 * Keys of the search by name.
 */
static void _ui_findKeys(const kbd_msg_t msg, bool *sync_rtx)
{
    uint16_t pos;
    const enum findResult result = _ui_findKey(msg, &pos);

    if (result == FIND_STAY)
        return;

    const uint8_t kind = _ui_findExit();
    // Back in the list, unless the record is used or edited
    if (kind == CPS_KIND_CHANNEL)
        state.ui_screen = MENU_CHANNEL;
    else if (kind == CPS_KIND_CONTACT)
        state.ui_screen = MENU_CONTACTS;
    else
        state.ui_screen = MENU_BANK;

    if (result == FIND_EDIT)
        _ui_cpsEditRecord(&ui_state, kind, pos);
    if (result != FIND_USE)
        return;

    if (kind == CPS_KIND_CHANNEL)
        _ui_useChannel(pos, sync_rtx);
    else if (kind == CPS_KIND_CONTACT)
        _ui_useContact(pos, sync_rtx);
    else
        _ui_useZone(pos + 1U, sync_rtx);
}

/*
 * Go to the channel of which the number was typed, none if it is negative.
 */
static void _ui_typedChannel(const int32_t index, bool *sync_rtx)
{
    if (index < 0)
        return;

    _ui_fsm_loadChannel((int16_t)index, sync_rtx);
    vp_announceChannelName(&state.channel, state.channel_index + 1,
                           vp_getVoiceLevelQueueFlags());
}
#endif

/*
 * Tune to the frequencies typed, as the radio shows them: false if one is
 * outside the bands. Says them.
 */
static bool _ui_tuneTyped(bool *sync_rtx)
{
    const freq_t rx = converter_tuned(&state.settings,
                                      ui_state.new_rx_frequency);
    const freq_t tx = converter_tuned(&state.settings,
                                      ui_state.new_tx_frequency);

    if (!_ui_freq_check_limits(rx) || !_ui_freq_check_limits(tx))
        return false;

    state.channel.rx_frequency = rx;
    state.channel.tx_frequency = tx;
    // Set in the VFO by the preset of a frequency only
    state.channel.rx_only = false;
    *sync_rtx = true;
    vp_announceFrequencies(rx, tx, vpqInit);
    return true;
}

static void _ui_fsm_confirmVFOInput(bool *sync_rtx)
{
    vp_flush();
    // Switch to TX input
    if(ui_state.input_set == SET_RX)
    {
        ui_state.input_set = SET_TX;
        // Reset input position
        ui_state.input_position = 0;
        // announce the rx frequency just confirmed with Enter.
        vp_queueFrequency(ui_state.new_rx_frequency);
        // defer playing till the end.
        // indicate that the user has moved to the tx freq field.
        vp_announceInputReceiveOrTransmit(true, vpqDefault);
    }
    else if(ui_state.input_set == SET_TX)
    {
        // Save new frequency setting
        // If TX frequency was not set, TX = RX, or the auto shift's
        if(ui_state.new_tx_frequency == 0)
        {
            ui_state.new_tx_frequency = ui_state.new_rx_frequency;
#ifdef CONFIG_BANDPLAN
            if (state.settings.shift_auto
                && !converter_active(&state.settings))
                ui_state.new_tx_frequency =
                    _ui_autoShiftTx(ui_state.new_rx_frequency);
#endif
        }
        // Apply new frequencies if they are valid
        if (!_ui_tuneTyped(sync_rtx))
            vp_announceError(vpqInit);

        state.ui_screen = MAIN_VFO;
    }

    vp_play();
}

static void _ui_fsm_insertVFONumber(kbd_msg_t msg, bool *sync_rtx)
{
    // Advance input position
    ui_state.input_position += 1;
    // clear any prompts in progress.
    vp_flush();
    // Save pressed number to calculate frequency and show in GUI
    ui_state.input_number = input_getPressedNumber(msg);
    // queue the digit just pressed.
    vp_queueInteger(ui_state.input_number);
    // queue  point if user has entered three digits.
    if (ui_state.input_position == 3)
        vp_queuePrompt(PROMPT_POINT);

    if(ui_state.input_set == SET_RX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_rx_frequency = 0;
        // Calculate portion of the new RX frequency
        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        if(ui_state.input_position >= FREQ_DIGITS)
        {// queue the rx freq just completed.
            vp_queueFrequency(ui_state.new_rx_frequency);
            /// now queue tx as user has changed fields.
            vp_queuePrompt(PROMPT_TRANSMIT);
            // Switch to TX input
            ui_state.input_set = SET_TX;
            // Reset input position
            ui_state.input_position = 0;
            // Reset TX frequency
            ui_state.new_tx_frequency = 0;
        }
    }
    else if(ui_state.input_set == SET_TX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_tx_frequency = 0;
        // Calculate portion of the new TX frequency
        ui_state.new_tx_frequency = _ui_freq_add_digit(ui_state.new_tx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        if(ui_state.input_position >= FREQ_DIGITS)
        {
            // Save both inserted frequencies
            (void)_ui_tuneTyped(sync_rtx);
            state.ui_screen = MAIN_VFO;
        }
    }

    vp_play();
}

#ifdef CONFIG_SCREEN_BRIGHTNESS
static void _ui_changeBrightness(int variation)
{
    state.settings.brightness += variation;

    // Max value for brightness is 100, min value is set to 5 to avoid complete
    //  display shutdown.
    if(state.settings.brightness > 100) state.settings.brightness = 100;
    if(state.settings.brightness < 5)   state.settings.brightness = 5;

    display_setBacklightLevel(state.settings.brightness);
}
#endif

/*
 * Step a menu choice forward (up, right) or back (down, left) among count
 * values, wrapping around, and announce the new value's position.
 */
static uint8_t _ui_cycleChoice(kbd_msg_t msg, const char *const *name,
                               uint8_t value, uint8_t count)
{
    if (msg.keys & (KEY_RIGHT | KEY_UP | KNOB_RIGHT))
        value = (value + 1) % count;
    else if (msg.keys & (KEY_LEFT | KEY_DOWN | KNOB_LEFT))
        value = (value + count - 1) % count;

    vp_announceSettingsInt(name, vp_getVoiceLevelQueueFlags(), value);
    return value;
}

/*
 * Step the action of the F1 key in Settings > Accessibility.
 */
static void _ui_cycleKeyAction(const kbd_msg_t msg, const bool longPress)
{
    const char *const *name = longPress ? &currentLanguage->keyF1Long
                                        : &currentLanguage->keyF1Short;
    const uint8_t action = settings_keyAction(&state.settings, longPress);

    settings_setKeyAction(&state.settings, longPress,
                          _ui_cycleChoice(msg, name, action, KEY_ACTIONS));
}

#ifdef CONFIG_SCREEN_CONTRAST
static void _ui_changeContrast(int variation)
{
    if(variation >= 0)
        state.settings.contrast =
        (255 - state.settings.contrast < variation) ? 255 : state.settings.contrast + variation;
    else
        state.settings.contrast =
        (state.settings.contrast < -variation) ? 0 : state.settings.contrast + variation;

    display_setContrast(state.settings.contrast);
}
#endif

static void _ui_changeTimer(int variation)
{
    if ((state.settings.display_timer == TIMER_OFF && variation < 0) ||
        (state.settings.display_timer == TIMER_1H && variation > 0))
    {
        return;
    }

    state.settings.display_timer += variation;
}

static void _ui_changeMacroLatch(bool newVal)
{
    state.settings.macroMenuLatch = newVal ? 1 : 0;
    vp_announceSettingsOnOffToggle(&currentLanguage->macroLatching,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.macroMenuLatch);
}

#ifdef CONFIG_M17
static inline void _ui_changeM17Can(int variation)
{
    uint8_t can = state.settings.m17_can;
    state.settings.m17_can = (can + variation) % 16;
}
#endif

static void _ui_changeVoiceLevel(int variation)
{
    if ((state.settings.vpLevel == vpNone && variation < 0) ||
        (state.settings.vpLevel == vpHigh && variation > 0))
        {
            return;
        }

    state.settings.vpLevel += variation;

    // Force these flags to ensure the changes are spoken for levels 1 through 3.
    enum vpQueueFlags flags = vpqInit
                         | vpqAddSeparatingSilence
                         | vpqPlayImmediately;

    if (!vp_isPlaying())
    {
        flags |= vpqIncludeDescriptions;
    }

    vp_announceSettingsVoiceLevel(flags);
}

static void _ui_changePhoneticSpell(bool newVal)
{
    state.settings.vpPhoneticSpell = newVal ? 1 : 0;

    vp_announceSettingsOnOffToggle(&currentLanguage->phonetic,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.vpPhoneticSpell);
}

bool _ui_checkStandby(long long time_since_last_event)
{
    if (standby)
    {
        return false;
    }

    switch (state.settings.display_timer)
    {
        case TIMER_OFF:
            return false;
        case TIMER_5S:
        case TIMER_10S:
        case TIMER_15S:
        case TIMER_20S:
        case TIMER_25S:
        case TIMER_30S:
            return time_since_last_event >= (5000 * state.settings.display_timer);
        case TIMER_1M:
        case TIMER_2M:
        case TIMER_3M:
        case TIMER_4M:
        case TIMER_5M:
            return time_since_last_event >=
                (60000 * (state.settings.display_timer - (TIMER_1M - 1)));
        case TIMER_15M:
        case TIMER_30M:
        case TIMER_45M:
            return time_since_last_event >=
                (60000 * 15 * (state.settings.display_timer - (TIMER_15M - 1)));
        case TIMER_1H:
            return time_since_last_event >= 60 * 60 * 1000;
    }

    // unreachable code
    return false;
}

static void _ui_enterStandby()
{
    if(standby)
        return;

    standby = true;
    redraw_needed = false;
    display_setBacklightLevel(0);
}

static bool _ui_exitStandby(long long now)
{
    last_event_tick = now;

    // With the knob off the screen stays dark
    if(!standby || state.standby)
        return false;

    standby = false;
    redraw_needed = true;
    display_setBacklightLevel(state.settings.brightness);

    return true;
}

/*
 * The knob turned off or on, core/standby.h: the screen and the radio follow.
 */
static void _ui_followKnob(bool *sync_rtx)
{
    static bool knobOff = false;

    if (state.standby == knobOff)
        return;

    knobOff = state.standby;
    *sync_rtx = true;
    if (knobOff) {
        _ui_enterStandby();
#ifdef CONFIG_STANDBY
        _ui_standbyEnter(sync_rtx);
#endif
        return;
    }

    _ui_exitStandby(getTick());
#ifdef CONFIG_STANDBY
    _ui_standbyLeave(sync_rtx);
#endif
#ifdef CONFIG_PIN_LOCK
    if (state.settings.standbyPin && (state.settings.pin[0] != '\0'))
        ui_state.pin_locked = true;
#endif
}

// TODO: find a better home for this function
int _ui_handleToneSelectScroll(bool direction_up)
{
    bool tone_tx_enable = state.channel.fm.txToneEn;
    bool tone_rx_enable = state.channel.fm.rxToneEn;
    uint8_t tone_flags = tone_tx_enable << 1 | tone_rx_enable;

    if(direction_up)
        tone_flags++;
    else
        tone_flags--;

    tone_flags %= 4;
    tone_tx_enable = tone_flags >> 1;
    tone_rx_enable = tone_flags & 1;
    state.channel.fm.txToneEn = tone_tx_enable;
    state.channel.fm.rxToneEn = tone_rx_enable;

    return 1;
}

/*
 * Step the RX and TX tone of the channel together: through CTCSS, DCS and
 * inverted DCS on radios with DCS, through CTCSS alone on the others.
 */
static void _ui_stepTone(const bool up)
{
    fmInfo_t *fm = &state.channel.fm;
    uint8_t type = fm->txToneType;
    uint8_t index = fm->txTone;

#ifdef CONFIG_DCS
    dcs_stepTone(&type, &index, up);
#else
    type = TONE_CTCSS;
    if (up)
        index = (index + 1U) % CTCSS_FREQ_NUM;
    else
        index = (index == 0U) ? (CTCSS_FREQ_NUM - 1U) : (index - 1U);
#endif

    fm->rxToneType = type;
    fm->txToneType = type;
    fm->rxTone = index;
    fm->txTone = index;
}

#ifdef CONFIG_RSSI_CAL
/*
 * Move the squelch by one dB, or to the dBm of the knob's old 0-15 level on a
 * radio with an absolute knob; announce it and show it on the mode line.
 */
static void _ui_stepSquelch(const int8_t delta, bool *sync_rtx,
                            const enum vpQueueFlags queueFlags)
{
#ifdef CONFIG_KNOB_ABSOLUTE
    int16_t level = (int16_t)platform_getChSelector() - 1 + delta;
    if (level < 0)
        level = 0;
    const int8_t sql = rssi_sqlFromLevel((uint8_t)level);
#else
    static const int8_t stepDb[SQL_STEPS] = { 1, 3, 6 };
    const int8_t step = stepDb[state.settings.sqlStep % SQL_STEPS];
    const int8_t sql = rssi_sqlStep(state.settings.sqlDbm, delta * step);
#endif

    ui_state.sql_shown_until = getTick() + SQUELCH_SHOW_MS;
    ui_state.step_shown = false;
    if (sql == state.settings.sqlDbm)
        return;

    state.settings.sqlDbm = sql;
    *sync_rtx = true;
    vp_announceSquelch(sql, queueFlags);
}

#ifdef CONFIG_TONE_SEARCH
/*
 * Enter on Tone search: start a search, end the one running, or take the
 * CTCSS tone or DCS code found as the RX tone, and the TX tone with Search
 * sets, of the channel or VFO.
 */
static void _ui_toneSearchEnter(bool *sync_rtx)
{
    uint16_t index;
    uint8_t type;
    uint8_t tone;
    const uint8_t searchState = rtx_toneSearchState(&index);

    if (searchState == TONE_SEARCH_IDLE) {
        rtx_toneSearch(true);
        return;
    }

    rtx_toneSearch(false);
    if (searchState != TONE_SEARCH_FOUND)
        return;

    toneSearch_probe(index, &type, &tone);
    fmInfo_t *fm = &state.channel.fm;
    fm->rxToneType = type;
    fm->rxTone = tone;
    fm->rxToneEn = 1;
    if (state.settings.toneSearchTx) {
        fm->txToneType = type;
        fm->txTone = tone;
        fm->txToneEn = 1;
    }

    *sync_rtx = true;
}
#endif

#define SQL_AUTO_LISTEN_MS 1000 ///< Auto squelch listens this long.

/*
 * Auto squelch: listen to the noise for a second, then put the squelch
 * the margin above the loudest of it.
 */
static void _ui_sqlAutoStart(void)
{
    ui_state.sql_auto_until = getTick() + SQL_AUTO_LISTEN_MS;
    ui_state.sql_auto_peak = INT16_MIN;
}

bool _ui_sqlAutoListening(void)
{
    return ui_state.sql_auto_until != 0;
}

static void _ui_sqlAutoUpdate(bool *sync_rtx)
{
    static const int8_t marginDb[SQL_MARGINS] = { 3, 6, 10 };

    if (ui_state.sql_auto_until == 0)
        return;

    const rssi_t rssi = rtx_getRssi();
    if (rssi > ui_state.sql_auto_peak)
        ui_state.sql_auto_peak = (int16_t)rssi;

    const long long now = getTick();
    if (now < ui_state.sql_auto_until)
        return;

    ui_state.sql_auto_until = 0;
    const int8_t margin = marginDb[state.settings.sqlAutoMargin % SQL_MARGINS];
    int16_t sql = ui_state.sql_auto_peak + margin;
    if (sql < RSSI_SQL_MIN)
        sql = RSSI_SQL_MIN;
    if (sql > RSSI_SQL_MAX)
        sql = RSSI_SQL_MAX;
    state.settings.sqlDbm = (int8_t)sql;
    ui_state.sql_shown_until = now + SQUELCH_SHOW_MS;
    redraw_needed = true;
    *sync_rtx = true;
    vp_announceSquelch(state.settings.sqlDbm, vp_getVoiceLevelQueueFlags());
}
#endif

#ifdef CONFIG_TONE_TAIL
/*
 * Edit the tone tail entries of the FM settings: up and down switch the
 * tail on and off, or change its length by one step.
 */
static void _ui_editToneTail(const kbd_msg_t msg, bool *sync_rtx)
{
    const bool down = (msg.keys & KEY_DOWN) || (msg.keys & KNOB_LEFT);
    const bool up = (msg.keys & KEY_UP) || (msg.keys & KNOB_RIGHT);
    settings_t *settings = &state.settings;

    if (msg.keys & KEY_ENTER) {
        ui_state.edit_mode = false;
        return;
    }

    if ((down == false) && (up == false))
        return;

    if (ui_state.menu_selected == FM_TONE_TAIL) {
        _ui_settingsListChange(SETTING_TONE_TAIL, up);
    } else {
        uint16_t ms = settings->toneTailMs;
        if ((ms < TONE_TAIL_MIN_MS) || (ms > TONE_TAIL_MAX_MS))
            ms = TONE_TAIL_DEFAULT_MS;
        if (up && (ms < TONE_TAIL_MAX_MS))
            ms += TONE_TAIL_STEP_MS;
        if (down && (ms > TONE_TAIL_MIN_MS))
            ms -= TONE_TAIL_STEP_MS;
        settings->toneTailMs = ms;
    }

    *sync_rtx = true;
}
#endif

/*
 * Direction of a value change from the keys: +1 up, -1 down, 0 neither.
 */
static int8_t _ui_stepDirection(const kbd_msg_t msg)
{
    if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
        return 1;
    if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
        return -1;

    return 0;
}

/*
 * A value moved by delta, stopping at min and max.
 */
static int16_t _ui_stepClamp(const int16_t value, const int16_t delta,
                             const int16_t min, const int16_t max)
{
    int16_t next = value + delta;

    if (next < min)
        next = min;
    if (next > max)
        next = max;

    return next;
}

/*
 * Move a tuning setting one step in a direction; a two-way choice toggles.
 */
static void _ui_stepTuning(const enum tuningSetting id, const int8_t dir)
{
    settings_t *s = &state.settings;

    if (dir == 0)
        return;

    switch (id) {
        case TUNE_FM_MIC_GAIN:
            s->fmMicGain = _ui_stepClamp(s->fmMicGain, dir * FM_MIC_GAIN_STEP,
                                         FM_MIC_GAIN_MIN, FM_MIC_GAIN_MAX);
            break;
        case TUNE_DMR_MIC_GAIN:
            s->dmrMicGain = _ui_stepClamp(s->dmrMicGain, dir, 0,
                                          DMR_MIC_GAIN_MAX);
            break;
        case TUNE_DMR_TX_SHIFT:
            s->dmrTxShift = _ui_stepClamp(s->dmrTxShift, dir,
                                          -DMR_TX_SHIFT_MAX,
                                          DMR_TX_SHIFT_MAX);
            break;
        case TUNE_POCSAG_TX_SHIFT:
            s->pocsagTxShift = _ui_stepClamp(s->pocsagTxShift, dir,
                                             -POCSAG_TX_SHIFT_MAX,
                                             POCSAG_TX_SHIFT_MAX);
            break;
        case TUNE_YSF_PREAMBLE:
            s->ysfPreamble = _ui_stepClamp(s->ysfPreamble, dir,
                                           YSF_PREAMBLE_MIN,
                                           YSF_PREAMBLE_MAX);
            break;
        case TUNE_SQL_HYSTERESIS:
            s->sqlHysteresis = _ui_stepClamp(s->sqlHysteresis, dir, 0, 3);
            break;
        case TUNE_TONE_TAIL_DCS:
            s->toneTailDcs = !s->toneTailDcs;
            break;
        case TUNE_TONE_SEARCH_KIND:
            s->toneSearchKind = _ui_stepClamp(s->toneSearchKind, dir,
                                              TONE_SEARCH_ALL,
                                              TONE_SEARCH_DCS);
            break;
        case TUNE_ROGER_BEEP:
            s->rogerBeep = _ui_stepClamp(s->rogerBeep, dir, ROGER_BEEP_OFF,
                                         ROGER_BEEP_COUNT - 1);
            break;
        case TUNE_SMETER_SCALE:
            s->sMeterScale = !s->sMeterScale;
            break;
        case TUNE_LONG_PRESS:
            s->longPress = _ui_stepClamp(s->longPress, dir, LONG_PRESS_500,
                                         LONG_PRESS_1500);
            break;
        case TUNE_MENU_MEMORY:
            s->menuMemory = !s->menuMemory;
            break;
        case TUNE_TEXT_SCROLL:
            s->textScroll = _ui_stepClamp(s->textScroll, dir, 0,
                                          TEXT_SCROLLS - 1);
            break;
        case TUNE_HOME_SCREEN:
            s->homeScreen = _ui_stepClamp(s->homeScreen, dir, 0,
                                          HOME_SCREENS - 1);
            break;
        case TUNE_BOOT_SCREEN:
#ifdef CONFIG_BOOT_PICTURE
            _ui_settingsListChange(SETTING_BOOT_SCREEN, dir > 0);
#else
            s->bootScreen = _ui_stepClamp(s->bootScreen, dir, 0,
                                          BOOT_SCREEN_CALLSIGN);
#endif
            break;
        case TUNE_SQL_STEP:
            s->sqlStep = _ui_stepClamp(s->sqlStep, dir, 0, SQL_STEPS - 1);
            break;
        case TUNE_SQL_AUTO_MARGIN:
            s->sqlAutoMargin = _ui_stepClamp(s->sqlAutoMargin, dir, 0,
                                             SQL_MARGINS - 1);
            break;
        case TUNE_SQL_MODE:
            s->sqlMode = _ui_stepClamp(s->sqlMode, dir, 0, SQL_MODES - 1);
            break;
        case TUNE_NOISE_SQL:
            s->noiseSql = _ui_stepClamp(s->noiseSql, dir, NOISE_SQL_LEVEL_MIN,
                                        NOISE_SQL_LEVEL_MAX);
            break;
        case TUNE_USB_SOUND:
            s->usbSound = _ui_stepClamp(s->usbSound, dir, 0,
                                        USB_SOUND_MODES - 1);
            break;
        case TUNE_USB_TX:
            s->usbSoundTx = _ui_stepClamp(s->usbSoundTx, dir, 0,
                                          USB_TX_MODES - 1);
            break;
        case TUNE_USB_VOX:
            s->usbVoxHang = _ui_stepClamp(s->usbVoxHang, dir, 1,
                                          USB_SOUND_VOX_HANG_MAX);
            break;
        case TUNE_USB_SPK:
            s->usbSoundSpk = _ui_stepClamp(s->usbSoundSpk, dir, 0, 1);
            break;
        case TUNE_USB_48K:
            s->usbSound48k = _ui_stepClamp(s->usbSound48k, dir, 0, 1);
            break;
        case TUNE_VOX_LEVEL:
            s->voxLevel = _ui_stepClamp(s->voxLevel, dir, 0, MIC_VOX_LEVELS);
            break;
        case TUNE_VOX_HANG:
            s->voxHang = _ui_stepClamp(s->voxHang, dir, 0, VOX_HANG_NUM - 1);
            break;
#ifdef CONFIG_FM_ADMIT
        case TUNE_FM_ADMIT:
            s->fmAdmit = _ui_stepClamp(s->fmAdmit, dir, 0, FM_ADMIT_NUM - 1);
            break;
#endif
#ifdef CONFIG_DTMF_KEYS
        case TUNE_DTMF_KEYS:
            s->dtmfKeys = _ui_stepClamp(s->dtmfKeys, dir, 0, DTMF_KEYS_NUM - 1);
            break;
#endif
    }
}

/*
 * Edit a tuning setting in a menu's edit mode: up and down step it, enter
 * leaves the edit mode.
 */
static void _ui_editTuning(const enum tuningSetting id, const kbd_msg_t msg,
                           bool *sync_rtx)
{
    if (msg.keys & KEY_ENTER) {
        ui_state.edit_mode = false;
        return;
    }

    const int8_t dir = _ui_stepDirection(msg);
    if (dir == 0)
        return;

    _ui_stepTuning(id, dir);
    *sync_rtx = true;
}

#ifdef CONFIG_SCREENSHOT
/**
 * A screenshot asked for: MONI shows its own menu, so the picture is the
 * first screen drawn once MONI is released.
 */
enum screenshotState {
    SHOT_NONE = 0, ///< Nothing asked.
    SHOT_ASKED,    ///< Waiting for a screen without the MONI menu.
    SHOT_DRAWN,    ///< That screen is rendered: save it.
    SHOT_SAVING,   ///< It is being written.
};

/*
 * As the log thread (core/threads.h): a rename that compacts a directory.
 */
#define SCREENSHOT_STACK_SIZE 2560U

static uint8_t screenshotState = SHOT_NONE;
static struct fileJob screenshotJob;
static int screenshotResult; ///< Of screenshot_save(), once the job is done.

/*
 * MONI with the key of the Screenshot setting asks for a screenshot.
 */
static bool _ui_screenshotKey(kbd_msg_t msg)
{
    static const uint32_t keys[SCREENSHOT_KEYS] = {
        [SCREENSHOT_KEY_OFF] = 0,
        [SCREENSHOT_KEY_F1] = KEY_F1,
    };
    const uint32_t key = keys[state.settings.screenshotKey % SCREENSHOT_KEYS];

    if ((key == 0) || msg.long_press || ((msg.keys & key) == 0))
        return false;

    // One at a time
    if (screenshotState != SHOT_SAVING)
        screenshotState = SHOT_ASKED;
    return true;
}

static void _ui_screenshotSave(void)
{
    screenshotResult = screenshot_save(NULL);
}

/*
 * From ui_updateGUI(): save the frame rendered after the last call, then
 * beep high when saved, low when not. The keys work meanwhile, or not at all
 * without memory for the thread.
 *
 * @return true while the frame is being written: it must not be drawn over.
 */
static bool _ui_screenshotTask(void)
{
    if (screenshotState == SHOT_DRAWN) {
        screenshotState = SHOT_SAVING;
        if (!fileJob_start(&screenshotJob, "picture", _ui_screenshotSave,
                           SCREENSHOT_STACK_SIZE))
            _ui_screenshotSave();
    }

    if (screenshotState != SHOT_SAVING)
        return false;
    if (screenshotJob.active && !fileJob_isDone(&screenshotJob))
        return true;

    fileJob_join(&screenshotJob);
    screenshotState = SHOT_NONE;
    vp_beep((screenshotResult == 0) ? BEEP_FUNCTION_LATCH_ON :
                                      BEEP_FUNCTION_LATCH_OFF,
            SHORT_BEEP);
    return false;
}
#endif

/*
 * One squelch step down or up from the macro menu.
 */
static void _ui_macroSquelch(const int8_t dir, bool *sync_rtx,
                             const enum vpQueueFlags queueFlags)
{
#ifdef CONFIG_RSSI_CAL
    _ui_stepSquelch(dir, sync_rtx, queueFlags);
#else
#ifdef CONFIG_KNOB_ABSOLUTE // If the radio has an absolute position knob
    state.settings.sqlLevel = platform_getChSelector() - 1;
#endif // CONFIG_KNOB_ABSOLUTE
    if ((dir < 0) && (state.settings.sqlLevel > 0))
        state.settings.sqlLevel -= 1;
    else if ((dir > 0) && (state.settings.sqlLevel < 15))
        state.settings.sqlLevel += 1;
    else
        return;

    *sync_rtx = true;
    vp_announceSquelch(state.settings.sqlLevel, queueFlags);
#endif // CONFIG_RSSI_CAL
}

static void _ui_fsm_menuMacro(kbd_msg_t msg, bool *sync_rtx)
{
    // If there is no keyboard left and right select the menu entry to edit
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (msg.keys & KNOB_LEFT)
    {
        ui_state.macro_menu_selected--;
        ui_state.macro_menu_selected += 9;
        ui_state.macro_menu_selected %= 9;
    }
    if (msg.keys & KNOB_RIGHT)
    {
        ui_state.macro_menu_selected++;
        ui_state.macro_menu_selected %= 9;
    }
    if ((msg.keys & KEY_ENTER) && !msg.long_press)
        ui_state.input_number = ui_state.macro_menu_selected + 1;
    else
        ui_state.input_number = 0;
#else // CONFIG_UI_NO_KEYBOARD
    ui_state.input_number = input_getPressedNumber(msg);
#endif // CONFIG_UI_NO_KEYBOARD
    // CTCSS Encode/Decode Selection
    enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();

#ifdef CONFIG_CHANNEL_TOOLS
    // What is tuned becomes a channel
    if ((msg.keys & KEY_ENTER) && !msg.long_press && !ui_state.input_locked
        && !ui_state.edit_mode
        && ((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))) {
        if (_ui_cpsSaveTuned(&ui_state, state.ui_screen) == 0) {
            macro_latched = false;
            macro_menu = false;
        }
        return;
    }
#endif
#ifdef CONFIG_BANDPLAN
    if ((msg.keys & KEY_0) && !msg.long_press && (state.ui_screen == MAIN_VFO))
    {
        _ui_stepShift(sync_rtx, queueFlags);
        return;
    }
#endif
#ifdef CONFIG_CHANNEL_DIR
    if ((msg.keys & KEY_0) && !msg.long_press && (state.ui_screen == MAIN_MEM))
    {
        if (_ui_stepChannelDir(sync_rtx))
            vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
        return;
    }
#endif

    switch(ui_state.input_number)
    {
        case 1:
            if(state.channel.mode == OPMODE_FM)
            {
                _ui_handleToneSelectScroll(true);
                *sync_rtx                 = true;
                vp_announceCTCSS(&state.channel.fm,
                                 queueFlags | vpqIncludeDescriptions);
            }
#ifdef CONFIG_DMR
            else if (rtx_isDmrMode(state.channel.mode))
            {
                state.channel.dmr.dmr_timeslot =
                    (dmrCall_slot(&state.channel) == 2) ? 1 : 2;
                dmrCall_clearSlot();
                *sync_rtx = true;
            }
#endif
            break;
        case 2:
#ifdef CONFIG_DMR
            if (rtx_isDmrMode(state.channel.mode))
            {
                _ui_stepDmrColorCode(&state.channel, -1);
                *sync_rtx = true;
            }
#endif
            if (state.channel.mode == OPMODE_FM)
            {
                _ui_stepTone(false);
                *sync_rtx = true;
                vp_announceCTCSS(&state.channel.fm, queueFlags);
            }
            break;

        case 3:
#ifdef CONFIG_DMR
            if (rtx_isDmrMode(state.channel.mode))
            {
                _ui_stepDmrColorCode(&state.channel, +1);
                *sync_rtx = true;
            }
#endif
            if(state.channel.mode == OPMODE_FM)
            {
                _ui_stepTone(true);
                *sync_rtx = true;
                vp_announceCTCSS(&state.channel.fm,
                                 queueFlags | vpqIncludeDescriptions);
            }
            break;
        case 4:
            if(state.channel.mode == OPMODE_FM)
            {
                state.channel.bandwidth++;
                state.channel.bandwidth %= 2;
                *sync_rtx = true;
                vp_announceBandwidth(state.channel.bandwidth, queueFlags);
            }
            break;
        case 5: {
            const uint8_t prevMode = state.channel.mode;

            state.channel.mode = _ui_nextMode(prevMode);
#ifdef CONFIG_DMR
            if (state.channel.mode == OPMODE_DMR)
                cps_setDmrDefaults(&state.channel);
            if (state.channel.mode == OPMODE_NXDN)
                memset(&state.channel.nxdn, 0, sizeof(state.channel.nxdn));
            // Back in FM: the tones hold DMR data, start from no tone
            if ((state.channel.mode == OPMODE_FM) && _ui_cyclePastDmr(prevMode))
                memset(&state.channel.fm, 0, sizeof(state.channel.fm));
#endif
            *sync_rtx = true;
            vp_announceRadioMode(state.channel.mode, queueFlags);
            break;
        }
        case 6:
#ifdef CONFIG_MASTER_TX_POWER
            // The macro steps the levels without Custom APC
            state.settings.masterTxPowerLevel = tx_power_level_next(
                state.settings.masterTxPowerLevel, true, false);
            *sync_rtx = true;
            vp_announcePower(tx_power_level_mw(
                                 state.settings.masterTxPowerLevel),
                             queueFlags);
#else
            switch(state.channel.power)
            {
                case CONFIG_TX_POWER_LOW:
                    state.channel.power = CONFIG_TX_POWER_MID;
                    break;
                case CONFIG_TX_POWER_MID:
                    state.channel.power = CONFIG_TX_POWER_HIGH;
                    break;
                default:
                    state.channel.power = CONFIG_TX_POWER_LOW;
            }
            *sync_rtx = true;
            vp_announcePower(state.channel.power, queueFlags);
#endif
            break;
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case 7:
            _ui_changeBrightness(-5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
        case 8:
            _ui_changeBrightness(+5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
#else
        // Without brightness keys 7 and 8 step the squelch; held, Auto sql
        case 7:
        case 8:
#ifdef CONFIG_RSSI_CAL
            if (msg.long_press) {
                _ui_sqlAutoStart();
                break;
            }
#endif
            _ui_macroSquelch((ui_state.input_number == 7) ? -1 : 1, sync_rtx,
                             queueFlags);
            break;
#endif
        case 9:
            if (!ui_state.input_locked)
                ui_state.input_locked = true;
            else
                ui_state.input_locked = false;
            break;
    }

#if defined(PLATFORM_TTWRPLUS)
    if(msg.keys & KEY_VOLDOWN)
#else
    if(msg.keys & KEY_LEFT || msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
#endif // PLATFORM_TTWRPLUS
    {
        _ui_macroSquelch(-1, sync_rtx, queueFlags);
    }

#if defined(PLATFORM_TTWRPLUS)
    else if(msg.keys & KEY_VOLUP)
#else
    else if(msg.keys & KEY_RIGHT || msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
#endif // PLATFORM_TTWRPLUS
    {
        _ui_macroSquelch(+1, sync_rtx, queueFlags);
    }
}

#ifdef CONFIG_DMR
void _ui_dmrSignalRequest(const uint8_t action, bool *sync_rtx)
{
    if (state_rxOnly() || !rtx_isDmrMode(state.channel.mode))
        return;

    if (action == KEY_ACTION_DMR_ALERT)
        state.smsTxRequest = SMS_TX_REQUEST_DMR_CALL_ALERT;
    else if (action == KEY_ACTION_DMR_CHECK)
        state.smsTxRequest = SMS_TX_REQUEST_DMR_RADIO_CHECK;
    else
        state.smsTxRequest = SMS_TX_REQUEST_DMR_EMERGENCY;
    *sync_rtx = true;
}
#endif

#ifdef CONFIG_DMR
/*
 * Receive every DMR call of the frequency: any talkgroup, colour code and
 * timeslot.
 */
static void _ui_dmrMonitor(const bool on, bool *sync_rtx)
{
    if (state.dmrMonitor == on)
        return;

    state.dmrMonitor = on;
    *sync_rtx = true;
}
#endif

#ifdef CONFIG_RSSI_CAL
/*
 * Take the next tuning step, shown and announced as the squelch is.
 */
static void _ui_nextStep(void)
{
    state.step_index = (state.step_index + 1) % n_freq_steps;
    ui_state.sql_shown_until = getTick() + SQUELCH_SHOW_MS;
    ui_state.step_shown = true;

    if (state.settings.vpLevel > vpBeep) {
        vp_flush();
        vp_queueFrequency(freq_steps[state.step_index]);
        vp_play();
    }
}
#endif

/*
 * Run an action of enum keyAction on a main screen. An action the target
 * is built without does nothing.
 */
static void _ui_runKeyAction(const uint8_t action, bool *sync_rtx)
{
    static const uint32_t macroKeys[KEY_ACTIONS] = {
        [KEY_ACTION_POWER] = KEY_6,
        [KEY_ACTION_MODE] = KEY_5,
        [KEY_ACTION_BANDWIDTH] = KEY_4,
        [KEY_ACTION_LOCK] = KEY_9,
    };
    kbd_msg_t msg = { .value = 0 };

    switch (action) {
#ifdef CONFIG_SCAN
        case KEY_ACTION_SCAN:
            msg.keys = ui_scanRunning() ? KEY_ESC : KEY_STAR;
            ui_scanKey(msg, false, sync_rtx);
            break;
#endif
#ifdef CONFIG_DUAL_WATCH
        case KEY_ACTION_AB:
            msg.keys = KEY_STAR;
            ui_dualMacroKey(msg, sync_rtx);
            break;
        case KEY_ACTION_DUAL:
            msg.keys = KEY_HASH;
            ui_dualMacroKey(msg, sync_rtx);
            break;
#endif
#ifdef CONFIG_BAND_SCOPE
        case KEY_ACTION_SCOPE:
            ui_state.last_main_state = state.ui_screen;
            if (_ui_scopeEnter(&ui_state, state.channel.rx_frequency, sync_rtx)
                == 0)
                state.ui_screen = BAND_SCOPE;
            break;
#endif
#ifdef CONFIG_VOICE_RECORDER
        case KEY_ACTION_RECORDER:
            ui_state.last_main_state = state.ui_screen;
            if (_ui_recorderEnter() == 0)
                state.ui_screen = RECORDER;
            break;
#endif
        case KEY_ACTION_POWER:
        case KEY_ACTION_MODE:
        case KEY_ACTION_BANDWIDTH:
        case KEY_ACTION_LOCK:
            msg.keys = macroKeys[action];
            _ui_fsm_menuMacro(msg, sync_rtx);
            break;
        case KEY_ACTION_MACRO:
            macro_menu = true;
            macro_latched = true;
            vp_beep(BEEP_FUNCTION_LATCH_ON, LONG_BEEP);
            break;
        case KEY_ACTION_VOICE:
            vp_replayLastPrompt();
            break;
        case KEY_ACTION_SUMMARY:
            vp_announceChannelSummary(
                &state.channel,
                (state.ui_screen == MAIN_MEM) ? state.channel_index : 0,
                state.bank, vpAllInfo);
            break;
#ifdef CONFIG_RSSI_CAL
        case KEY_ACTION_SQL_UP:
            _ui_macroSquelch(1, sync_rtx, vp_getVoiceLevelQueueFlags());
            break;
        case KEY_ACTION_SQL_DOWN:
            _ui_macroSquelch(-1, sync_rtx, vp_getVoiceLevelQueueFlags());
            break;
        case KEY_ACTION_STEP:
            _ui_nextStep();
            break;
#endif
#ifdef CONFIG_APRS_AUTO
        case KEY_ACTION_APRS_SOS:
            // Started in the mode that sends it, ended anywhere
            state.aprsSos = !state.aprsSos
                         && (state.channel.mode == OPMODE_APRS);
            vp_beep(state.aprsSos ? BEEP_FUNCTION_LATCH_ON :
                                    BEEP_FUNCTION_LATCH_OFF,
                    LONG_BEEP);
            break;
#endif
#ifdef CONFIG_DMR
        case KEY_ACTION_DMR_ALERT:
        case KEY_ACTION_DMR_CHECK:
        case KEY_ACTION_DMR_EMERGENCY:
            _ui_dmrSignalRequest(action, sync_rtx);
            break;
        case KEY_ACTION_DMR_MONITOR:
            _ui_dmrMonitor(!state.dmrMonitor
                               && rtx_isDmrMode(state.channel.mode),
                           sync_rtx);
            break;
#endif
        default:
            break;
    }
}

#ifdef CONFIG_SMS_HISTORY
/*
 * F1 opens Messages on a main screen: a short press too, unless voice
 * prompts are on, which it replays then.
 */
static bool _ui_f1OpensMessages(const kbd_msg_t msg)
{
    return ((msg.keys & KEY_F1) != 0)
        && (msg.long_press || (state.settings.vpLevel <= vpBeep));
}

static void _ui_openMessages(void)
{
    ui_state.last_main_state = state.ui_screen;
    _ui_msgMenuShow(&ui_state, SMS_MENU_NEW);
}

#ifdef CONFIG_DTMF_KEYS
/*
 * A digit typed while an FM over is on the air is sent as DTMF.
 *
 * @return true if the key is used.
 */
static bool _ui_dtmfKey(const kbd_msg_t msg)
{
    static const char digits[] = "0123456789*#";
    const uint8_t keys = state.settings.dtmfKeys;

    if ((keys >= DTMF_KEYS_OFF) || ui_state.input_locked
        || (state.channel.mode != OPMODE_FM) || !rtx_isTransmitting())
        return false;

    const uint8_t used = (keys == DTMF_KEYS_ALL) ? 12 : 11;
    for (uint8_t i = 0; i < used; i++) {
        if ((msg.keys & (1U << i)) == 0)
            continue;
        // Held, it is sent once
        if (!msg.long_press)
            dtmfKeys_press(digits[i]);
        return true;
    }

    return false;
}
#endif
#endif

/*
 * Handle F1 on a main screen when an action is assigned to it. While F1
 * long has an action, F1 short waits for the release, so that a long press
 * does not run both.
 *
 * @return true if the key was used, false to leave it to the default F1.
 */
static bool _ui_keyAssigned(kbd_msg_t msg, bool *sync_rtx)
{
    static bool shortPending;
#ifdef CONFIG_DMR
    static bool monitorHeld;
#endif
    const uint8_t shortAction = settings_keyAction(&state.settings, false);
    const uint8_t longAction = settings_keyAction(&state.settings, true);
    const bool pending = shortPending;

    shortPending = false;
#ifdef CONFIG_DMR
    // Switched on by a long press, for as long as the key is held
    if (monitorHeld && ((msg.keys & KEY_F1) == 0)) {
        monitorHeld = false;
        _ui_dmrMonitor(false, sync_rtx);
    }
#endif
    if (msg.keys == 0) {
        if (pending == false)
            return false;
        if (shortAction == KEY_ACTION_DEFAULT) {
            if (state.settings.vpLevel > vpBeep)
                vp_replayLastPrompt();
#ifdef CONFIG_SMS_HISTORY
            else
                _ui_openMessages();
#endif
        } else {
            _ui_runKeyAction(shortAction, sync_rtx);
        }
        return true;
    }

    if ((msg.keys != KEY_F1) || ui_state.edit_mode)
        return false;

    if (msg.long_press) {
        if (longAction == KEY_ACTION_DEFAULT)
            return false;
        if ((ui_state.input_locked == false) || (longAction == KEY_ACTION_LOCK))
            _ui_runKeyAction(longAction, sync_rtx);
#ifdef CONFIG_DMR
        monitorHeld = (longAction == KEY_ACTION_DMR_MONITOR)
                   && state.dmrMonitor;
#endif
        return true;
    }

    if (longAction != KEY_ACTION_DEFAULT) {
        shortPending = (ui_state.input_locked == false)
                    || (shortAction == KEY_ACTION_LOCK);
        return true;
    }

    if (shortAction == KEY_ACTION_DEFAULT)
        return false;
    if ((ui_state.input_locked == false) || (shortAction == KEY_ACTION_LOCK))
        _ui_runKeyAction(shortAction, sync_rtx);
    return true;
}

static void _ui_menuUp(uint8_t menu_entries)
{
    if(ui_state.menu_selected > 0)
        ui_state.menu_selected -= 1;
    else
        ui_state.menu_selected = menu_entries - 1;
    vp_playMenuBeepIfNeeded(ui_state.menu_selected==0);
}

static void _ui_menuDown(uint8_t menu_entries)
{
    if(ui_state.menu_selected < menu_entries - 1)
        ui_state.menu_selected += 1;
    else
        ui_state.menu_selected = 0;
    vp_playMenuBeepIfNeeded(ui_state.menu_selected==0);
}

/*
 * The row of a menu that opens a screen, for going back to it.
 */
struct menuRow {
    uint8_t menu;   ///< enum uiScreen of the menu.
    uint8_t screen; ///< enum uiScreen the row opens.
    uint8_t row;    ///< The row.
};

static const struct menuRow menuRows[] = {
    { MENU_TOP, MENU_BANK, M_BANK },
    { MENU_TOP, MENU_CHANNEL, M_CHANNEL },
    { MENU_TOP, MENU_CONTACTS, M_CONTACTS },
#ifdef CONFIG_GPS
    { MENU_TOP, MENU_GPS, M_GPS },
#endif
#ifdef CONFIG_BAND_SCOPE
    { MENU_TOP, BAND_SCOPE, M_SCOPE },
#endif
#ifdef CONFIG_FOX_HUNT
    { MENU_TOP, FOX_HUNT, M_FOXHUNT },
#endif
#ifdef CONFIG_EVENT_LOG
    { MENU_TOP, LAST_HEARD, M_LAST_HEARD },
#endif
#ifdef CONFIG_APRS
    { MENU_TOP, APRS_STATIONS, M_APRS },
#endif
#ifdef CONFIG_VOICE_RECORDER
    { MENU_TOP, RECORDER, M_RECORDER },
#endif
#ifdef CONFIG_FILE_BROWSER
    { MENU_TOP, FILE_BROWSER, M_FILES },
#endif
#ifdef CONFIG_USB_MTP
    { MENU_TOP, SETTINGS_USB_FILES, M_USB_FILES },
#endif
#ifdef CONFIG_USB_NET
    { MENU_TOP, SETTINGS_USB_NET, M_USB_NET },
#ifdef CONFIG_NET_SERVICES
    { SETTINGS_USB_NET, SETTINGS_NET_PAGES, USB_NET_ITEM_PAGES },
    { SETTINGS_USB_NET, SETTINGS_NET_AIR, USB_NET_ITEM_AIR },
    { SETTINGS_USB_NET, SETTINGS_NET_LIST, USB_NET_ITEM_LIST },
#endif
#endif
#ifdef CONFIG_TOOLS
    { MENU_TOP, TOOLS, M_TOOLS },
#endif
#ifdef CONFIG_GAMES
    { MENU_TOP, GAMES, M_GAMES },
#endif
    { MENU_TOP, MENU_SETTINGS, M_SETTINGS },
    { MENU_TOP, MENU_INFO, M_INFO },
    { MENU_TOP, MENU_ABOUT, M_ABOUT },
    { MENU_SETTINGS, SETTINGS_DISPLAY, S_DISPLAY },
#ifdef CONFIG_RTC
    { MENU_SETTINGS, SETTINGS_TIMEDATE, S_TIMEDATE },
#endif
#ifdef CONFIG_GPS
    { MENU_SETTINGS, SETTINGS_GPS, S_GPS },
#endif
    { MENU_SETTINGS, SETTINGS_RADIO, S_RADIO },
    { MENU_SETTINGS, SETTINGS_FM, S_FM },
#ifdef CONFIG_SELCALL
    { MENU_SETTINGS, SETTINGS_SELCALL, S_SELCALL },
#endif
#ifdef CONFIG_YSF
    { MENU_SETTINGS, SETTINGS_YSF, S_YSF },
#endif
#ifdef CONFIG_NXDN
    { MENU_SETTINGS, SETTINGS_NXDN, S_NXDN },
#endif
#ifdef CONFIG_DSTAR
    { MENU_SETTINGS, SETTINGS_DSTAR, S_DSTAR },
#endif
#ifdef CONFIG_RX_ALL
    { MENU_SETTINGS, SETTINGS_RX_ALL, S_RX_ALL },
#endif
#ifdef CONFIG_DMR
    { MENU_SETTINGS, SETTINGS_DMR, S_DMR },
    { MENU_SETTINGS, SETTINGS_DMR_EXTRAS, S_DMR_EXTRAS },
#endif
#ifdef CONFIG_M17
    { MENU_SETTINGS, SETTINGS_M17, S_M17 },
#endif
#ifdef CONFIG_RTTY
    { MENU_SETTINGS, SETTINGS_RTTY, S_RTTY },
#endif
#ifdef CONFIG_POCSAG
    { MENU_SETTINGS, SETTINGS_POCSAG, S_POCSAG },
#endif
#ifdef CONFIG_CW
    { MENU_SETTINGS, SETTINGS_CW, S_CW },
#endif
#ifdef CONFIG_OOK
    { MENU_SETTINGS, SETTINGS_OOK, S_OOK },
#endif
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
    { MENU_SETTINGS, SETTINGS_SCOPE, S_SCOPE },
#endif
#ifdef CONFIG_VOICE_RECORDER
    { MENU_SETTINGS, SETTINGS_RECORDER, S_RECORDER },
#endif
#ifdef CONFIG_APRS
    { MENU_SETTINGS, SETTINGS_APRS, S_APRS },
#ifdef CONFIG_APRS_AUTO
    { SETTINGS_APRS, SETTINGS_APRS_BEACON, 0 },
#endif
#endif
#ifdef CONFIG_PIN_LOCK
    { MENU_SETTINGS, SETTINGS_SECURITY, S_SECURITY },
#endif
    { MENU_SETTINGS, SETTINGS_ACCESSIBILITY, S_ACCESSIBILITY },
    { MENU_SETTINGS, SETTINGS_RESET2DEFAULTS, S_RESET2DEFAULTS },
#ifdef CONFIG_BOOTLOADER_ENTRY
    { MENU_SETTINGS, SETTINGS_BOOTLOADER, S_BOOTLOADER },
#endif
};

/*
 * The row of menu that opens screen, 0 if none does.
 */
static uint8_t _ui_menuRowOf(const uint8_t menu, const uint8_t screen)
{
    for (size_t i = 0; i < ARRAY_SIZE(menuRows); i++) {
        if ((menuRows[i].menu == menu) && (menuRows[i].screen == screen))
            return menuRows[i].row;
    }

    return 0;
}

static void _ui_menuBack(uint8_t prev_state)
{
    if(ui_state.edit_mode)
    {
        ui_state.edit_mode = false;
    }
    else
    {
        // Back on the row of the previous menu that opened this screen
        ui_state.menu_selected = _ui_menuRowOf(prev_state, state.ui_screen);
        state.ui_screen = prev_state;
        vp_playMenuBeepIfNeeded(true);
    }
}

// Settings > Save Settings was pressed: saved by ui_flushSettings()
static bool saveAsked;
#ifdef CONFIG_BOOTLOADER_ENTRY
// Settings > Bootloader was confirmed: done by ui_flushSettings()
static bool bootloaderAsked;
#endif

#ifdef CONFIG_USB_MTP
/*
 * Where the USB Files screen goes back to: Settings > Radio or the menu.
 */
static uint8_t usbFilesBackScreen;
static uint8_t usbFilesBackSelected;

static bool usbFilesRedraw; ///< The screen changes: shown to the PC.

/*
 * @return true when what USB Files shows changed since the last call.
 */
static bool _ui_usbFilesChanged(void)
{
    static enum usbSyncPhase shown;
    const enum usbSyncPhase phase = usbSync_phase();
    const bool changed = usbFilesRedraw || (phase != shown);

    shown = phase;
    usbFilesRedraw = false;
    return changed;
}

static void _ui_usbFilesOpen(void)
{
    // Shown by ui_flushSettings(); on failure the screen says so
    usbSync_open();
    usbFilesBackScreen = state.ui_screen;
    usbFilesBackSelected = ui_state.menu_selected;
    state.ui_screen = SETTINGS_USB_FILES;
}

static void _ui_usbFilesStop(void)
{
    const bool shown = usbFiles_active();

    usbFiles_stop();
    usbSync_close(shown);
}

static void _ui_usbFilesBack(void)
{
    state.ui_screen = usbFilesBackScreen;
    ui_state.menu_selected = usbFilesBackSelected;
}
#endif

/*
 * The list of sections of Settings > Radio: Enter opens one.
 */
static void _ui_radioSectionKey(kbd_msg_t msg)
{
    if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
        _ui_menuUp(_ui_radioCount(&ui_state));
    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
        _ui_menuDown(_ui_radioCount(&ui_state));
    else if(msg.keys & KEY_ENTER)
    {
        ui_state.radio_section = ui_state.menu_selected;
        ui_state.menu_selected = 0;
        vp_playMenuBeepIfNeeded(true);
    }
    else if(msg.keys & KEY_ESC)
        _ui_menuBack(MENU_SETTINGS);
}

void _ui_textInputReset(char *buf, size_t bufSize)
{
    ui_state.input_number = 0;
    ui_state.input_position = 0;
    ui_state.input_set = 0;
    ui_state.last_keypress = 0;
    memset(buf, 0, bufSize);
    buf[0] = '_';
}

void _ui_textInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg,
                         bool callsign)
{
    long long now = getTick();
    // Get currently pressed number key
    uint8_t num_key = input_getPressedChar(msg);

    bool key_timeout = ((now - ui_state.last_keypress) >= input_longPressMs());
    bool same_key = ui_state.input_number == num_key;
    // Get number of symbols related to currently pressed key
    uint8_t num_symbols = 0;
    if(callsign)
    {
        num_symbols = strlen(symbols_ITU_T_E161_callsign[num_key]);
        if(num_symbols == 0)
            return;
    }
    else
        num_symbols = strlen(symbols_ITU_T_E161[num_key]);

    // Return if max length is reached or finished editing last character
    if((ui_state.input_position >= max_len) || ((ui_state.input_position == (max_len-1)) && (key_timeout || !same_key)))
        return;

    // Skip keypad logic for first keypress
    if(ui_state.last_keypress != 0)
    {
        // Same key pressed and timeout not expired: cycle over chars of current key
        if(same_key && !key_timeout)
        {
            ui_state.input_set = (ui_state.input_set + 1) % num_symbols;
        }
        // Different key pressed: save current char and change key
        else
        {
            ui_state.input_position += 1;
            ui_state.input_set = 0;
        }
    }
    // Show current character on buffer
    if(callsign)
        buf[ui_state.input_position] = symbols_ITU_T_E161_callsign[num_key][ui_state.input_set];
    else
    {
        buf[ui_state.input_position] = symbols_ITU_T_E161[num_key][ui_state.input_set];
    }
    // Announce the character
    vp_announceInputChar(buf[ui_state.input_position]);
    // Update reference values
    ui_state.input_number = num_key;
    ui_state.last_keypress = now;
}

/* Digits-only input, one key press per digit, used for numeric IDs. */
void _ui_numInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg)
{
    uint8_t num_key = input_getPressedChar(msg);
    if(num_key > 9)
        return;

    if(ui_state.last_keypress != 0)
    {
        if(ui_state.input_position >= (max_len - 1))
            return;

        ui_state.input_position += 1;
    }

    buf[ui_state.input_position] = '0' + num_key;
    vp_announceInputChar(buf[ui_state.input_position]);
    ui_state.input_number = num_key;
    ui_state.last_keypress = getTick();
}

void _ui_textInputConfirm(char *buf)
{
    buf[ui_state.input_position + 1] = '\0';
}

void _ui_textInputDel(char *buf)
{
    // announce the char about to be backspaced.
    // Note this assumes editing callsign.
    // If we edit a different buffer which allows the underline char, we may
    // not want to exclude it, but when editing callsign, we do not want to say
    // underline since it means the field is empty.
    uint8_t deletePosition = ui_state.input_position;
    if ((buf[deletePosition] == '\0') && (deletePosition > 0U))
        deletePosition--;

    if (buf[deletePosition] && (buf[deletePosition] != '_'))
        vp_announceInputChar(buf[deletePosition]);

    buf[deletePosition] = '\0';
    ui_state.input_position = deletePosition;
    ui_state.last_keypress = 0;
    ui_state.input_set = 0;
}

#if defined(CONFIG_SELCALL) || defined(CONFIG_PIN_LOCK) || defined(CONFIG_YSF) \
    || defined(CONFIG_NXDN) || defined(CONFIG_DSTAR)
/*
 * Add a typed digit to a number setting; one too many starts anew.
 */
static void _ui_typeNumber(const kbd_msg_t msg, const uint16_t id)
{
    const struct settingInfo *info = settings_info(id);
    const uint8_t digit = input_getPressedNumber(msg);
    int64_t value;

    if (settings_getNumber(&state.settings, id, &value) < 0)
        return;

    value = (value * 10) + digit;
    if (value > info->max)
        value = digit;
    settings_setNumber(&state.settings, id, value);
}

/*
 * A settings list of numbers and digit strings: numbers step as on any
 * settings list, strings are typed on the keypad and kept when they have
 * at least minDigits digits and the setting takes them. With letters the
 * strings are texts, not digits.
 */
static void _ui_digitsListKey(const kbd_msg_t msg, bool *sync_rtx,
                              const uint16_t *ids, const uint8_t count,
                              const size_t minDigits, const bool letters)
{
    const uint16_t id = ids[ui_state.menu_selected];
    const struct settingInfo *info = settings_info(id);
    const bool text = (info->type == SETTING_STRING);
    char *buf = ui_state.new_callsign;

    if (!ui_state.edit_mode) {
        if (msg.keys & KEY_ENTER) {
            ui_state.edit_mode = true;
            if (text)
                _ui_textInputReset(buf, sizeof(ui_state.new_callsign));
        } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
            _ui_menuUp(count);
        } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
            _ui_menuDown(count);
        } else if (msg.keys & KEY_ESC) {
            _ui_menuBack(MENU_SETTINGS);
        }
        return;
    }

    if (msg.keys & KEY_ESC) {
        ui_state.edit_mode = false;
    } else if (!text) {
        if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
            _ui_settingsListChange(id, true);
        else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
            _ui_settingsListChange(id, false);
        else if (msg.keys & KEY_ENTER)
            ui_state.edit_mode = false;
        else if (input_isNumberPressed(msg))
            _ui_typeNumber(msg, id);
        *sync_rtx = true;
    } else if (msg.keys & KEY_ENTER) {
        _ui_textInputConfirm(buf);
        // The cursor alone is nothing typed
        const size_t len = (strcmp(buf, "_") == 0) ? 0 : strlen(buf);
        if (len >= minDigits)
            settings_setData(&state.settings, id, (const uint8_t *)buf, len);
        ui_state.edit_mode = false;
        *sync_rtx = true;
    } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        _ui_textInputDel(buf);
    } else if (letters && input_isCharPressed(msg)) {
        // Callsigns in capitals, the longer texts as they are typed
        const size_t size = (size_t)info->max;
        const bool callsign = size <= sizeof(state.settings.callsign);
        _ui_textInputKeypad(buf, (uint8_t)(size - 1), msg, callsign);
    } else if (!letters && input_isNumberPressed(msg)) {
        _ui_numInputKeypad(buf, (uint8_t)(info->max - 1), msg);
    }
}
#endif

#ifdef CONFIG_USB_NET
/*
 * Step a setting with Enter, Left or Right.
 */
static void _ui_netStepKey(const kbd_msg_t msg, const uint16_t id)
{
    if (id >= SETTING_COUNT)
        return;
    if (msg.keys & (KEY_ENTER | KEY_RIGHT))
        _ui_settingsListChange(id, true);
    else if (msg.keys & KEY_LEFT)
        _ui_settingsListChange(id, false);
}

#ifdef CONFIG_NET_SERVICES
/*
 * Whether a typed address will do: the DNS server may be a DMR ID as well.
 */
static bool _ui_netIpValid(const uint16_t id, const char *text)
{
    uint32_t ip;
    uint32_t mask;

    if ((text[0] == '\0') || netAddress_parse(text, &ip, &mask))
        return true;

    return (id == SETTING_NET_DNS)
        && (text[strspn(text, "0123456789")] == '\0');
}

/*
 * Typing an address, with * for the dot and # for the slash. One that is not
 * valid is not taken and stays to go on with.
 */
static void _ui_netIpKey(const kbd_msg_t msg, const uint16_t id)
{
    char *buf = ui_state.new_sms_text;
    const size_t len = strlen(buf);
    const size_t max = (id == SETTING_NET_DNS) ? SETTINGS_NET_DNS_MAX :
                                                 SETTINGS_NET_IP_MAX;
    char c = '\0';

    if (msg.keys & KEY_ESC) {
        ui_state.edit_mode = false;
    } else if (msg.keys & KEY_ENTER) {
        if (_ui_netIpValid(id, buf)
            && (settings_setData(&state.settings, id, (const uint8_t *)buf,
                                 len)
                == 0))
            ui_state.edit_mode = false;
    } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        if (len > 0)
            buf[len - 1] = '\0';
    } else if (msg.keys & KEY_STAR) {
        c = '.';
    } else if (msg.keys & KEY_HASH) {
        c = '/';
    } else if (input_isNumberPressed(msg)) {
        c = '0' + input_getPressedNumber(msg);
    }
    if ((c != '\0') && (len < max)) {
        buf[len] = c;
        buf[len + 1] = '\0';
    }

    if (ui_state.edit_mode == false)
        memset(buf, 0, sizeof(ui_state.new_sms_text));
}

/*
 * Typing a network password, the selected one: nothing typed removes it, one too short is
 * not taken and stays to go on with.
 */
static void _ui_netPasswordKey(const kbd_msg_t msg)
{
    char *buf = ui_state.new_sms_text;

    if (msg.keys & KEY_ESC) {
        ui_state.edit_mode = false;
    } else if (msg.keys & KEY_ENTER) {
        const size_t len = (strcmp(buf, "_") == 0) ? 0 : strlen(buf);
        const uint16_t id = _ui_usbNetSetting(ui_state.menu_selected);
        if (settings_setData(&state.settings, id,
                             (const uint8_t *)buf, len) == 0)
            ui_state.edit_mode = false;
    } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        _ui_textInputDel(buf);
    } else if (input_isCharPressed(msg)) {
        _ui_textInputKeypad(buf, SETTINGS_NET_PASSWORD_MAX, msg, false);
    }

    // Not left in the text of the next message
    if (ui_state.edit_mode == false)
        memset(buf, 0, sizeof(ui_state.new_sms_text));
}

/*
 * Typing the second DMR ID: nothing typed is none. One too high is not taken
 * and stays to go on with.
 */
static void _ui_netIdKey(const kbd_msg_t msg)
{
    static const size_t digitsMax = 8;
    char *buf = ui_state.new_sms_text;
    const size_t len = strlen(buf);

    if (msg.keys & KEY_ESC) {
        ui_state.edit_mode = false;
    } else if (msg.keys & KEY_ENTER) {
        const unsigned long id = strtoul(buf, NULL, 10);
        if (id <= NETCARD_ID_MAX) {
            state.settings.netAirId = id;
            ui_state.edit_mode = false;
        }
    } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        if (len > 0)
            buf[len - 1] = '\0';
    } else if (input_isNumberPressed(msg) && (len < digitsMax)) {
        buf[len] = '0' + input_getPressedNumber(msg);
        buf[len + 1] = '\0';
    }

    if (ui_state.edit_mode == false)
        memset(buf, 0, sizeof(ui_state.new_sms_text));
}

/*
 * A list of settings below USB Network.
 */
static void _ui_netListKey(const kbd_msg_t msg, const uint16_t setting,
                           const uint8_t count)
{
    if (msg.keys & (KEY_UP | KNOB_LEFT))
        _ui_menuUp(count);
    else if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
        _ui_menuDown(count);
    else if (msg.keys & KEY_ESC)
        _ui_menuBack(SETTINGS_USB_NET);
    else
        _ui_netStepKey(msg, setting);
}

static void _ui_netAirKey(const kbd_msg_t msg)
{
    const uint16_t id = _ui_netAirSetting(ui_state.menu_selected);

    if (ui_state.edit_mode) {
        _ui_netIdKey(msg);
    } else if ((id == SETTING_NET_AIR_ID)
               && (msg.keys & (KEY_ENTER | KEY_LEFT | KEY_RIGHT))) {
        memset(ui_state.new_sms_text, 0, sizeof(ui_state.new_sms_text));
        ui_state.edit_mode = true;
    } else {
        _ui_netListKey(msg, id, NET_AIR_ITEMS);
    }
}
#endif

static void _ui_usbNetKey(const kbd_msg_t msg)
{
#ifdef CONFIG_NET_SERVICES
    if (ui_state.edit_mode) {
        if (_ui_usbNetIsPassword(ui_state.menu_selected))
            _ui_netPasswordKey(msg);
        else
            _ui_netIpKey(msg, _ui_usbNetSetting(ui_state.menu_selected));
        return;
    }
    if ((msg.keys & KEY_ENTER)
        && ((ui_state.menu_selected == USB_NET_ITEM_OWN_IP)
            || (ui_state.menu_selected == USB_NET_ITEM_DNS))) {
        sniprintf(ui_state.new_sms_text, sizeof(ui_state.new_sms_text), "%s",
                  (ui_state.menu_selected == USB_NET_ITEM_DNS) ?
                      state.settings.netDns :
                      state.settings.netIp);
        ui_state.edit_mode = true;
        return;
    }
    if ((msg.keys & KEY_ENTER)
        && _ui_usbNetIsPassword(ui_state.menu_selected)) {
        _ui_textInputReset(ui_state.new_sms_text,
                           sizeof(ui_state.new_sms_text));
        ui_state.edit_mode = true;
        return;
    }
    if ((msg.keys & KEY_ENTER)
        && ((ui_state.menu_selected == USB_NET_ITEM_PAGES)
            || (ui_state.menu_selected == USB_NET_ITEM_AIR)
            || (ui_state.menu_selected == USB_NET_ITEM_LIST))) {
        if (ui_state.menu_selected == USB_NET_ITEM_PAGES)
            state.ui_screen = SETTINGS_NET_PAGES;
        else if (ui_state.menu_selected == USB_NET_ITEM_AIR)
            state.ui_screen = SETTINGS_NET_AIR;
        else
            state.ui_screen = SETTINGS_NET_LIST;
        ui_state.menu_selected = 0;
        return;
    }
#endif

    if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        _ui_menuUp(USB_NET_ITEM_COUNT);
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        _ui_menuDown(USB_NET_ITEM_COUNT);
    } else if (msg.keys & KEY_ESC) {
        usbNet_stop();
        _ui_menuBack(MENU_TOP);
    } else {
        const uint16_t id = _ui_usbNetSetting(ui_state.menu_selected);
        const struct settingInfo *info = settings_info(id);
        if ((info != NULL) && (info->type != SETTING_STRING))
            _ui_netStepKey(msg, id);
    }
}

/*
 * Whether a screen of USB Network is shown: it runs as long as that.
 */
static bool _ui_usbNetShown(void)
{
#ifdef CONFIG_NET_SERVICES
    if ((state.ui_screen == SETTINGS_NET_PAGES)
        || (state.ui_screen == SETTINGS_NET_AIR)
        || (state.ui_screen == SETTINGS_NET_LIST))
        return true;
#endif
#ifdef CONFIG_NET_CLIENTS
    if ((state.ui_screen == TOOLS) && _ui_netWayOnUsb())
        return true;
#endif
    return state.ui_screen == SETTINGS_USB_NET;
}
#endif

#ifdef CONFIG_PIN_LOCK
/*
 * The power-on lock screen: digits typed, the arrows or Esc delete one,
 * Enter checks them. Digits are not read aloud. The right PIN gives back
 * the screen below and the TX it allows.
 */
static void _ui_pinLockKey(const kbd_msg_t msg)
{
    char *entry = ui_state.pin_entry;
    const size_t len = strlen(entry);

    if (msg.long_press)
        return;

    if (input_isNumberPressed(msg)) {
        if (len < SETTINGS_PIN_MAX)
            entry[len] = (char)('0' + input_getPressedChar(msg));
        ui_state.pin_wrong = false;
    } else if ((msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT
                            | KEY_ESC))
               && (len > 0)) {
        entry[len - 1] = '\0';
    } else if (msg.keys & KEY_ENTER) {
        const bool right = (strcmp(entry, state.settings.pin) == 0);
        memset(entry, 0, sizeof(ui_state.pin_entry));
        ui_state.pin_wrong = !right;
        if (right) {
            ui_state.pin_locked = false;
        }
    }
}
#endif

static void _ui_numberInputKeypad(uint32_t *num, kbd_msg_t msg)
{
    long long now = getTick();

#ifdef CONFIG_UI_NO_KEYBOARD
    // If knob is turned, increment or Decrement
    if (msg.keys & KNOB_LEFT)
    {
        *num = *num + 1;
        if (*num % 10 == 0)
            *num = *num - 10;
    }

    if (msg.keys & KNOB_RIGHT)
    {
        if (*num == 0)
            *num = 9;
        else
        {
            *num = *num - 1;
            if (*num % 10 == 9)
                *num = *num + 10;
        }
    }

    // If enter is pressed, advance to the next digit
    if (msg.keys & KEY_ENTER)
    {
        uint32_t tmp = 0;
        if (!__builtin_mul_overflow(*num, 10, &tmp))
            *num = tmp;
    }

    // Announce the character
    vp_announceInputChar('0' + *num % 10);

    // Update reference values
    ui_state.input_number = *num % 10;
#else
    // Get currently pressed number key
    uint8_t num_key = input_getPressedNumber(msg);

    uint32_t tmp = 0;

    // Add a another digit onto the offset only if
    // it won't cause an overflow
    if (__builtin_mul_overflow(*num, 10, &tmp) ||
        __builtin_add_overflow(tmp, num_key, &tmp))
        return;

    *num = tmp;

    // Announce the character
    vp_announceInputChar('0' + num_key);

    // Update reference values
    ui_state.input_number = num_key;
#endif

    ui_state.last_keypress = now;
}

static void _ui_numberInputDel(uint32_t *num)
{
    // announce the digit about to be backspaced.
    vp_announceInputChar('0' + *num % 10);

    // Move back input cursor
    if(ui_state.input_position > 0)
        ui_state.input_position--;
    else
        ui_state.last_keypress = 0;

    ui_state.input_set = 0;
}

void ui_init()
{
    last_event_tick = getTick();
    redraw_needed = true;
    _ui_calculateLayout(&layout);
    layout_ready = true;
    // Initialize struct ui_state to all zeroes
    // This syntax is called compound literal
    // https://stackoverflow.com/questions/6891720/initialize-reset-struct-to-zero-null
    ui_state = (const struct ui_state_t){ 0 };
#ifdef CONFIG_PIN_LOCK
    // Locked with TX off before the rtx thread is first configured
    if (state.settings.pin[0] != '\0') {
        ui_state.pin_locked = true;
        state.uiTxDisable = true;
    }
#endif
#ifdef CONFIG_MISSED_CALLS
    _ui_missedInit();
#endif
}

#define BOOT_PICTURE "/config/boot.bmp" ///< BOOT_SCREEN_PICTURE

/*
 * The power-on screen with the callsign instead of the logo.
 */
static void _ui_drawBootCallsign(void)
{
    static const int16_t center = CONFIG_SCREEN_HEIGHT / 2;
    static const point_t name_pos = { 0, center / 2 };
    static const point_t call_pos = { 0, center + (center / 8) };
    static const point_t id_pos = { 0, center + (center / 2) };
#if CONFIG_SCREEN_HEIGHT > 64
    static const fontSize_t call_font = FONT_SIZE_16PT;
    static const fontSize_t small_font = FONT_SIZE_8PT;
#else
    static const fontSize_t call_font = FONT_SIZE_12PT;
    static const fontSize_t small_font = FONT_SIZE_6PT;
#endif

    gfx_print(name_pos, small_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_ACCENT), "OpenRTX");
    _ui_printFitted(call_pos, call_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s",
                    state.settings.callsign);
#ifdef CONFIG_DMR
    if (state.settings.dmr_id != 0)
        gfx_print(id_pos, small_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "DMR %lu",
                  (unsigned long)state.settings.dmr_id);
#else
    (void)id_pos;
#endif
}

void ui_drawSplashScreen()
{
    theme_apply(themeDue(&state), state.settings.themeCustom);
    gfx_clearScreen();

#ifdef CONFIG_BOOT_PICTURE
    if ((settings_bootScreen(&state.settings) == BOOT_SCREEN_PICTURE)
        && _ui_imageShow(BOOT_PICTURE)) {
        vp_announceSplashScreen();
        return;
    }
#endif

    if ((settings_bootScreen(&state.settings) == BOOT_SCREEN_CALLSIGN)
        && (state.settings.callsign[0] != '\0')) {
        _ui_drawBootCallsign();
        vp_announceSplashScreen();
        return;
    }

    #if CONFIG_SCREEN_HEIGHT > 64
    static const point_t    logo_orig = {0, (CONFIG_SCREEN_HEIGHT / 2) - 6};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_12PT;
    static const fontSize_t call_font = FONT_SIZE_8PT;
    #else
    static const point_t    logo_orig = {0, 19};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_8PT;
    static const fontSize_t call_font = FONT_SIZE_6PT;
    #endif

    gfx_print(logo_orig, logo_font, TEXT_ALIGN_CENTER, theme_color(THEME_ACCENT), "O P N\nR T X");
    gfx_print(call_orig, call_font, TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), state.settings.callsign);

    vp_announceSplashScreen();
}

void ui_saveState()
{
    last_state = state;
}

#ifdef CONFIG_GPS
static uint16_t priorGPSSpeed = 0;
static int16_t  priorGPSAltitude = 0;
static int16_t  priorGPSDirection = 500; // impossible value init.
static uint8_t  priorGPSFixQuality= 0;
static uint8_t  priorGPSFixType = 0;
static uint8_t  priorSatellitesInView = 0;
static uint32_t vpGPSLastUpdate = 0;

static enum vpGPSInfoFlags GetGPSDirectionOrSpeedChanged()
{
    if (!state.settings.gps_enabled)
        return vpGPSNone;

    uint32_t now = getTick();
    if (now - vpGPSLastUpdate < 8000)
        return vpGPSNone;

    enum vpGPSInfoFlags whatChanged = vpGPSNone;

    if (state.gps_data.fix_quality != priorGPSFixQuality)
    {
        whatChanged |= vpGPSFixQuality;
        priorGPSFixQuality= state.gps_data.fix_quality;
    }

    if (state.gps_data.fix_type != priorGPSFixType)
    {
        whatChanged |= vpGPSFixType;
        priorGPSFixType = state.gps_data.fix_type;
    }

    if (state.gps_data.speed != priorGPSSpeed)
    {
        whatChanged |= vpGPSSpeed;
        priorGPSSpeed = state.gps_data.speed;
    }

    if (state.gps_data.altitude != priorGPSAltitude)
    {
        whatChanged |= vpGPSAltitude;
        priorGPSAltitude = state.gps_data.altitude;
    }

    if (state.gps_data.tmg_true != priorGPSDirection)
    {
        whatChanged |= vpGPSDirection;
        priorGPSDirection = state.gps_data.tmg_true;
    }

    if (state.gps_data.satellites_in_view != priorSatellitesInView)
    {
        whatChanged |= vpGPSSatCount;
        priorSatellitesInView = state.gps_data.satellites_in_view;
    }

    if (whatChanged)
        vpGPSLastUpdate=now;

    return whatChanged;
}
#endif // CONFIG_GPS

#ifdef CONFIG_SMS_HISTORY
/*
 * Keep a message for the history, stamped with the time; stored after the
 * FSM runs (ui_flushSmsHistory()). Dropped when memory is short.
 */
static void _ui_sms_queue(struct sms_history_entry *entry,
                          const uint32_t generation)
{
    const datetime_t t = state.time;

    entry->minutes = sms_history_minutes(2000U + t.year, (uint8_t)t.month,
                                         (uint8_t)t.date, (uint8_t)t.hour,
                                         (uint8_t)t.minute);
    for (size_t i = 0; i < SMS_PENDING; i++) {
        if (pendingSms[i] != NULL)
            continue;
        pendingSms[i] = malloc(sizeof(*pendingSms[i]));
        if (pendingSms[i] != NULL) {
            pendingSms[i]->generation = generation;
            pendingSms[i]->entry = *entry;
        }
        return;
    }
}

/*
 * Messenger transport matching the mode of the current channel or VFO, RTTY
 * when that mode carries no messages.
 */
static uint8_t _ui_sms_defaultTransport(void)
{
    switch (state.channel.mode) {
        case OPMODE_POCSAG:
            return SMS_TRANSPORT_POCSAG;
#ifdef CONFIG_APRS
        case OPMODE_APRS:
            return SMS_TRANSPORT_APRS;
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:
            return SMS_TRANSPORT_M17;
#endif
#ifdef CONFIG_DMR
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return SMS_TRANSPORT_DMR;
#endif
#ifdef CONFIG_CW
        case OPMODE_CW:
            return SMS_TRANSPORT_CW;
#endif
        default:
            return SMS_TRANSPORT_RTTY;
    }
}

#ifdef CONFIG_CW
/*
 * Transports the CW mode sends, from the CW message: no recipient.
 */
static bool _ui_sms_keyed(const uint8_t transport)
{
    return (transport == SMS_TRANSPORT_CW) || (transport == SMS_TRANSPORT_HELL)
           || (transport == SMS_TRANSPORT_DTMF)
           || (transport == SMS_TRANSPORT_SELCALL);
}

static uint8_t _ui_sms_keyedRequest(const uint8_t transport)
{
    if (transport == SMS_TRANSPORT_HELL)
        return SMS_TX_REQUEST_HELL;
    if (transport == SMS_TRANSPORT_DTMF)
        return SMS_TX_REQUEST_DTMF;
    if (transport == SMS_TRANSPORT_SELCALL)
        return SMS_TX_REQUEST_SELCALL;
    return SMS_TX_REQUEST_CW;
}
#endif

/*
 * Transports addressed with a callsign rather than a number.
 */
static bool _ui_sms_callsignRecipient(const uint8_t transport)
{
    return (transport == SMS_TRANSPORT_APRS) || (transport == SMS_TRANSPORT_M17);
}

/*
 * Whether letters are typed for the recipient: also for mesh, after #.
 */
static bool _ui_sms_typesCall(void)
{
    return _ui_sms_callsignRecipient(ui_state.sms_transport)
        || ui_state.sms_target_call;
}

/*
 * Longest message a transport carries.
 */
static uint8_t _ui_sms_textMax(const uint8_t transport)
{
    switch (transport) {
#ifdef CONFIG_RTTY
        case SMS_TRANSPORT_RTTY:
            return RTTY_SMS_TEXT_MAX;
#endif
#ifdef CONFIG_APRS
        case SMS_TRANSPORT_APRS:
            return APRS_MESSAGE_MAX_LENGTH;
#endif
#ifdef CONFIG_DMR
        case SMS_TRANSPORT_DMR:
        case SMS_TRANSPORT_DMR_STANDARD:
        case SMS_TRANSPORT_DMR_ETSI:
        case SMS_TRANSPORT_DMR_HYTERA:
        case SMS_TRANSPORT_DMR_DEFINED:
            return DMR_SMS_TEXT_MAX;
#endif
#ifdef CONFIG_M17
        case SMS_TRANSPORT_M17:
            return M17_SMS_TEXT_MAX;
        case SMS_TRANSPORT_MESH:
            return MESH_WRAP_TEXT_MAX;
#endif
#ifdef CONFIG_CW
        case SMS_TRANSPORT_CW:
        case SMS_TRANSPORT_HELL:
        case SMS_TRANSPORT_DTMF:
        case SMS_TRANSPORT_SELCALL:
            return CW_MAX_TEXT_LENGTH;
#endif
        default:
            return POCSAG_MAX_MESSAGE_LENGTH;
    }
}

/*
 * Select a transport, with its usual recipient: the sender of the message
 * replied to, or the last one used.
 */
static void _ui_sms_setTransport(ui_state_t *ui_state, const uint8_t transport,
                                 const struct sms_history_entry *reply)
{
    bool replyOk = (reply != NULL) && (reply->transport == transport);
    uint32_t recipient;

    ui_state->sms_transport = transport;
    memset(ui_state->new_sms_target, 0, sizeof(ui_state->new_sms_target));

    switch (transport) {
#ifdef CONFIG_APRS
        case SMS_TRANSPORT_APRS: {
            const char *to = state.settings.aprs_message_to;
            if (state.messengerDestinationCall[0] != '\0')
                to = state.messengerDestinationCall; // Last APRS addressee
            if (replyOk && (reply->source_call[0] != '\0'))
                to = reply->source_call;
            strncpy(ui_state->new_sms_target, to,
                    sizeof(ui_state->new_sms_target) - 1U);
            return;
        }
#endif
#ifdef CONFIG_M17
        case SMS_TRANSPORT_M17: {
            const char *to = state.settings.m17_dest;
            if (replyOk && (reply->source_call[0] != '\0'))
                to = reply->source_call;
            strncpy(ui_state->new_sms_target, to,
                    sizeof(ui_state->new_sms_target) - 1U);
            return;
        }
#endif
#ifdef CONFIG_CW
        case SMS_TRANSPORT_CW:
        case SMS_TRANSPORT_HELL:
        case SMS_TRANSPORT_DTMF:
        case SMS_TRANSPORT_SELCALL:
            return; // Not addressed
#endif
#ifdef CONFIG_DMR
        case SMS_TRANSPORT_DMR:
        case SMS_TRANSPORT_DMR_STANDARD:
        case SMS_TRANSPORT_DMR_ETSI:
        case SMS_TRANSPORT_DMR_HYTERA:
        case SMS_TRANSPORT_DMR_DEFINED:
            recipient = state.dmrSmsDestination;
            break;
#endif
        case SMS_TRANSPORT_RTTY:
            recipient = state.settings.rtty_sms_destination;
            break;
        case SMS_TRANSPORT_MESH:
            recipient = MESH_BROADCAST;
            break;
        default:
            recipient = state.settings.pocsag_ric;
            break;
    }

    if (replyOk && (reply->source != 0U))
        recipient = reply->source;

    if (recipient != 0U)
        sniprintf(ui_state->new_sms_target, sizeof(ui_state->new_sms_target),
                  "%lu", (unsigned long)recipient);
}

static void _ui_sms_beginCompose(ui_state_t *ui_state,
                                 const uint8_t transport,
                                 const struct sms_history_entry *reply)
{
    _ui_sms_setTransport(ui_state, transport, reply);
    memset(ui_state->new_sms_text, 0, sizeof(ui_state->new_sms_text));

    ui_state->menu_selected = SMS_COMPOSE_RECIPIENT;
    ui_state->edit_sms_target = false;
    ui_state->edit_sms_text = false;
    state.ui_screen = SMS_COMPOSE;
}

/*
 * The modes of a new message. In a channel whose mode has no messages the
 * short list starts on the mode used last, or at its top.
 */
static void _ui_sms_new(ui_state_t *ui_state)
{
    uint8_t transport = _ui_sms_defaultTransport();

    if ((transport == SMS_TRANSPORT_RTTY)
        && (state.settings.msgAllModes == 0))
        transport = ui_state->sms_transport;

    _ui_msgModesShow(ui_state, transport);
}

/*
 * Messages of the inbox on screen, which are those loaded.
 */
static uint8_t _ui_sms_inboxRows(void)
{
    uint8_t rows = _ui_menuRows() / _ui_msgInboxLines();

    if (rows > ARRAY_SIZE(ui_state.sms_history))
        rows = ARRAY_SIZE(ui_state.sms_history);

    return rows;
}

/*
 * Load the rows from message first on, from the rows loaded: the inbox
 * holds thousands of messages, of which only the rows on screen are read.
 */
static void _ui_sms_loadRows(ui_state_t *ui_state, const uint16_t first)
{
    struct sms_history_entry *rows = ui_state->sms_history;
    const uint8_t count = _ui_sms_inboxRows();
    uint16_t slot = ui_state->sms_inbox_newest;
    bool older = true;
    size_t read = 0U;

    // Moves of one row start from the rows loaded, when a screen of them is
    const bool loaded = (count > 1U) && (ui_state->sms_history_count == count);

    if (loaded && (first == (ui_state->sms_inbox_first + 1U))) {
        // One row down: on from the second row
        slot = rows[1].slot;
    } else if (loaded && ((first + 1U) == ui_state->sms_inbox_first)) {
        // One row up: the message before the first row, then on from it
        struct sms_history_entry newer[2];
        if ((sms_history_default_read_from(rows[0].slot, false, newer, 2U,
                                           &read) == 0)
            && (read == 2U))
            slot = newer[1].slot;
    } else if (first > 0U) {
        // The last rows: from the oldest message, then in reverse
        slot = ui_state->sms_inbox_oldest;
        older = false;
    }

    if (sms_history_default_read_from(slot, older, rows, count, &read) < 0)
        read = 0U;

    for (size_t i = 0U; (older == false) && (i < (read / 2U)); i++) {
        struct sms_history_entry swap = rows[i];
        rows[i] = rows[read - 1U - i];
        rows[read - 1U - i] = swap;
    }

    ui_state->sms_history_count = (uint8_t)read;
    ui_state->sms_inbox_first = first;
}

/*
 * Select a message, scrolling as menu lists do: the selection is on the
 * last row once past the first screen.
 */
static void _ui_sms_inboxSelect(ui_state_t *ui_state, const uint16_t selected)
{
    const uint8_t rows = _ui_sms_inboxRows();
    uint16_t first = 0U;

    if (selected >= rows)
        first = selected - rows + 1U;

    ui_state->sms_inbox_selected = selected;
    if (first != ui_state->sms_inbox_first)
        _ui_sms_loadRows(ui_state, first);
}

#ifdef CONFIG_SSTV_SAVE
// Most pictures listed: the largest count kept
#define SSTV_LIST_MAX 100U

/*
 * List the saved SSTV pictures, newest first, and show the list. A list left
 * by a screen that took over is freed first.
 */
static void _ui_sstv_loadPictures(ui_state_t *ui_state)
{
    free(ui_state->sstv_files);
    ui_state->sstv_file_count = 0;
    ui_state->sstv_files = malloc(SSTV_LIST_MAX * sizeof(struct sstvFileName));
    if (ui_state->sstv_files != NULL) {
        const int n = sstvFile_list(ui_state->sstv_files, SSTV_LIST_MAX);
        ui_state->sstv_file_count = (n > 0) ? n : 0;
    }

    ui_state->menu_selected = 0;
    state.ui_screen = SSTV_PICTURES;
}

static void _ui_sstv_closePictures(ui_state_t *ui_state)
{
    free(ui_state->sstv_files);
    ui_state->sstv_files = NULL;
    ui_state->sstv_file_count = 0;
    _ui_msgMenuShow(ui_state, SMS_MENU_SSTV_PICTURES);
}
#endif

static void _ui_sms_loadInbox(ui_state_t *ui_state)
{
    struct sms_history_span span;

    if (sms_history_default_span(&span) < 0)
        span.count = 0U;

    ui_state->sms_inbox_total = (uint16_t)span.count;
    ui_state->sms_inbox_newest = span.newest;
    ui_state->sms_inbox_oldest = span.oldest;
    ui_state->sms_inbox_selected = 0U;
    ui_state->sms_history_selected = 0U;
    ui_state->sms_history_count = 0U;
    ui_state->menu_selected = 0U;
    _ui_sms_loadRows(ui_state, 0U);
    state.ui_screen = SMS_INBOX;
}

/*
 * Numeric recipient of the message being composed, from 1 to max.
 */
static bool _ui_sms_recipientId(const ui_state_t *ui_state,
                                const unsigned long max, uint32_t *id)
{
    char *end = NULL;
    const unsigned long value = strtoul(ui_state->new_sms_target, &end, 10);

    if ((end == ui_state->new_sms_target) || (*end != '\0') || (value == 0UL)
        || (value > max))
        return false;

    *id = (uint32_t)value;
    return true;
}

/*
 * Hand a message over to a mode that has a message setting of its own, which
 * is left as it is.
 */
static void _ui_sms_setMessengerText(const char *text, const size_t length)
{
    memset(state.messengerText, 0, sizeof(state.messengerText));
    memcpy(state.messengerText, text, length);
}

/*
 * Keep the message being sent in the history, flagged as sent.
 */
static void _ui_sms_recordSent(const ui_state_t *ui_state,
                               const bool encrypted)
{
    struct sms_history_entry sent;

    memset(&sent, 0, sizeof(sent));
    sent.transport = ui_state->sms_transport;
    sent.flags = SMS_HISTORY_SENT;
    if (encrypted)
        sent.flags |= SMS_HISTORY_ENCRYPTED;
    sent.text_length = (uint8_t)strlen(ui_state->new_sms_text);
    memcpy(sent.text, ui_state->new_sms_text, sent.text_length);
    strncpy(sent.source_call, state.settings.callsign,
            sizeof(sent.source_call) - 1U);
    if (_ui_sms_callsignRecipient(sent.transport))
        strncpy(sent.destination_call, ui_state->new_sms_target,
                sizeof(sent.destination_call) - 1U);
    else
        sent.destination = (uint32_t)strtoul(ui_state->new_sms_target, NULL,
                                             10);

    _ui_msgFollow(&sent);
    _ui_sms_queue(&sent, 0U);
}

/*
 * Tell why the message is not sent, on the compose screen.
 *
 * @return false, for the caller to return.
 */
static bool _ui_sms_notSent(ui_state_t *ui_state, const char *why)
{
    _ui_msgNotice(ui_state, why);
    return false;
}

/*
 * The recipient is missing or out of range: select it, to correct it.
 */
static bool _ui_sms_badRecipient(ui_state_t *ui_state)
{
    ui_state->menu_selected = SMS_COMPOSE_RECIPIENT;
    return _ui_sms_notSent(ui_state, currentLanguage->msgCheckRecipient);
}

/*
 * Put the DMR ID of the callsign typed for a mesh message in its place, or
 * say why there is none.
 */
static void _ui_sms_findCall(ui_state_t *ui_state)
{
    char *target = ui_state->new_sms_target;
    uint32_t id;

    ui_state->sms_target_call = false;
    const int ret = callsignId_find(target, &id);
    if (ret == 0) {
        sniprintf(target, sizeof(ui_state->new_sms_target), "%lu",
                  (unsigned long)id);
        return;
    }

    target[0] = '\0';
    _ui_msgNotice(ui_state, (ret == -EEXIST) ? "Has several IDs" :
                                               "Callsign unknown");
}

#ifdef CONFIG_MSG_CRYPT
/*
 * Why a message to a contact with a key is not sent.
 */
static const char *_ui_sms_cryptProblem(const int error)
{
    switch (error) {
        case -ENOENT:
            return "Key is missing";
        case -EMSGSIZE:
            return "32 letters at most";
        default:
            return "Cannot encrypt";
    }
}
#endif

/*
 * Send the message composed, or tell on the screen why it cannot be.
 *
 * @return true if it is handed to its mode.
 */
static bool _ui_sms_send(ui_state_t *ui_state, bool *sync_rtx)
{
    state_ownChannel();
    if (state_rxOnly())
        return _ui_sms_notSent(ui_state, currentLanguage->msgRxOnly);

    const size_t textLength = strlen(ui_state->new_sms_text);
    if (textLength == 0U) {
        ui_state->menu_selected = SMS_COMPOSE_MESSAGE;
        return _ui_sms_notSent(ui_state, currentLanguage->msgEmpty);
    }
    if (textLength > _ui_sms_textMax(ui_state->sms_transport))
        return _ui_sms_notSent(ui_state, currentLanguage->msgNotSent);

    // What goes out: M17 and DMR messages can be encrypted
    const char *text = ui_state->new_sms_text;
#ifdef CONFIG_MSG_CRYPT
    char frame[MSG_CRYPT_FRAME_MAX + 1];
    const int crypt = msgCrypt_seal(ui_state->sms_transport,
                                    ui_state->new_sms_target, text, frame);
    if (crypt == -EINVAL)
        return _ui_sms_badRecipient(ui_state);
    if (crypt < 0)
        return _ui_sms_notSent(ui_state, _ui_sms_cryptProblem(crypt));
    if (crypt == MSG_CRYPT_SEALED)
        text = frame;
#endif
    state.smsReturnMode = state.channel.mode;

    uint32_t recipient = 0U;
    if (ui_state->sms_transport == SMS_TRANSPORT_POCSAG) {
        if (!_ui_sms_recipientId(ui_state, POCSAG_MAX_RIC, &recipient))
            return _ui_sms_badRecipient(ui_state);
        state.messengerDestination = recipient;
        _ui_sms_setMessengerText(ui_state->new_sms_text, textLength);
        state.channel.mode = OPMODE_POCSAG;
        state.smsTxRequest = SMS_TX_REQUEST_POCSAG;
#ifdef CONFIG_RTTY
    } else if (ui_state->sms_transport == SMS_TRANSPORT_RTTY) {
        // Always as an RTTY SMS, whatever the RTTY mode's SMS setting
        if (!_ui_sms_recipientId(ui_state, 0xFFFFFFUL, &recipient))
            return _ui_sms_badRecipient(ui_state);
        state.messengerDestination = recipient;
        _ui_sms_setMessengerText(ui_state->new_sms_text, textLength);
        state.channel.mode = OPMODE_RTTY;
        state.smsTxRequest = SMS_TX_REQUEST_RTTY;
#endif
#ifdef CONFIG_DMR
    } else if (sms_history_dmrFormat(ui_state->sms_transport) >= 0) {
        // On the DMR channel in use: others have no timeslot or colour code
        if (!rtx_isDmrMode(state.channel.mode))
            return _ui_sms_notSent(ui_state, currentLanguage->msgNeedsDmr);
        if (!_ui_sms_recipientId(ui_state, 0xFFFFFFUL, &recipient))
            return _ui_sms_badRecipient(ui_state);
        state.dmrSmsDestination = recipient;
        state.dmrSmsFormat = sms_history_dmrFormat(ui_state->sms_transport);
        memset(state.dmrSmsText, 0, sizeof(state.dmrSmsText));
        strncpy(state.dmrSmsText, text, sizeof(state.dmrSmsText) - 1U);
        state.smsTxRequest = SMS_TX_REQUEST_DMR;
#endif
#ifdef CONFIG_M17
    } else if (ui_state->sms_transport == SMS_TRANSPORT_M17) {
        // An empty callsign is a broadcast
        memset(state.m17SmsDestination, 0, sizeof(state.m17SmsDestination));
        strncpy(state.m17SmsDestination, ui_state->new_sms_target,
                sizeof(state.m17SmsDestination) - 1U);
        memset(state.m17SmsText, 0, sizeof(state.m17SmsText));
        strncpy(state.m17SmsText, text, sizeof(state.m17SmsText) - 1U);
        state.channel.mode = OPMODE_M17;
        state.smsTxRequest = SMS_TX_REQUEST_M17;
    } else if (ui_state->sms_transport == SMS_TRANSPORT_MESH) {
        // Over M17, to a station ID or to everybody (16777215)
        if (!_ui_sms_recipientId(ui_state, MESH_BROADCAST, &recipient))
            return _ui_sms_badRecipient(ui_state);
        memset(state.m17SmsDestination, 0, sizeof(state.m17SmsDestination));
        strncpy(state.m17SmsDestination, ui_state->new_sms_target,
                sizeof(state.m17SmsDestination) - 1U);
        memset(state.m17SmsText, 0, sizeof(state.m17SmsText));
        memcpy(state.m17SmsText, ui_state->new_sms_text, textLength);
        state.channel.mode = OPMODE_M17;
        state.smsTxRequest = SMS_TX_REQUEST_M17_MESH;
#endif
#ifdef CONFIG_CW
    } else if (_ui_sms_keyed(ui_state->sms_transport)) {
        // Sent by the CW mode
        if ((ui_state->sms_transport == SMS_TRANSPORT_DTMF)
            && !dtmf_valid(ui_state->new_sms_text, textLength))
            return _ui_sms_notSent(ui_state, currentLanguage->msgBadDtmf);
        if (ui_state->sms_transport == SMS_TRANSPORT_SELCALL) {
            if (!selcall_valid(ui_state->new_sms_text, textLength))
                return _ui_sms_notSent(ui_state, "Needs 5 digits");
            if (state.settings.selcallStd == SELCALL_OFF)
                return _ui_sms_notSent(ui_state, "Selcall is off");
        }
        _ui_sms_setMessengerText(ui_state->new_sms_text, textLength);
        state.channel.mode = OPMODE_CW;
        state.smsTxRequest = _ui_sms_keyedRequest(ui_state->sms_transport);
#endif
    #ifdef CONFIG_APRS
        } else if (ui_state->sms_transport == SMS_TRANSPORT_APRS) {
         char information[12U + APRS_MESSAGE_MAX_LENGTH];
         if (!aprs_format_message(ui_state->new_sms_target,
                         ui_state->new_sms_text, information,
                         sizeof(information)))
             return _ui_sms_badRecipient(ui_state);
         memset(state.messengerDestinationCall, 0,
             sizeof(state.messengerDestinationCall));
         strncpy(state.messengerDestinationCall, ui_state->new_sms_target,
              sizeof(state.messengerDestinationCall) - 1U);
         _ui_sms_setMessengerText(ui_state->new_sms_text, textLength);
         state.channel.mode = OPMODE_APRS;
         state.smsTxRequest = SMS_TX_REQUEST_APRS;
    #endif
    } else {
        return _ui_sms_notSent(ui_state, currentLanguage->msgNotSent);
    }

    _ui_sms_recordSent(ui_state, text != ui_state->new_sms_text);
    _ui_msgClose(ui_state);
    state.txDisable = false;
    state.ui_screen = ui_state->last_main_state;
    ui_state->menu_selected = 0U;
    *sync_rtx = true;
    return true;
}

void _ui_msgReply(ui_state_t *ui_state, const struct sms_history_entry *entry)
{
    char peer[MSG_ADDRESS_SIZE];

    // To the other end of a message sent; to the sender of one received
    if (entry->flags & SMS_HISTORY_SENT) {
        msgContacts_peer(entry, peer);
        _ui_msgComposeTo(ui_state, entry->transport, peer);
        return;
    }

    _ui_sms_beginCompose(ui_state, entry->transport, entry);
}

void _ui_msgComposeTo(ui_state_t *ui_state, const uint8_t transport,
                      const char *address)
{
    _ui_sms_beginCompose(ui_state, transport, NULL);
    memset(ui_state->new_sms_target, 0, sizeof(ui_state->new_sms_target));
    strncpy(ui_state->new_sms_target, address,
            sizeof(ui_state->new_sms_target) - 1U);
    ui_state->menu_selected = SMS_COMPOSE_MESSAGE;
}

void _ui_msgTypeRecipient(ui_state_t *ui_state)
{
    ui_state->edit_sms_target = true;
    ui_state->sms_target_call = false;
    ui_state->input_position = strlen(ui_state->new_sms_target);
    ui_state->last_keypress = 0;
    state.ui_screen = SMS_COMPOSE;
}

uint8_t _ui_msgTextMax(const uint8_t transport)
{
    return _ui_sms_textMax(transport);
}

#if defined(CONFIG_DMR) && defined(CONFIG_GPS)
/*
 * Send the GPS position as a DMR LRRP report, on the DMR channel in use: its
 * colour code and timeslot reach the repeater.
 */
static void _ui_sms_sendPosition(ui_state_t *ui_state, bool *sync_rtx)
{
    if (state_rxOnly() || !rtx_isDmrMode(state.channel.mode))
        return;

    state.smsReturnMode = state.channel.mode;
    state.smsTxRequest = SMS_TX_REQUEST_DMR_POSITION;
    state.txDisable = false;
    state.ui_screen = ui_state->last_main_state;
    ui_state->menu_selected = 0U;
    *sync_rtx = true;
}
#endif
#endif

static char *_ui_activeTextField(void)
{
#ifdef CONFIG_SMS_HISTORY
    if (state.ui_screen == SMS_COMPOSE) {
        if (ui_state.edit_sms_target)
            return ui_state.new_sms_target;
        if (ui_state.edit_sms_text)
            return ui_state.new_sms_text;
    }
#endif
#ifdef CONFIG_RTTY
    if ((state.ui_screen == SETTINGS_RTTY) && ui_state.edit_rtty_sms_id)
        return ui_state.new_callsign;
#endif
#ifdef CONFIG_POCSAG
    if ((state.ui_screen == SETTINGS_POCSAG) && ui_state.edit_pocsag_ric)
        return ui_state.new_callsign;
#endif
#ifdef CONFIG_CPS_EDIT
    if ((state.ui_screen == CPS_EDIT) && ui_state.edit_channel_name)
        return ui_state.new_channel_name;
#endif
    return NULL;
}

static bool _ui_textFieldEmpty(const char *text)
{
    return (text == NULL) || (text[0] == '\0') || (text[0] == '_');
}

/*
 * Settings read again by the host link (core/hostlink_config.h): apply at
 * once what the menu applies at once. After a codeplug import, the memory
 * channel shown is loaded again.
 */
static void _ui_hostSettings(const uint32_t payload, bool *sync_rtx)
{
    switch (HOST_EVENT_GROUP(payload)) {
        case HOST_EVENT_SETTINGS:
            if (!standby)
                display_setBacklightLevel(state.settings.brightness);
#ifdef CONFIG_SCREEN_CONTRAST
            display_setContrast(state.settings.contrast);
#endif
#ifdef CONFIG_FLASH_FS
            log_setLevel(state.settings.log_level);
#endif
#ifdef CONFIG_EVENT_LOG
            eventlog_setEnabled(state.settings.event_log);
#endif
            break;
        case HOST_EVENT_SAVE:
            saveAsked = true;
            break;
        case HOST_EVENT_CODEPLUG:
            if (state.ui_screen == MAIN_MEM)
                _ui_fsm_loadChannel(state.channel_index, sync_rtx);
            break;
#ifdef CONFIG_HOSTLINK
        case HOST_EVENT_CHANNEL:
            if (state.ui_screen == MAIN_MEM)
                _ui_fsm_loadChannel(HOST_EVENT_REQUEST(payload), sync_rtx);
            break;
#endif
        default:
            break;
    }
}

/*
 * The VFO of the side shown: state.channel while the main screen shows the
 * VFO, else vfo_channel (as ui_saveState()).
 */
static channel_t *_ui_shownVfo(void)
{
    bool vfoActive;

    switch (state.ui_screen) {
        case MAIN_VFO:
        case MAIN_VFO_INPUT:
            vfoActive = true;
            break;
        case MAIN_MEM:
            vfoActive = false;
            break;
        default:
            vfoActive = ui_state.last_main_state == MAIN_VFO;
            break;
    }

#ifdef CONFIG_EMCOM
    channel_t *home = _ui_scheduleHome();
    if (vfoActive && (home != NULL))
        return home;
#endif
    return vfoActive ? &state.channel : &state.vfo_channel;
}

void ui_hostVfoGet(const bool sideB, channel_t *vfo)
{
#ifdef CONFIG_DUAL_WATCH
    if (sideB != (state.dualSideB != 0)) {
        const struct dualSide *other = &state.dualOther;
        *vfo = other->mem ? other->vfo : other->channel;
        return;
    }
#else
    if (sideB) {
        *vfo = state.settings.dualVfoB;
        return;
    }
#endif

    *vfo = *_ui_shownVfo();
}

bool ui_hostVfoSet(const bool sideB, const channel_t *vfo)
{
#ifdef CONFIG_DUAL_WATCH
    if (sideB != (state.dualSideB != 0)) {
        // A side parked on its VFO is tuned to it when shown, or peeked
        struct dualSide *other = &state.dualOther;
        other->vfo = *vfo;
        if (!other->mem)
            other->channel = *vfo;
        return false;
    }
#else
    if (sideB) {
        state.settings.dualVfoB = *vfo;
        return false;
    }
#endif

    channel_t *shown = _ui_shownVfo();
    *shown = *vfo;
    return shown == &state.channel;
}

#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
/*
 * Carry out what the host link asked for in state.hostRequest. Opening one
 * of the scope and the fox hunt closes the other.
 */
static void _ui_hostRequest(bool *sync_rtx)
{
    const uint8_t request = state.hostRequest;
    state.hostRequest = HOST_REQUEST_NONE;

    switch(request)
    {
#ifdef CONFIG_BAND_SCOPE
        case HOST_REQUEST_SCOPE_START:
#ifdef CONFIG_FOX_HUNT
            if(state.foxActive)
                _ui_foxhuntExit();
#endif
            // fall through
        case HOST_REQUEST_SCOPE_STOP:
        case HOST_REQUEST_SCOPE_CONFIG:
        case HOST_REQUEST_SCOPE_LISTEN:
            _ui_scopeHost(&ui_state, request, state.hostRequestFreq, sync_rtx);
            break;
#endif
#ifdef CONFIG_FOX_HUNT
        case HOST_REQUEST_FOX_START:
#ifdef CONFIG_BAND_SCOPE
            if(state.scopeActive)
                _ui_scopeExit(&ui_state, sync_rtx);
#endif
            // fall through
        case HOST_REQUEST_FOX_STOP:
            _ui_foxhuntHost(&ui_state, request);
            break;
#endif
        default:
            break;
    }
}
#endif

#ifdef CONFIG_DEVIATION_SETTINGS
/*
 * A deviation edited with the keys: a variant, or a step.
 */
static uint16_t _ui_editDeviation(const uint16_t hz, const uint16_t *variants,
                                  kbd_msg_t msg)
{
    const uint16_t step = (msg.keys & KEY_HASH) ? DEVIATION_STEP_HZ
                                                : DEVIATION_FINE_HZ;
    uint16_t value = hz;

    if (input_isNumberPressed(msg)) {
        const uint8_t n = input_getPressedNumber(msg);
        if ((n >= 1) && (n <= DEVIATION_VARIANTS))
            value = variants[n - 1];
    } else if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT)) {
        value += step;
    } else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT)) {
        value -= step;
    }

    if ((value < DEVIATION_MIN_HZ) || (value > DEVIATION_MAX_HZ))
        return hz;

    return value;
}
#endif

#ifdef CONFIG_CHIP_MODEM
/*
 * A debug option of the radio's modem cycled with the arrows, 0 to max.
 */
static uint8_t _ui_cycleOption(const uint8_t value, const uint8_t max,
                               kbd_msg_t msg)
{
    if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
        return (value >= max) ? 0 : value + 1;

    if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
        return (value == 0) ? max : value - 1;

    return value;
}
#endif

/*
 * The screen changed from prev, left at entry sel: going down, remember
 * the level; going back up to a level remembered, select its entry again.
 * The main screens forget every level.
 */
static void _ui_menuMemory(const uint8_t prev, const uint8_t sel)
{
    const uint8_t now = state.ui_screen;

    if (now < MENU_TOP) {
        menuDepth = 0;
        return;
    }

    for (uint8_t i = 0; i < menuDepth; i++) {
        if (menuLevels[i].screen != now)
            continue;
        // A handler that picked an entry itself keeps its choice
        if (state.settings.menuMemory && (ui_state.menu_selected == 0))
            ui_state.menu_selected = menuLevels[i].selected;
        menuDepth = i;
        return;
    }

    if (prev < MENU_TOP)
        return;

    // The deepest levels are kept: drop the oldest
    if (menuDepth == MENU_MEMORY_DEPTH) {
        memmove(menuLevels, menuLevels + 1,
                sizeof(menuLevels) - sizeof(menuLevels[0]));
        menuDepth--;
    }
    menuLevels[menuDepth].screen = prev;
    menuLevels[menuDepth].selected = sel;
    menuDepth++;
}

static void _ui_updateFSMStep(bool *sync_rtx);
static void _ui_updateTxInhibit(bool *sync_rtx);

#ifdef CONFIG_SMS_HISTORY
#define LAST_SENT_ROWS 16U ///< Newest messages searched for the last sent.

/*
 * The mode that sends a transport's messages and has no message of its own:
 * PTT in it is the messenger's.
 */
static uint8_t _ui_sms_textMode(const uint8_t transport)
{
    switch (transport) {
#ifdef CONFIG_RTTY
        case SMS_TRANSPORT_RTTY:
            return OPMODE_RTTY;
#endif
#ifdef CONFIG_POCSAG
        case SMS_TRANSPORT_POCSAG:
            return OPMODE_POCSAG;
#endif
#ifdef CONFIG_CW
        case SMS_TRANSPORT_CW:
        case SMS_TRANSPORT_HELL:
        case SMS_TRANSPORT_DTMF:
        case SMS_TRANSPORT_SELCALL:
            return OPMODE_CW;
#endif
        default:
            return OPMODE_NONE;
    }
}

/*
 * Send again the newest message sent in the current mode. A message that
 * cannot be sent stays on the compose screen, with a notice.
 *
 * @return false when the newest messages hold none sent in the mode.
 */
static bool _ui_sms_sendLast(ui_state_t *ui_state, bool *sync_rtx)
{
    struct sms_history_entry *rows;
    struct sms_history_span span;
    size_t count = 0U;
    size_t i;

    if ((sms_history_default_span(&span) < 0) || (span.count == 0U))
        return false;

    rows = malloc(LAST_SENT_ROWS * sizeof(*rows));
    if (rows == NULL)
        return false;
    if (sms_history_default_read_from(span.newest, true, rows,
                                      LAST_SENT_ROWS, &count) < 0)
        count = 0U;

    for (i = 0; i < count; i++) {
        if ((rows[i].flags & SMS_HISTORY_SENT)
            && (_ui_sms_textMode(rows[i].transport) == state.channel.mode))
            break;
    }

    const bool found = i < count;
    if (found) {
        char peer[MSG_ADDRESS_SIZE];
        msgContacts_peer(&rows[i], peer);
        _ui_msgComposeTo(ui_state, rows[i].transport, peer);
        strncpy(ui_state->new_sms_text, rows[i].text,
                sizeof(ui_state->new_sms_text) - 1U);
        ui_state->menu_selected = SMS_COMPOSE_SEND;
        if (!_ui_sms_send(ui_state, sync_rtx))
            _ui_msgNotice(ui_state, currentLanguage->msgNotSent);
    }

    free(rows);
    return found;
}

bool _ui_pttHeld(void)
{
#ifdef CONFIG_HOSTLINK
    return platform_getPttStatus() || hostlink_ptt();
#else
    return platform_getPttStatus();
#endif
}

/*
 * PTT pressed on a main screen in a text mode, whose messages come from the
 * messenger: compose one for the mode or send the last one again, as the
 * ptt_text setting says.
 */
static void _ui_textPtt(bool *sync_rtx)
{
    const bool ptt = platform_getPttStatus();
    const bool pressed = ptt && !ui_state.text_ptt_held;
    const uint8_t transport = _ui_sms_defaultTransport();

    ui_state.text_ptt_held = ptt;
    if (!pressed || macro_menu
        || (_ui_sms_textMode(transport) != state.channel.mode)
        || ((state.ui_screen != MAIN_VFO) && (state.ui_screen != MAIN_MEM)))
        return;

    _ui_exitStandby(getTick());
    redraw_needed = true;
    ui_state.last_main_state = state.ui_screen;
    if ((state.settings.pttText == PTT_TEXT_SEND_LAST)
        && _ui_sms_sendLast(&ui_state, sync_rtx))
        return;

    _ui_sms_beginCompose(&ui_state, transport, NULL);
    ui_state.menu_selected = SMS_COMPOSE_MESSAGE;
}
#endif

#ifdef CONFIG_TX_STATUS
#define TOT_ALERT_HZ    880 ///< Pitch of the TX timer pre-alert.
#define TOT_ALERT_TICKS 12  ///< Its length, in vp_tick() calls (300 ms).

/*
 * Beep once per over when the TX timer is about to run out.
 */
static void _ui_totAlertUpdate(void)
{
    static uint32_t prevMs;
    const uint32_t txMs = rtx_txTimeMs();
    const uint16_t limitS = txTimer_limitS(state.settings.tx_timer);
    const uint16_t alertS = txTimer_alertS(state.settings.totAlert);

    if (txTimer_alertDue(limitS, alertS, prevMs, txMs))
        vp_tone(TOT_ALERT_HZ, TOT_ALERT_TICKS);

    prevMs = txMs;
}
#endif

#ifdef CONFIG_FM_ADMIT
#define BUSY_HZ    330 ///< Pitch of the tone of a refused PTT.
#define BUSY_TICKS 14  ///< Its length, in vp_tick() calls (350 ms).

/*
 * Tell a PTT refused on a busy FM channel, once per press.
 */
static void _ui_fmRefusedUpdate(void)
{
    static bool told;
    const rtxStatus_t status = rtx_getCurrentStatus();
    const bool refused = (status.opMode == OPMODE_FM)
                      && (status.fmTxRefused != 0);

    if (refused && !told)
        vp_tone(BUSY_HZ, BUSY_TICKS);
    told = refused;
}
#endif

#ifdef CONFIG_BATTERY_WARN
#define BATTERY_REST_MS 20000 ///< The reading settles after a transmission.

/*
 * Two low beeps when the battery runs low (setting battery_warn).
 */
static void _ui_batteryWarnUpdate(void)
{
    static const uint16_t beeps[] = { 440, 8, 330, 12, 0, 0 };
    static uint8_t warned;
    static long long restStart;
    const long long now = getTick();

    if (rtx_isTransmitting())
        restStart = now;
    if ((state.settings.batteryWarn == 0)
        || ((now - restStart) < BATTERY_REST_MS))
        return;

    if (battery_warning(state.charge, &warned))
        vp_beepSeries(beeps);
}
#endif

#ifdef CONFIG_IDLE_OFF
/*
 * Beeps when an idle radio is about to go off, core/idle_off.h.
 */
static void _ui_idleUpdate(void)
{
    static const uint16_t beeps[] = { 660, 8, 440, 8, 330, 12, 0, 0 };
    static bool ending;

    if (state.idleEnds == ending)
        return;

    ending = state.idleEnds;
    redraw_needed = true;
    if (!ending)
        return;

    if (state.settings.blackout < BLACKOUT_SCREEN)
        _ui_exitStandby(getTick());
    if (!state.standby)
        vp_beepSeries(beeps);
}
#endif

#define CALLED_TONE_HZ 1400   ///< Called by a code, see code_squelch.h.
#define CALLED_TONE_TICKS 20  ///< vp_tick() calls, 25 ms each.

#ifdef CONFIG_SMS_HISTORY
static bool _ui_pinLocked(void)
{
#ifdef CONFIG_PIN_LOCK
    return ui_state.pin_locked;
#else
    return false;
#endif
}

/*
 * The box of a message received.
 */
static void _ui_msgNoticeUpdate(void)
{
    const enum msgNoticeChange change = _ui_msgNoticeTick();

    if (change == MSG_NOTICE_SAME)
        return;

    if ((change == MSG_NOTICE_NEW)
        && (state.settings.blackout < BLACKOUT_SCREEN))
        _ui_exitStandby(getTick());
    if (!standby)
        redraw_needed = true;
}
#endif

#ifdef CONFIG_DMR
/*
 * Play the tone the DMR mode asks for (setting dmr_tones).
 */
static void _ui_dmrToneUpdate(void)
{
    static const struct {
        uint16_t hz;
        uint16_t ticks; ///< vp_tick() calls, 25 ms each.
    } tones[] = {
        [DMR_CALL_TONE_NONE] = { 0, 0 },
        [DMR_CALL_TONE_PERMIT] = { 1200, 4 },
        [DMR_CALL_TONE_DENIED] = { 330, 14 },
        [DMR_CALL_TONE_END] = { 700, 3 },
    };
    const uint8_t tone = dmrCall_takeTone();

    if (tone != DMR_CALL_TONE_NONE)
        vp_tone(tones[tone].hz, tones[tone].ticks);
}
#endif

#ifdef CONFIG_SHORTCUTS
/*
 * From a main screen or the main menu to the main menu.
 */
static void _ui_toMainMenu(void)
{
    if (state.ui_screen == MAIN_VFO_INPUT)
        state.ui_screen = MAIN_VFO;
    if (state.ui_screen != MENU_TOP)
        ui_state.last_main_state = state.ui_screen;
    state.ui_screen = MENU_TOP;
}

const char *_ui_menuEntryName(const size_t index)
{
    if (index < menu_num)
        return menu_items[index];

    const struct fieldTool *tool = _ui_fieldTool(index - menu_num);
    return (tool != NULL) ? tool->name : NULL;
}

void _ui_openFieldTool(const struct fieldTool *tool)
{
    _ui_toMainMenu();
    ui_state.menu_selected = M_TOOLS;
    if (_ui_toolsEnterField(tool) == 0)
        state.ui_screen = TOOLS;
}

bool _ui_openMenuEntry(const char *name)
{
    size_t index = 0;
    const char *entry = _ui_menuEntryName(index);

    while ((entry != NULL) && (strcasecmp(entry, name) != 0))
        entry = _ui_menuEntryName(++index);
    if (entry == NULL)
        return false;

    if (index >= menu_num) {
        _ui_openFieldTool(_ui_fieldTool(index - menu_num));
        return true;
    }

    // Enter on the entry of the menu opens it
    const kbd_msg_t enter = { .keys = KEY_ENTER };
    _ui_toMainMenu();
    ui_state.menu_selected = (uint8_t)index;
    ui_pushEvent(EVENT_KBD, enter.value);
    return true;
}

void _ui_runAction(const uint8_t action, bool *sync_rtx)
{
    if (state.ui_screen == MENU_TOP) {
        state.ui_screen = ui_state.last_main_state;
        ui_state.menu_selected = 0;
    }
    _ui_runKeyAction(action, sync_rtx);
}

/*
 * Whether a digit is held on a main screen, with at most the one its press
 * typed.
 */
static bool _ui_digitHeld(void)
{
    if (ui_state.input_locked || ui_state.edit_mode || platform_getPttStatus())
        return false;

    switch (state.ui_screen) {
        case MAIN_VFO_INPUT:
            return (ui_state.input_position == 1)
                && (ui_state.input_set == SET_RX);
        case MAIN_MEM:
            return _ui_channelDigitsCount() <= 1;
        default:
            return state.ui_screen == MAIN_VFO;
    }
}

/*
 * A digit that runs a shortcut, docs/specs/shortcuts.md.
 */
static bool _ui_shortcutKey(const kbd_msg_t msg, bool *sync_rtx)
{
    const uint8_t use = state.settings.shortcuts;

    if ((use == SHORTCUT_USE_OFF) || !input_isNumberPressed(msg))
        return false;

    const bool inMenu = (state.ui_screen == MENU_TOP) && !msg.long_press;
    const bool held = msg.long_press && (use == SHORTCUT_USE_HELD);
    if (!inMenu && (!held || !_ui_digitHeld()))
        return false;

    const uint8_t screen = state.ui_screen;
    if (screen == MAIN_VFO_INPUT)
        state.ui_screen = MAIN_VFO;
    if (_ui_shortcutRun(input_getPressedNumber(msg), sync_rtx)) {
        // The digit its press typed is dropped
        int32_t index;
        _ui_channelDigitsTick(true, &index);
        return true;
    }

    state.ui_screen = screen;
    return false;
}
#endif

#ifdef CONFIG_SELCALL
#define WARN_LOW_HZ 900
#define WARN_HIGH_HZ 1500
#define WARN_TONE_TICKS 16 ///< 400 ms of each half second.
#define WARN_GAP_MS 500
#define WARN_BEEPS 3
#define WARN_SIREN 20 ///< Tones, 10 seconds.
#define WARN_EMERGENCY 6

static uint8_t warnTones; ///< Still to play.

/*
 * The sound for a weather alert (setting same_sound).
 */
static void _ui_warnAlert(void)
{
    if (state.settings.sameSound == SAME_SOUND_SIREN)
        warnTones = WARN_SIREN;
    else if (state.settings.sameSound == SAME_SOUND_BEEPS)
        warnTones = WARN_BEEPS;
}

/*
 * Play the tones of a weather alert or an MDC1200 emergency.
 */
static void _ui_warnUpdate(void)
{
    static long long playedAt;
    const long long now = getTick();

    if (fmRxId_takeEmergency()) {
        warnTones = WARN_EMERGENCY;
        log_write(LOG_LEVEL_WARN, "fm", "MDC1200 emergency received");
    }

    if ((warnTones == 0) || ((now - playedAt) < WARN_GAP_MS))
        return;

    playedAt = now;
    warnTones--;
    vp_tone(((warnTones % 2) != 0) ? WARN_LOW_HZ : WARN_HIGH_HZ,
            WARN_TONE_TICKS);
}
#endif

#ifdef CONFIG_LONE_WORKER
/*
 * The timer of a lone worker: the screen follows it.
 */
static void _ui_loneUpdate(bool *sync_rtx)
{
    const uint8_t wants = _ui_loneTick(sync_rtx);

    if ((wants >= LONE_UI_WAKE) && (state.settings.blackout < BLACKOUT_SCREEN))
        _ui_exitStandby(getTick());
    if ((wants == LONE_UI_SEND) && (state.ui_screen != LOW_BAT)
        && (state.ui_screen != MENU_BACKUP)
        && (state.ui_screen != MENU_RESTORE)) {
        // As if the menus had been left: there the radio may transmit
        macro_latched = false;
        macro_menu = false;
        ui_state.edit_mode = false;
        _ui_helpClose();
        if ((state.ui_screen != MAIN_VFO) && (state.ui_screen != MAIN_MEM))
            state.ui_screen = ui_state.last_main_state;
    }
    if ((wants != LONE_UI_NOTHING) && !standby)
        redraw_needed = true;
}
#endif

void ui_updateFSM(bool *sync_rtx)
{
    const uint8_t screen = state.ui_screen;
    const uint8_t selected = ui_state.menu_selected;

#ifdef CONFIG_RSSI_CAL
    _ui_sqlAutoUpdate(sync_rtx);
#endif
#ifdef CONFIG_TX_STATUS
    _ui_totAlertUpdate();
#endif
#ifdef CONFIG_DMR
    _ui_dmrToneUpdate();
#endif
#ifdef CONFIG_SELCALL
    if (codeSquelch_takeCall())
        vp_tone(CALLED_TONE_HZ, CALLED_TONE_TICKS);
#endif
#ifdef CONFIG_SELCALL
    _ui_warnUpdate();
#endif
#ifdef CONFIG_SMS_HISTORY
    _ui_msgNoticeUpdate();
#endif
#ifdef CONFIG_FM_ADMIT
    _ui_fmRefusedUpdate();
#endif
#ifdef CONFIG_BATTERY_WARN
    _ui_batteryWarnUpdate();
#endif
#ifdef CONFIG_IDLE_OFF
    _ui_idleUpdate();
#endif
#ifdef CONFIG_SMS_HISTORY
#ifdef CONFIG_PIN_LOCK
    if (!ui_state.pin_locked)
#endif
        _ui_textPtt(sync_rtx);
#endif
#ifdef CONFIG_TONE_SEARCH
    // The search value changes on its own
    if (state.ui_screen == SETTINGS_FM)
        redraw_needed = true;
#endif
#ifdef CONFIG_FILE_BROWSER
    if (_ui_filesTick(&ui_state))
        redraw_needed = true;
#endif
#ifdef CONFIG_FILE_TRANSFER
    if (_ui_xferTick())
        redraw_needed = true;
#endif
#ifdef CONFIG_GAMES
    const uint8_t games = _ui_gamesTick(standby || _ui_helpOpen());
    if (games == GAMES_WAKE)
        _ui_exitStandby(getTick());
    if ((games != GAMES_NOTHING) && !standby)
        redraw_needed = true;
#endif
#ifdef CONFIG_NET_TOOLS
    // Whatever the screen: pings of others may have to be answered
    bool netChanged = dmrNet_poll((uint32_t)getTick());
#ifdef CONFIG_NET_SERVICES
    netChanged |= remoteStatus_poll((uint32_t)getTick());
#endif
    if (netChanged && !standby)
        redraw_needed = true;
#endif
#ifdef CONFIG_NET_CLIENTS
    const bool browsed = _ui_browserTick();
    if ((_ui_terminalTick() || browsed) && !standby)
        redraw_needed = true;
#endif
#ifdef CONFIG_FIELD_TOOLS
    if (_ui_fieldTick(sync_rtx) && !standby)
        redraw_needed = true;
#endif
#ifdef CONFIG_ZONE_PLACES
    if (_ui_zonePlaceTick(ui_state.edit_mode || macro_menu, sync_rtx)
        && !standby)
        redraw_needed = true;
#endif
#ifdef CONFIG_LONE_WORKER
    _ui_loneUpdate(sync_rtx);
#endif
#ifdef CONFIG_EMCOM
    bool remind;
    const bool scheduled = _ui_scheduleTick(ui_state.edit_mode || macro_menu,
                                            &remind, sync_rtx);
    if (remind && (state.settings.blackout < BLACKOUT_SCREEN))
        _ui_exitStandby(getTick());
    if (scheduled && !standby)
        redraw_needed = true;
#endif
#ifdef CONFIG_SCRIPT
    bool notice;
    if (_ui_scriptsNoticeChanged(&notice)) {
        if (notice && (state.settings.blackout < BLACKOUT_SCREEN))
            _ui_exitStandby(getTick());
        redraw_needed = !standby;
    }
    if (_ui_scriptsTick() && !standby)
        redraw_needed = true;
#endif
#ifdef CONFIG_USB_MTP
    if (_ui_usbFilesChanged() && !standby)
        redraw_needed = true;
#endif
    _ui_updateFSMStep(sync_rtx);
#ifdef CONFIG_CHANNEL_TOOLS
    int32_t typed;
    if (_ui_channelDigitsTick(_ui_pttHeld() || macro_menu, &typed) && !standby)
        redraw_needed = true;
    _ui_typedChannel(typed, sync_rtx);
    if (_ui_findTick() && !standby)
        redraw_needed = true;
#endif
    _ui_updateTxInhibit(sync_rtx);

    if (state.ui_screen != screen)
        _ui_menuMemory(screen, selected);
}

#ifdef CONFIG_TX_IN_MENUS
/*
 * While a frequency is typed the one shown is not that of TX: the PTT drops
 * what was typed and transmits from the main screen, as it leaves the scope.
 */
static void _ui_pttLeavesEntry(void)
{
    if (!state.settings.txInMenus || (state.ui_screen != MAIN_VFO_INPUT)
        || macro_menu)
        return;
    if (_ui_pttHeld() == false)
        return;

    state.ui_screen = MAIN_VFO;
    redraw_needed = !standby;
}

/*
 * What the settings tx_in_menus and tx_own let through where a menu or a lock
 * keeps the radio from transmitting. On the channel shown on the main screen,
 * so not during a roaming round; nor with an empty battery. The PTT not where
 * it has a meaning of its own, nor past a lock.
 */
static void _ui_updateTxInMenus(bool *sync_rtx)
{
    bool own = (state.settings.txOwn != TX_OWN_MAIN)
            && (state.ui_screen != LOW_BAT);
    bool ptt = state.settings.txInMenus && (state.ui_screen != LOW_BAT)
            && (state.ui_screen != MAIN_VFO_INPUT)
            && (state.ui_screen != MENU_BACKUP)
            && (state.ui_screen != MENU_RESTORE);

#ifdef CONFIG_PIN_LOCK
    if (ui_state.pin_locked
        || (ui_state.input_locked && state.settings.lockPtt))
        ptt = false;
#endif
#ifdef CONFIG_DMR_ROAM
    if (ui_roaming()) {
        ptt = false;
        own = false;
    }
#endif

    if ((state.pttInMenus != ptt) || (state.ownInMenus != own)) {
        state.pttInMenus = ptt;
        state.ownInMenus = own;
        *sync_rtx = true;
    }
}

/*
 * Whether the radio transmits behind a screen that does not show it. Only with
 * the settings above: without them no PTT does.
 */
static bool _ui_txBehindMenu(void)
{
    const bool wanted = state.settings.txInMenus
                     || (state.settings.txOwn != TX_OWN_MAIN);
    bool covered = macro_menu || _ui_helpOpen()
                || ((state.ui_screen != MAIN_VFO)
                    && (state.ui_screen != MAIN_MEM));

#ifdef CONFIG_PIN_LOCK
    covered = covered || ui_state.pin_locked;
#endif
    return wanted && covered && !standby && rtx_isTransmitting();
}

/*
 * Mark a transmission in the corner of the screen, which has no other sign.
 */
static void _ui_drawTxMark(void)
{
    const point_t corner = { 0, 0 };
    const point_t text = { TX_MARK_WIDTH / 5, layout.top_pos.y };

    gfx_drawRect(corner, TX_MARK_WIDTH, layout.top_h,
                 theme_color(THEME_WARNING), true);
    gfx_print(text, layout.top_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_BACKGROUND), "TX");
}
#endif

/*
 * Enable TX only on the main screens, and with Lock PTT only while the keys
 * are not locked. In standby nobody uses the screen left open: what may be
 * sent then is the setting standby_tx. Two settings let more through, see
 * _ui_updateTxInMenus().
 */
static void _ui_updateTxInhibit(bool *sync_rtx)
{
#ifdef CONFIG_TX_IN_MENUS
    _ui_pttLeavesEntry();
    _ui_updateTxInMenus(sync_rtx);
#endif
    const bool mainScreen = (state.ui_screen == MAIN_VFO)
                         || (state.ui_screen == MAIN_MEM);
    bool inhibit = !mainScreen && !state.standby;

#ifdef CONFIG_SSTV
    if (state.channel.mode == OPMODE_SSTV)
        inhibit = false;
#endif
    if (macro_menu && !state.standby)
        inhibit = true;
#ifdef CONFIG_PIN_LOCK
    if (ui_state.pin_locked
        || (ui_state.input_locked && state.settings.lockPtt))
        inhibit = true;
#endif
#ifdef CONFIG_DMR_ROAM
    // PTT first goes back to the channel in use
    if (ui_roaming())
        inhibit = true;
#endif

    if (state.uiTxDisable != inhibit) {
        state.uiTxDisable = inhibit;
        *sync_rtx = true;
    }
}

#ifdef CONFIG_PIN_LOCK
/*
 * Lock the keys of a main screen left alone for the time set.
 */
static void _ui_autoLock(const long long now, const bool ptt)
{
    const bool mainScreen = (state.ui_screen == MAIN_VFO)
                         || (state.ui_screen == MAIN_MEM);

    if (ptt || !mainScreen || ui_state.edit_mode || macro_menu)
        lastUseTick = now;

    if (ui_state.input_locked || !_ui_autoLockDue(now - lastUseTick))
        return;

    ui_state.input_locked = true;
}
#endif

#ifdef CONFIG_SMS_HISTORY
/*
 * Back to the mode in use after a message was sent in another one. Off the
 * main screens that waits until they are left, unless the radio may transmit
 * there: the next transmission is to go out in the mode of the user.
 */
static void _ui_smsModeBack(const rtxStatus_t *status, bool *sync_rtx)
{
    static uint32_t lastSmsTxGeneration;
    const bool mainScreen = (state.ui_screen == MAIN_VFO)
                         || (state.ui_screen == MAIN_MEM);

    if ((status->smsTxGeneration == lastSmsTxGeneration)
        || (!mainScreen && !state.pttInMenus && !state.ownInMenus))
        return;

    lastSmsTxGeneration = status->smsTxGeneration;
    const bool messengerMode = (status->opMode == OPMODE_RTTY)
                            || (status->opMode == OPMODE_POCSAG)
                            || (status->opMode == OPMODE_APRS)
                            || (status->opMode == OPMODE_M17)
#ifdef CONFIG_SSTV
                            || (status->opMode == OPMODE_SSTV)
#endif
                            || (status->opMode == OPMODE_CW);
    if (messengerMode && (state.smsReturnMode != OPMODE_NONE)
        && (state.channel.mode == status->opMode)) {
        state.channel.mode = state.smsReturnMode;
        *sync_rtx = true;
    }
    // Once only: the next message may be one of the gateway
    state.smsReturnMode = OPMODE_NONE;
}

#ifdef CONFIG_PIN_LOCK
/*
 * The same behind the lock screen. Not inlined: the copy of the status is
 * large.
 */
static void __attribute__((noinline)) _ui_lockedModeBack(bool *sync_rtx)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    _ui_smsModeBack(&status, sync_rtx);
}
#endif
#endif

static void _ui_updateFSMStep(bool *sync_rtx)
{
#ifdef CONFIG_PARROT
    // The PTT does nothing on the channel the gateway sends on (pttLocked):
    // held on, it goes out on that of the user
    if (gateway_isAway() && (platform_getPttStatus() || hostlink_ptt())) {
        gateway_comeBack();
        *sync_rtx = true;
    }
#endif
    _ui_followKnob(sync_rtx);
#ifdef CONFIG_SCAN
    // The scan moves on with or without events
    ui_scanUpdate(sync_rtx);
#endif
#ifdef CONFIG_DUAL_WATCH
    // Dual watch too, and it goes home off the main screens
    ui_dualUpdate(ui_state.edit_mode, sync_rtx);
#endif
#ifdef CONFIG_DMR_ROAM
    ui_roamUpdate(sync_rtx);
#endif

    // Check for events
    if(evQueue_wrPos == evQueue_rdPos) return;

    // Pop an event from the queue
    uint8_t newTail = (evQueue_rdPos + 1) % MAX_NUM_EVENTS;
    event_t event   = evQueue[evQueue_rdPos];
    evQueue_rdPos   = newTail;

    // There is some event to process, we need an UI redraw.
    // UI redraw request is cancelled if we're in standby mode.
    redraw_needed = true;
    if(standby) redraw_needed = false;

#ifdef CONFIG_BAND_SCOPE
    // However the screen was left, the sweep stops with it
    if(state.scopeActive && (state.ui_screen != BAND_SCOPE))
        _ui_scopeExit(&ui_state, sync_rtx);
#endif
#ifdef CONFIG_FOX_HUNT
    if(state.foxActive && (state.ui_screen != FOX_HUNT))
        _ui_foxhuntExit();
#endif
#ifdef CONFIG_FILE_BROWSER
    // However the screen was left, its state goes with it
    if((ui_state.files != NULL) && (state.ui_screen != FILE_BROWSER))
        _ui_filesExit(&ui_state);
#endif
#ifdef CONFIG_GAMES
    if (_ui_gamesOpen() && (state.ui_screen != GAMES))
        _ui_gamesExit();
#endif
#ifdef CONFIG_TOOLS
    if(_ui_toolsOpen() && (state.ui_screen != TOOLS))
        _ui_toolsExit();
#endif
#ifdef CONFIG_VOICE_RECORDER
    if(_ui_recorderOpen() && (state.ui_screen != RECORDER))
        _ui_recorderExit();
#endif

    // The host link changed the radio state: reconfigure the rtx
    if(event.type == EVENT_HOST)
    {
        *sync_rtx = true;
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
        _ui_hostRequest(sync_rtx);
#endif
#ifdef CONFIG_SCAN
        if (HOST_EVENT_GROUP(event.payload) == HOST_EVENT_SCAN)
            ui_scanHostRequest(HOST_EVENT_REQUEST(event.payload), sync_rtx);
#endif
        _ui_hostSettings(event.payload, sync_rtx);
        return;
    }

#ifdef CONFIG_PIN_LOCK
    // Locked: the keys go to the lock screen and nowhere else
    if (ui_state.pin_locked) {
        if ((event.type == EVENT_KBD) && !_ui_exitStandby(getTick())) {
            kbd_msg_t msg;
            msg.value = event.payload;
#ifdef CONFIG_SCREENSHOT
            // A screenshot shows nothing more than the screen does
            if ((msg.keys & KEY_MONI) && _ui_screenshotKey(msg))
                return;
#endif
            _ui_pinLockKey(msg);
        }
#ifdef CONFIG_SMS_HISTORY
        if ((event.type == EVENT_STATUS) && state.ownInMenus)
            _ui_lockedModeBack(sync_rtx);
#endif
        return;
    }
#endif

    // Check if battery has enough charge to operate.
    // Check is skipped if there is an ongoing transmission, since the voltage
    // drop caused by the RF PA power absorption causes spurious triggers of
    // the low battery alert.
    bool txOngoing = platform_getPttStatus();
#if !defined(PLATFORM_TTWRPLUS)
    if ((!state.emergency) && (!txOngoing) && (state.charge <= 0))
    {
        state.ui_screen = LOW_BAT;
        if(event.type == EVENT_KBD && event.payload)
        {
            state.ui_screen = MAIN_VFO;
            state.emergency = true;
        }
        return;
    }
#endif // PLATFORM_TTWRPLUS

    // Unlatch and exit from macro menu on PTT press
    if(macro_latched && txOngoing)
    {
        macro_latched = false;
        macro_menu = false;
    }

    long long now = getTick();
    // Process pressed keys
    if(event.type == EVENT_KBD)
    {
        kbd_msg_t msg;
        msg.value = event.payload;
        bool f1Handled = false;
#ifdef CONFIG_SCRIPT
        script_key(msg.keys, msg.long_press);
#endif
        if(msg.keys != 0)
            trace_event("key %lx%s scr%u", (unsigned long) msg.keys,
                        msg.long_press ? " long" : "", state.ui_screen);
#ifdef CONFIG_PIN_LOCK
        lastUseTick = now;
#endif
        enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();
#ifdef CONFIG_LONE_WORKER
        if (_ui_loneKey(msg, sync_rtx)) {
            _ui_exitStandby(now);
            redraw_needed = true;
            return;
        }
#endif
        // If we get out of standby, we ignore the kdb event
        // unless is the MONI key for the MACRO functions
        if (_ui_exitStandby(now) && !(msg.keys & KEY_MONI))
            return;
#ifdef CONFIG_SMS_HISTORY
        if ((msg.keys != 0) && !_ui_pinLocked() && _ui_msgNoticeSeen()) {
            redraw_needed = true;
            return;
        }
#endif
        // What the keys change is the channel of the user
        if ((msg.keys != 0) && !ui_state.input_locked)
            gateway_comeBack();
#ifdef CONFIG_DMR_ROAM
        ui_roamCancel(sync_rtx);
#endif
#ifdef CONFIG_ZONE_PLACES
        if (_ui_zonePlaceKey(msg, ui_state.input_locked, sync_rtx))
            return;
#endif
#ifdef CONFIG_EMCOM
        if (_ui_scheduleKey(msg, ui_state.input_locked || macro_latched,
                            sync_rtx))
            return;
#endif
#ifdef CONFIG_SSTV_RX
        // The first key press closes a received SSTV picture
        if (ui_state.sstv_picture && (msg.keys != 0))
        {
            ui_state.sstv_picture = false;
            return;
        }
#endif
        // If MONI is pressed, activate MACRO functions
        bool moniPressed = msg.keys & KEY_MONI;
        if(moniPressed || macro_latched)
        {
            macro_menu = true;

            // Long press moni on its own latches function, with Macro
            // Latch on; F1 can latch it too, so moni always unlatches.
            if ((state.settings.macroMenuLatch == 1) && moniPressed
                && msg.long_press && !macro_latched)
            {
                macro_latched = true;
                vp_beep(BEEP_FUNCTION_LATCH_ON, LONG_BEEP);
            }
            else if (moniPressed && macro_latched)
            {
                macro_latched = false;
                vp_beep(BEEP_FUNCTION_LATCH_OFF, LONG_BEEP);
            }

#ifdef CONFIG_SCREENSHOT
            if (_ui_screenshotKey(msg))
                return;
#endif
#ifdef CONFIG_DUAL_WATCH
            if (ui_dualMacroKey(msg, sync_rtx))
                return;
#endif
            _ui_fsm_menuMacro(msg, sync_rtx);
            return;
        }
        else
        {
            macro_menu = false;
        }

        char *activeTextField = _ui_activeTextField();
        if ((activeTextField != NULL) && (msg.keys & KEY_ESC) &&
            !msg.long_press && !(msg.keys & KEY_HASH) &&
            !_ui_textFieldEmpty(activeTextField))
            msg.keys = KEY_LEFT;

#if defined(PLATFORM_TTWRPLUS)
        // T-TWR Plus has no KEY_MONI, using KEY_VOLDOWN long press instead
        if ((msg.keys & KEY_VOLDOWN) && msg.long_press)
        {
            macro_menu = true;
            macro_latched = true;
        }
#endif // PLA%FORM_TTWRPLUS

        if(state.tone_enabled && !(msg.keys & KEY_HASH))
        {
            state.tone_enabled = false;
            *sync_rtx = true;
        }

        // A help page takes the keys until Esc; # held opens one
        if (_ui_helpOpen()) {
            _ui_helpKey(msg);
            return;
        }
        if (msg.long_press && (msg.keys == KEY_HASH) && !ui_state.edit_mode
            && (_ui_menuEntryHelp(&ui_state, state.ui_screen) == 0))
            return;

#ifdef CONFIG_SHORTCUTS
        if (_ui_shortcutKey(msg, sync_rtx))
            return;
#endif

        int priorUIScreen = state.ui_screen;
        switch(state.ui_screen)
        {
            // VFO screen
            case MAIN_VFO:
            {
#ifdef CONFIG_DUAL_WATCH
                ui_dualKey(sync_rtx);
#endif
                if (_ui_keyAssigned(msg, sync_rtx)) {
                    f1Handled = true;
                    break;
                }
#ifdef CONFIG_DTMF_KEYS
                if (_ui_dtmfKey(msg))
                    break;
#endif
#ifdef CONFIG_SCAN
                if (ui_scanKey(msg, ui_state.input_locked, sync_rtx))
                    break;
#endif
                // Enable Tx in MAIN_VFO mode
                if (state.txDisable)
                {
                    state.txDisable = false;
                    *sync_rtx = true;
                }

                // Break out of the FSM if the keypad is locked but allow the
                // use of the hash key in FM mode for the 1750Hz tone.
                bool skipLock =  (state.channel.mode == OPMODE_FM)
                              && (msg.keys == KEY_HASH);

                if ((ui_state.input_locked == true) && (skipLock == false))
                    break;

                if(ui_state.edit_mode)
                {
                    #ifdef CONFIG_M17
                    if(state.channel.mode == OPMODE_M17)
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, ui_state.new_callsign, 10);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, "", 1);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                    #endif
                }
                else
                {
#ifdef CONFIG_SMS_HISTORY
                    if (_ui_f1OpensMessages(msg)) {
                        _ui_openMessages();
                        f1Handled = true;
                    }
                    else
#endif
                    if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu
                        state.ui_screen = MENU_TOP;
                        // The selected item will be announced when the item is first selected.
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        // Save VFO channel
                        state.vfo_channel = state.channel;
                        int result = _ui_fsm_loadChannel(state.channel_index, sync_rtx);
                        // Read successful and channel is valid
                        if(result != -1)
                        {
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                            // anounce the active channel name.
                            vp_announceChannelName(&state.channel,
                                                   state.channel_index,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        #ifdef CONFIG_M17
                        // Only enter edit mode when using M17
                        if(state.channel.mode == OPMODE_M17)
                        {
                            // Enable dst ID input
                            ui_state.edit_mode = true;
                            // Reset text input variables
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else
                        #endif
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        // Increment TX and RX frequency of 12.5KHz
                        if(_ui_freq_check_limits(state.channel.rx_frequency + freq_steps[state.step_index]) &&
                           _ui_freq_check_limits(state.channel.tx_frequency + freq_steps[state.step_index]))
                        {
                            state.channel.rx_frequency += freq_steps[state.step_index];
                            state.channel.tx_frequency += freq_steps[state.step_index];
#ifdef CONFIG_BANDPLAN
                            _ui_applyAutoShift();
#endif
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        // Decrement TX and RX frequency of 12.5KHz
                        if(_ui_freq_check_limits(state.channel.rx_frequency - freq_steps[state.step_index]) &&
                           _ui_freq_check_limits(state.channel.tx_frequency - freq_steps[state.step_index]))
                        {
                            state.channel.rx_frequency -= freq_steps[state.step_index];
                            state.channel.tx_frequency -= freq_steps[state.step_index];
#ifdef CONFIG_BANDPLAN
                            _ui_applyAutoShift();
#endif
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                                vp_announceChannelSummary(&state.channel, 0,
                                                          state.bank, vpAllInfo);
                            else
                                vp_replayLastPrompt();
                            f1Handled = true;
                        }
                    }
                    else if(input_isNumberPressed(msg))
                    {
                        // Open Frequency input screen
                        state.ui_screen = MAIN_VFO_INPUT;
                        // Reset input position and selection
                        ui_state.input_position = 1;
                        ui_state.input_set = SET_RX;
                        // do not play  because we will also announce the number just entered.
                        vp_announceInputReceiveOrTransmit(false, vpqInit);
                        vp_queueInteger(input_getPressedNumber(msg));
                        vp_play();

                        ui_state.new_rx_frequency = 0;
                        ui_state.new_tx_frequency = 0;
                        // Save pressed number to calculare frequency and show in GUI
                        ui_state.input_number = input_getPressedNumber(msg);
                        // Calculate portion of the new frequency
                        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                                       ui_state.input_position,
                                                                       ui_state.input_number);
                    }
                }
            }
                break;
            // VFO frequency input screen
            case MAIN_VFO_INPUT:
                if(msg.keys & KEY_ENTER)
                {
                    _ui_fsm_confirmVFOInput(sync_rtx);
                }
                else if(msg.keys & KEY_ESC)
                {
                    // Cancel frequency input, return to VFO mode
                    state.ui_screen = MAIN_VFO;
                }
                else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN)
                {
                    if(ui_state.input_set == SET_RX)
                    {
                        ui_state.input_set = SET_TX;
                        vp_announceInputReceiveOrTransmit(true, queueFlags);
                    }
                    else if(ui_state.input_set == SET_TX)
                    {
                        ui_state.input_set = SET_RX;
                        vp_announceInputReceiveOrTransmit(false, queueFlags);
                    }
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(input_isNumberPressed(msg))
                {
                    _ui_fsm_insertVFONumber(msg, sync_rtx);
                }
                break;
            // MEM screen
            case MAIN_MEM:
#ifdef CONFIG_DUAL_WATCH
                ui_dualKey(sync_rtx);
#endif
                if (_ui_keyAssigned(msg, sync_rtx)) {
                    f1Handled = true;
                    break;
                }
#ifdef CONFIG_DTMF_KEYS
                if (_ui_dtmfKey(msg))
                    break;
#endif
#ifdef CONFIG_SCAN
                if (ui_scanKey(msg, ui_state.input_locked, sync_rtx))
                    break;
#endif
                // Enable Tx in MAIN_MEM mode
                if (state.txDisable)
                {
                    state.txDisable = false;
                    *sync_rtx = true;
                }
                if (ui_state.input_locked)
                    break;
#ifdef CONFIG_CHANNEL_TOOLS
                int32_t typed;
                if (!ui_state.edit_mode
                    && _ui_channelDigitsKey(msg, &typed)) {
                    _ui_typedChannel(typed, sync_rtx);
                    break;
                }
#endif
                // M17 Destination callsign input
                if(ui_state.edit_mode)
                {
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, ui_state.new_callsign, 10);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, "", 1);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_F1)
                        {
                            if (state.settings.vpLevel > vpBeep)
                            {
                                // Quick press repeat vp, long press summary.
                                if (msg.long_press)
                                {
                                    vp_announceChannelSummary(
                                            &state.channel,
                                            state.channel_index,
                                            state.bank,
                                            vpAllInfo);
                                }
                                else
                                {
                                    vp_replayLastPrompt();
                                }

                                f1Handled = true;
                            }
                        }
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                }
                else
                {
#ifdef CONFIG_SMS_HISTORY
                    if (_ui_f1OpensMessages(msg)) {
                        _ui_openMessages();
                        f1Handled = true;
                    }
                    else
#endif
                    if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu
                        state.ui_screen = MENU_TOP;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        // Restore VFO channel
                        state.channel = state.vfo_channel;
                        // Update RTX configuration
                        *sync_rtx = true;
                        // Switch to VFO screen
                        state.ui_screen = MAIN_VFO;
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        // Only enter edit mode when using M17
                        if(state.channel.mode == OPMODE_M17)
                        {
                            // Enable dst ID input
                            ui_state.edit_mode = true;
                            // Reset text input variables
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                        }
                        else
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                            {
                                vp_announceChannelSummary(&state.channel,
                                                          state.channel_index+1,
                                                          state.bank, vpAllInfo);
                            }
                            else
                            {
                                vp_replayLastPrompt();
                            }

                            f1Handled = true;
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        _ui_fsm_loadChannel(state.channel_index + 1, sync_rtx);
                        vp_announceChannelName(&state.channel,
                                               state.channel_index+1,
                                               queueFlags);
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        _ui_fsm_loadChannel(state.channel_index - 1, sync_rtx);
                        vp_announceChannelName(&state.channel,
                                               state.channel_index+1,
                                               queueFlags);
                    }
                }
                break;
#ifdef CONFIG_SMS_HISTORY
            case SMS_MENU:
                _ui_msgNoticeKey(&ui_state, msg);
                if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(_ui_msgMenuCount(&ui_state));
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(_ui_msgMenuCount(&ui_state));
                else if (msg.keys & KEY_ENTER) {
                    const uint8_t item =
                        _ui_msgMenuItem(&ui_state, ui_state.menu_selected);
                    if (item == SMS_MENU_NEW)
                        _ui_sms_new(&ui_state);
                    else if (item == SMS_MENU_INBOX)
                        _ui_sms_loadInbox(&ui_state);
                    else if (item == SMS_MENU_CONTACTS)
                        _ui_msgContacts(&ui_state);
#ifdef CONFIG_SSTV
                    else if (item == SMS_MENU_PICTURE)
                        _ui_msgPictures(&ui_state);
#endif
                    else if (item == SMS_MENU_CLEAR)
                        _ui_msgClearInbox(&ui_state);
#ifdef CONFIG_SSTV
                    else if (item == SMS_MENU_SSTV)
                        state.sstvScreenshot = !state.sstvScreenshot;
                    else if (item == SMS_MENU_SSTV_TX_MODE)
                        settings_setSstvTxMode(
                            &state.settings,
                            (settings_sstvTxMode(&state.settings) + 1)
                                % SSTV_MODES);
#endif
#ifdef CONFIG_SSTV_RX
                    else if (item == SMS_MENU_SSTV_SPEAKER)
                        state.settings.sstv_rx_speaker =
                            !state.settings.sstv_rx_speaker;
#endif
#ifdef CONFIG_SSTV_SAVE
                    else if (item == SMS_MENU_SSTV_SAVE)
                        state.settings.sstv_save =
                            (state.settings.sstv_save + 1) % SSTV_SAVE_MODES;
                    else if (item == SMS_MENU_SSTV_KEEP)
                        state.settings.sstv_keep =
                            (state.settings.sstv_keep + 1) % SSTV_SAVE_KEEPS;
                    else if (item == SMS_MENU_SSTV_PICTURES)
                        _ui_sstv_loadPictures(&ui_state);
#endif
#ifdef CONFIG_M17
                    else if (item == SMS_MENU_MESH_RELAY)
                        state.settings.meshRelay = !state.settings.meshRelay;
                    else if (item == SMS_MENU_MESH_ACK)
                        state.settings.meshAck = !state.settings.meshAck;
                    else if (item == SMS_MENU_MESH_TTL)
                        state.settings.meshTtl =
                            (state.settings.meshTtl % MESH_TTL_MAX) + 1U;
#endif
#if defined(CONFIG_DMR) && defined(CONFIG_GPS)
                    else if (item == SMS_MENU_DMR_POSITION)
                        _ui_sms_sendPosition(&ui_state, sync_rtx);
#endif
#ifdef CONFIG_MSG_CRYPT
                    else if (item == SMS_MENU_PRIVATE)
                        _ui_msgPrivate(&ui_state);
#endif
                    else if (item == SMS_MENU_PTT_TEXT)
                        state.settings.pttText =
                            (state.settings.pttText + 1U) % PTT_TEXT_MODES;
                    else if (item == SMS_MENU_REPEAT)
                        _ui_settingsListChange(SETTING_MSG_REPEAT, true);
                    else if (item == SMS_MENU_NOTICE)
                        _ui_settingsListChange(SETTING_MSG_NOTICE, true);
                    else if (item == SMS_MENU_SOUND)
                        _ui_settingsListChange(SETTING_MSG_SOUND, true);
                    else if (item == SMS_MENU_MODES)
                        _ui_settingsListChange(SETTING_MSG_MODES, true);
                    else if (item == SMS_MENU_ROWS)
                        _ui_settingsListChange(SETTING_MSG_ROWS, true);
#ifdef CONFIG_SSTV
                    else if (item == SMS_MENU_SSTV_PAGE) {
                        ui_state.msg_page = MSG_PAGE_SSTV;
                        ui_state.menu_selected = 0;
                    }
#endif
                    else if (item == SMS_MENU_OPTIONS) {
                        ui_state.msg_page = MSG_PAGE_OPTIONS;
                        ui_state.menu_selected = 0;
                    }
                } else if ((msg.keys & KEY_ESC)
                           && !_ui_msgMenuBack(&ui_state)) {
                    _ui_msgClose(&ui_state);
                    // The menu opened next starts at its top
                    ui_state.menu_selected = 0U;
                    state.ui_screen = ui_state.last_main_state;
                }
                break;
            case MSG_CONTACTS:
            case MSG_CONTACT_EDIT:
            case MSG_ACTIONS:
            case MSG_PICK:
            case MSG_QUICK:
            case MSG_PICTURES:
            case MSG_CONFIRM:
                _ui_msgKey(&ui_state, msg, sync_rtx);
                break;
            case SMS_COMPOSE:
                _ui_msgNoticeKey(&ui_state, msg);
                if (ui_state.edit_sms_target) {
                    if (msg.keys & KEY_ENTER) {
                        _ui_textInputConfirm(ui_state.new_sms_target);
                        ui_state.edit_sms_target = false;
                        if (ui_state.sms_target_call)
                            _ui_sms_findCall(&ui_state);
                    } else if ((msg.keys & KEY_HASH) && !_ui_sms_typesCall()
                               && (ui_state.sms_transport
                                   == SMS_TRANSPORT_MESH)) {
                        ui_state.sms_target_call = true;
                        _ui_textInputReset(ui_state.new_sms_target,
                                           sizeof(ui_state.new_sms_target));
                    } else if (msg.keys & KEY_ESC) {
                        ui_state.edit_sms_target = false;
                    } else if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT) {
                        _ui_textInputDel(ui_state.new_sms_target);
                    } else if (_ui_sms_typesCall()
                                   ? input_isCharPressed(msg)
                                   : input_isNumberPressed(msg)) {
                        if (_ui_sms_typesCall())
                            _ui_textInputKeypad(ui_state.new_sms_target,
                                                SMS_TARGET_MAX,
                                                msg, true);
                        else
                            _ui_numInputKeypad(ui_state.new_sms_target,
                                               SMS_TARGET_MAX,
                                               msg);
                    }
                } else if (ui_state.edit_sms_text) {
                    if (msg.keys & KEY_ENTER) {
                        _ui_textInputConfirm(ui_state.new_sms_text);
                        ui_state.edit_sms_text = false;
                    } else if (msg.keys & KEY_ESC) {
                        ui_state.edit_sms_text = false;
                    } else if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT) {
                        _ui_textInputDel(ui_state.new_sms_text);
                    } else if (input_isCharPressed(msg)) {
                        _ui_textInputKeypad(ui_state.new_sms_text,
                                            _ui_sms_textMax(
                                                ui_state.sms_transport),
                                            msg, false);
                    }
                } else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT) {
                    _ui_menuUp(SMS_COMPOSE_COUNT);
                } else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT) {
                    _ui_menuDown(SMS_COMPOSE_COUNT);
                } else if (msg.keys & KEY_ENTER) {
                    switch (ui_state.menu_selected) {
                        case SMS_COMPOSE_RECIPIENT:
#ifdef CONFIG_CW
                            // CW, Hellschreiber and DTMF have no recipient
                            if (_ui_sms_keyed(ui_state.sms_transport))
                                break;
#endif
                            _ui_msgPickRecipient(&ui_state);
                            break;
                        case SMS_COMPOSE_QUICK:
                            _ui_msgPickQuick(&ui_state);
                            break;
                        case SMS_COMPOSE_MESSAGE:
                            ui_state.edit_sms_text = true;
                            ui_state.input_position =
                                strlen(ui_state.new_sms_text);
                            ui_state.last_keypress = 0;
                            ui_state.input_set = 0;
                            break;
                        case SMS_COMPOSE_SEND:
                            _ui_sms_send(&ui_state, sync_rtx);
                            break;
                    }
                } else if (msg.keys & KEY_ESC) {
                    // Back to the transports, to send it another way
                    _ui_msgModesShow(&ui_state, ui_state.sms_transport);
                }
                break;
            case SMS_TRANSPORT:
                if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT) {
                    _ui_menuUp(_ui_msgModesCount(&ui_state));
                } else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT) {
                    _ui_menuDown(_ui_msgModesCount(&ui_state));
                } else if (msg.keys & KEY_ENTER) {
                    const uint8_t mode =
                        _ui_msgModesItem(&ui_state, ui_state.menu_selected);
                    if (mode == MSG_MODE_MORE)
                        _ui_msgModesMore(&ui_state);
                    else
                        _ui_sms_beginCompose(&ui_state, mode, NULL);
                } else if ((msg.keys & KEY_ESC)
                           && !_ui_msgModesBack(&ui_state)) {
                    _ui_msgMenuShow(&ui_state, SMS_MENU_NEW);
                }
                break;
            case SMS_INBOX: {
                const uint16_t total = ui_state.sms_inbox_total;
                const uint16_t selected = ui_state.sms_inbox_selected;
                if ((msg.keys & KEY_UP || msg.keys & KNOB_LEFT) &&
                    (total > 0U)) {
                    _ui_sms_inboxSelect(&ui_state, (selected == 0U)
                                                       ? (total - 1U)
                                                       : (selected - 1U));
                } else if ((msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT) &&
                           (total > 0U)) {
                    _ui_sms_inboxSelect(&ui_state, ((selected + 1U) < total)
                                                       ? (selected + 1U)
                                                       : 0U);
                } else if ((msg.keys & KEY_ENTER) &&
                           ((selected - ui_state.sms_inbox_first)
                            < ui_state.sms_history_count)) {
                    ui_state.sms_history_selected =
                        selected - ui_state.sms_inbox_first;
                    state.ui_screen = SMS_READ;
                } else if (msg.keys & KEY_ESC) {
                    _ui_msgMenuShow(&ui_state, SMS_MENU_INBOX);
                }
                break;
            }
#ifdef CONFIG_SSTV_SAVE
            case SSTV_PICTURES:
                if ((msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    && (ui_state.sstv_file_count > 0)) {
                    _ui_menuUp(ui_state.sstv_file_count);
                } else if ((msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                           && (ui_state.sstv_file_count > 0)) {
                    _ui_menuDown(ui_state.sstv_file_count);
                } else if ((msg.keys & KEY_ENTER)
                           && (ui_state.sstv_file_count > 0)) {
                    ui_state.sstv_view_drawn = false;
                    state.ui_screen = SSTV_PICTURE;
                } else if (msg.keys & KEY_ESC) {
                    _ui_sstv_closePictures(&ui_state);
                }
                break;
            case SSTV_PICTURE:
                // Up and down: the newer and the older picture
                if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT) {
                    _ui_menuUp(ui_state.sstv_file_count);
                    ui_state.sstv_view_drawn = false;
                } else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT) {
                    _ui_menuDown(ui_state.sstv_file_count);
                    ui_state.sstv_view_drawn = false;
                } else if (msg.keys != 0) {
                    state.ui_screen = SSTV_PICTURES;
                }
                break;
#endif
            case SMS_READ:
                // Up and down: the newer and the older message
                if ((msg.keys & (KEY_UP | KNOB_LEFT | KEY_DOWN | KNOB_RIGHT))
                    && (ui_state.sms_inbox_total > 1U)) {
                    const uint16_t total = ui_state.sms_inbox_total;
                    const uint16_t selected = ui_state.sms_inbox_selected;
                    const bool newer = (msg.keys & (KEY_UP | KNOB_LEFT)) != 0;
                    _ui_sms_inboxSelect(&ui_state,
                                        newer ? ((selected + total - 1U) % total)
                                              : ((selected + 1U) % total));
                    ui_state.sms_history_selected =
                        ui_state.sms_inbox_selected - ui_state.sms_inbox_first;
                } else if (msg.keys & KEY_ENTER) {
                    _ui_msgReadActions(&ui_state);
                } else if (msg.keys & KEY_ESC) {
                    state.ui_screen = SMS_INBOX;
                }
                break;
#endif
            // Top menu screen
            case MENU_TOP:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(menu_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(menu_num);
                else if((msg.keys & KEY_ENTER)
                        && (ui_state.menu_selected == M_HELP))
                    _ui_helpShowKeys();
                else if(msg.keys & KEY_ENTER)
                {
                    switch(ui_state.menu_selected)
                    {
                        case M_BANK:
                            state.ui_screen = MENU_BANK;
#ifdef CONFIG_CPS_EDIT
                            _ui_cpsListOpen(CPS_KIND_ZONE);
#endif
                            break;
                        case M_CHANNEL:
                            state.ui_screen = MENU_CHANNEL;
#ifdef CONFIG_CPS_EDIT
                            _ui_cpsListOpen(CPS_KIND_CHANNEL);
#endif
                            break;
                        case M_CONTACTS:
                            state.ui_screen = MENU_CONTACTS;
#ifdef CONFIG_CPS_EDIT
                            _ui_cpsListOpen(CPS_KIND_CONTACT);
#endif
                            break;
#ifdef CONFIG_SMS_HISTORY
                        case M_MESSAGES:
                            // Also F1 held on a main screen
                            _ui_msgMenuShow(&ui_state, SMS_MENU_NEW);
                            break;
#endif
#ifdef CONFIG_GPS
                        case M_GPS:
                            state.ui_screen = MENU_GPS;
                            break;
#endif
#ifdef CONFIG_BAND_SCOPE
                        case M_SCOPE:
                            if(_ui_scopeEnter(&ui_state, state.channel.rx_frequency,
                                              sync_rtx) == 0)
                                state.ui_screen = BAND_SCOPE;
                            break;
#endif
#ifdef CONFIG_FOX_HUNT
                        case M_FOXHUNT:
                            _ui_foxhuntEnter();
                            state.ui_screen = FOX_HUNT;
                            break;
#endif
#ifdef CONFIG_EVENT_LOG
                        case M_LAST_HEARD:
                            if (_ui_lastHeardEnter() == 0) {
                                ui_state.menu_selected = 0;
                                state.ui_screen = LAST_HEARD;
                            }
                            break;
#endif
#ifdef CONFIG_APRS
                        case M_APRS:
                            ui_state.menu_selected = 0;
                            state.ui_screen = APRS_STATIONS;
                            break;
#endif
#ifdef CONFIG_FILE_BROWSER
                        case M_FILES:
                            if(_ui_filesEnter(&ui_state) == 0)
                                state.ui_screen = FILE_BROWSER;
                            break;
#endif
#ifdef CONFIG_USB_MTP
                        case M_USB_FILES:
                            // Remembers this entry before the reset below
                            _ui_usbFilesOpen();
                            break;
#endif
#ifdef CONFIG_USB_NET
                        case M_USB_NET:
                            // On failure the screen says so
                            usbNet_start(state.settings.dmr_id);
                            state.ui_screen = SETTINGS_USB_NET;
                            ui_state.menu_selected = 0;
                            break;
#endif
#ifdef CONFIG_GAMES
                        case M_GAMES:
                            if (_ui_gamesEnter() == 0)
                                state.ui_screen = GAMES;
                            break;
#endif
#ifdef CONFIG_TOOLS
                        case M_TOOLS:
                            if(_ui_toolsEnter() == 0)
                                state.ui_screen = TOOLS;
                            break;
#endif
#ifdef CONFIG_VOICE_RECORDER
                        case M_RECORDER:
                            if(_ui_recorderEnter() == 0)
                                state.ui_screen = RECORDER;
                            break;
#endif
                        case M_SETTINGS:
                            state.ui_screen = MENU_SETTINGS;
                            break;
                        case M_INFO:
                            state.ui_screen = MENU_INFO;
                            break;
                        case M_ABOUT:
                            state.ui_screen = MENU_ABOUT;
                            break;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(ui_state.last_main_state);
                break;
            // Zone menu screen
            case MENU_BANK:
            // Channel menu screen
            case MENU_CHANNEL:
            // Contacts menu screen
            case MENU_CONTACTS:
#ifdef CONFIG_SCAN
                if ((state.ui_screen == MENU_CHANNEL)
                    && ui_scanChannelKey(msg, ui_state.menu_selected))
                    break;
#endif
#ifdef CONFIG_CPS_EDIT
                if (_ui_cpsListKey(&ui_state, msg, _ui_listKind()))
                    break;
                if (_ui_cpsListOther(msg))
                    break;
#endif
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    // Using 1 as parameter disables menu wrap around
                    _ui_menuUp(1);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(state.ui_screen == MENU_BANK)
                    {
                        bankHdr_t bank;
                        // manu_selected is 0-based
                        // bank 0 means "All Channel" mode
                        // banks (1, n) are mapped to banks (0, n-1)
                        if(cps_readBankHeader(&bank, ui_state.menu_selected) != -1)
                            ui_state.menu_selected += 1;
                    }
                    else if(state.ui_screen == MENU_CHANNEL)
                    {
                        channel_t channel;
                        if(cps_readChannel(&channel, ui_state.menu_selected + 1) != -1)
                            ui_state.menu_selected += 1;
                    }
                    else if(state.ui_screen == MENU_CONTACTS)
                    {
                        contact_t contact;
                        if(cps_readContact(&contact, ui_state.menu_selected + 1) != -1)
                            ui_state.menu_selected += 1;
                    }
                }
                else if(msg.keys & KEY_ENTER)
                {
                    if (state.ui_screen == MENU_BANK)
                        _ui_useZone(ui_state.menu_selected, sync_rtx);
                    else if (state.ui_screen == MENU_CHANNEL)
                        _ui_useChannel(ui_state.menu_selected, sync_rtx);
                    else
                        _ui_useContact(ui_state.menu_selected, sync_rtx);
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#ifdef CONFIG_CPS_EDIT
            case CPS_EDIT:
                _ui_cpsEditKey(&ui_state, msg, sync_rtx);
                break;
#endif
#ifdef CONFIG_CHANNEL_TOOLS
            case CPS_FIND:
                _ui_findKeys(msg, sync_rtx);
                break;
#endif
#ifdef CONFIG_GPS
            // GPS menu screen
#ifdef CONFIG_WAYPOINTS
            case GPS_WAYPOINTS:
                _ui_waypointsKey(&ui_state, msg);
                break;
            case GPS_REPEATERS:
                _ui_repeatersKey(&ui_state, msg, sync_rtx);
                break;
#endif
#ifdef CONFIG_GPS_TRIP
            case GPS_TRIP:
                _ui_tripKey(&ui_state, msg);
                break;
#endif
#ifdef CONFIG_GPS_SKY
            case GPS_SKY:
                _ui_skyKey(msg);
                break;
#endif
            case MENU_GPS:
#ifdef CONFIG_GPS_TRIP
                if (msg.keys & KEY_3) {
                    _ui_tripEnter(&ui_state);
                    break;
                }
#endif
#ifdef CONFIG_GPS_SKY
                if (msg.keys & KEY_5) {
                    _ui_skyEnter();
                    break;
                }
#endif
#ifdef CONFIG_WAYPOINTS
                if (msg.keys != 0)
                    ui_state.tripNote[0] = '\0';
                if ((msg.keys & KEY_1) && !msg.long_press) {
                    _ui_waypointsMark(&ui_state);
                    break;
                }
                if (msg.keys & KEY_2) {
                    _ui_waypointsEnter(&ui_state);
                    break;
                }
                if (msg.keys & KEY_4) {
                    _ui_repeatersEnter(&ui_state);
                    break;
                }
#endif
                if ((msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                {// quick press repeat vp, long press summary.
                    if (msg.long_press)
                        vp_announceGPSInfo(vpGPSAll);
                    else
                        vp_replayLastPrompt();
                    f1Handled = true;
                }
                else if (msg.keys & KEY_ENTER)
                    _ui_gpsTripKey(msg.long_press);
                else if (msg.keys & (KEY_UP | KNOB_LEFT))
                    state.settings.gpsFormat = (state.settings.gpsFormat +
                                                GPS_FORMATS - 1) % GPS_FORMATS;
                else if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
                    state.settings.gpsFormat = (state.settings.gpsFormat + 1)
                                               % GPS_FORMATS;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#endif
            // Settings menu screen
            case MENU_SETTINGS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {

                    // Saved by ui_flushSettings(), outside the state lock
                    if (ui_state.menu_selected == S_SAVE) {
                        saveAsked = true;
                        vp_playMenuBeepIfNeeded(true);
                        break;
                    }
                    switch(ui_state.menu_selected)
                    {
                        case S_DISPLAY:
                            state.ui_screen = SETTINGS_DISPLAY;
                            break;
#ifdef CONFIG_RTC
                        case S_TIMEDATE:
                            state.ui_screen = SETTINGS_TIMEDATE;
                            break;
#endif
#ifdef CONFIG_GPS
                        case S_GPS:
                            state.ui_screen = SETTINGS_GPS;
                            break;
#endif
                        case S_RADIO:
                            ui_state.radio_section = RADIO_SECTION_LIST;
                            state.ui_screen = SETTINGS_RADIO;
                            break;
#ifdef CONFIG_RTTY
                        case S_RTTY:
                            state.ui_screen = SETTINGS_RTTY;
                            break;
#endif
#ifdef CONFIG_POCSAG
                        case S_POCSAG:
                            state.ui_screen = SETTINGS_POCSAG;
                            break;
#endif
#ifdef CONFIG_OOK
                        case S_OOK:
                            // The presets are read again: the file may
                            // have changed on the computer
                            ookPresets_load(&ui_state.ook_presets, NULL);
                            _ui_ookActivate(sync_rtx);
                            state.ui_screen = SETTINGS_OOK;
                            break;
#endif
#ifdef CONFIG_CW
                        case S_CW:
                            state.ui_screen = SETTINGS_CW;
                            break;
#endif
#if defined(CONFIG_SSTV) && !defined(CONFIG_SMS_HISTORY)
                        case S_SSTV:
                            state.sstvScreenshot = !state.sstvScreenshot;
                            break;
#endif
#ifdef CONFIG_M17
                        case S_M17:
                            state.ui_screen = SETTINGS_M17;
                            break;
#endif
#ifdef CONFIG_DMR
                        case S_DMR:
                            state.ui_screen = SETTINGS_DMR;
                            break;
                        case S_DMR_EXTRAS:
                            state.ui_screen = SETTINGS_DMR_EXTRAS;
                            break;
#endif
                        case S_FM:
                            state.ui_screen = SETTINGS_FM;
                            break;
#ifdef CONFIG_YSF
                        case S_YSF:
                            state.ui_screen = SETTINGS_YSF;
                            break;
#endif
#ifdef CONFIG_NXDN
                        case S_NXDN:
                            state.ui_screen = SETTINGS_NXDN;
                            break;
#endif
#ifdef CONFIG_DSTAR
                        case S_DSTAR:
                            state.ui_screen = SETTINGS_DSTAR;
                            break;
#endif
#ifdef CONFIG_RX_ALL
                        case S_RX_ALL:
                            state.ui_screen = SETTINGS_RX_ALL;
                            break;
#endif
#ifdef CONFIG_SELCALL
                        case S_SELCALL:
                            state.ui_screen = SETTINGS_SELCALL;
                            break;
#endif
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
                        case S_SCOPE:
                            state.ui_screen = SETTINGS_SCOPE;
                            break;
#endif
#ifdef CONFIG_VOICE_RECORDER
                        case S_RECORDER:
                            state.ui_screen = SETTINGS_RECORDER;
                            break;
#endif
#ifdef CONFIG_APRS
                        case S_APRS:
                            state.ui_screen = SETTINGS_APRS;
                            break;
#endif
#ifdef CONFIG_PIN_LOCK
                        case S_SECURITY:
                            state.ui_screen = SETTINGS_SECURITY;
                            break;
#endif
                        case S_ACCESSIBILITY:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                            break;
                        case S_RESET2DEFAULTS:
                            state.ui_screen = SETTINGS_RESET2DEFAULTS;
                            break;
#ifdef CONFIG_BOOTLOADER_ENTRY
                        case S_BOOTLOADER:
                            state.ui_screen = SETTINGS_BOOTLOADER;
                            break;
#endif
                        default:
                            state.ui_screen = MENU_SETTINGS;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Flash backup and restore menu screen
            case MENU_BACKUP_RESTORE:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {

                    switch(ui_state.menu_selected)
                    {
                        case BR_BACKUP:
                            state.ui_screen = MENU_BACKUP;
                            break;
                        case BR_RESTORE:
                            state.ui_screen = MENU_RESTORE;
                            break;
                        default:
                            state.ui_screen = MENU_BACKUP_RESTORE;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            case MENU_BACKUP:
            case MENU_RESTORE:
                if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#ifdef CONFIG_BAND_SCOPE
            case BAND_SCOPE:
                if(msg.keys & KEY_ESC)
                {
                    _ui_scopeExit(&ui_state, sync_rtx);
                    _ui_menuBack(MENU_TOP);
                }
                else
                {
                    _ui_scopeKey(&ui_state, msg, sync_rtx);
                }
                break;
#endif
#ifdef CONFIG_FOX_HUNT
            case FOX_HUNT:
                if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                else
                    _ui_foxhuntKey(msg);
                break;
#endif
#ifdef CONFIG_EVENT_LOG
            case LAST_HEARD:
                if (_ui_lastHeardKey(&ui_state, msg, sync_rtx)) {
                    _ui_lastHeardExit();
                    _ui_menuBack(MENU_TOP);
                }
                break;
#endif
#ifdef CONFIG_APRS
            case APRS_STATIONS:
                if (msg.keys & KEY_ESC) {
                    _ui_menuBack(MENU_TOP);
                } else if (_ui_aprsCount() == 0) {
                    break;
                } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
                    _ui_menuUp(_ui_aprsCount());
                } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
                    _ui_menuDown(_ui_aprsCount());
                } else if (msg.keys & KEY_ENTER) {
                    _ui_aprsSelect(ui_state.menu_selected);
                    state.ui_screen = APRS_STATION;
                }
                break;
            case APRS_STATION:
                // Back to the list, on the same entry
                if (msg.keys & (KEY_ESC | KEY_ENTER))
                    state.ui_screen = APRS_STATIONS;
                break;
            case SETTINGS_APRS:
                if (ui_state.edit_mode) {
                    const uint16_t id = _ui_aprsSetting(ui_state.menu_selected);
                    if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
                        _ui_settingsListChange(id, true);
                    else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
                        _ui_settingsListChange(id, false);
                    else if (msg.keys & (KEY_ENTER | KEY_ESC))
                        ui_state.edit_mode = false;
#ifdef CONFIG_APRS_AUTO
                } else if ((msg.keys & KEY_ENTER)
                           && (_ui_aprsSetting(ui_state.menu_selected)
                               == UI_APRS_BEACONS)) {
                    state.ui_screen = SETTINGS_APRS_BEACON;
                    ui_state.menu_selected = 0;
#endif
                } else if (msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
                    _ui_menuUp(ui_aprsSettingsNum);
                } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
                    _ui_menuDown(ui_aprsSettingsNum);
                } else if (msg.keys & KEY_ESC) {
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
#ifdef CONFIG_APRS_AUTO
            case SETTINGS_APRS_BEACON:
                if (ui_state.edit_mode)
                    _ui_aprsBeaconKey(&ui_state, msg);
                else if (msg.keys & KEY_ENTER)
                    _ui_aprsBeaconOpen(&ui_state);
                else if (msg.keys & (KEY_UP | KNOB_LEFT))
                    _ui_menuUp(ui_aprsBeaconRows);
                else if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
                    _ui_menuDown(ui_aprsBeaconRows);
                else if (msg.keys & KEY_ESC)
                    _ui_menuBack(SETTINGS_APRS);
                break;
#endif
#endif
#ifdef CONFIG_M17_DEST
            case M17_DEST:
                if (msg.keys & KEY_ESC) {
                    _ui_m17DestExit();
                    ui_state.menu_selected = M17_ITEM_DEST;
                    state.ui_screen = SETTINGS_M17;
                } else if (msg.keys & KEY_ENTER) {
                    _ui_m17DestSelect(ui_state.menu_selected, sync_rtx);
                } else if (msg.long_press && (msg.keys & KEY_HASH)) {
                    _ui_m17DestDelete(ui_state.menu_selected);
                    if (ui_state.menu_selected >= _ui_m17DestCount())
                        ui_state.menu_selected = _ui_m17DestCount() - 1;
                } else if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT)) {
                    _ui_menuUp(_ui_m17DestCount());
                } else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT)) {
                    _ui_menuDown(_ui_m17DestCount());
                }
                break;
#endif
#ifdef CONFIG_M17_BERT
            case M17_BERT:
                if (msg.keys & KEY_ESC) {
                    _ui_m17BertExit(sync_rtx);
                    ui_state.menu_selected = M17_ITEM_BERT;
                    state.ui_screen = SETTINGS_M17;
                } else {
                    _ui_m17BertKey(msg, sync_rtx);
                }
                break;
#endif
#ifdef CONFIG_FILE_BROWSER
            case FILE_BROWSER:
            {
                // A new name is typed with the keypad text input
                char *name = _ui_filesRenameBuffer(&ui_state);
                if(name == NULL)
                {
                    if(!_ui_filesKey(&ui_state, msg))
                    {
                        _ui_filesExit(&ui_state);
                        _ui_menuBack(MENU_TOP);
                    }
                }
                else if(msg.keys & KEY_ENTER)
                {
                    _ui_textInputConfirm(name);
                    _ui_filesRenameEnd(&ui_state, true);
                }
                else if(msg.keys & KEY_ESC)
                {
                    _ui_filesRenameEnd(&ui_state, false);
                }
                else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                        msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                {
                    _ui_textInputDel(name);
                }
                else if(_ui_filesRenameNumeric(&ui_state))
                {
                    if(input_isNumberPressed(msg))
                        _ui_numInputKeypad(name, 9U, msg);
                }
                else if(input_isCharPressed(msg))
                {
                    _ui_textInputKeypad(name, FS_NAME_MAX, msg, false);
                }
                break;
            }
#endif
#ifdef CONFIG_FILE_TRANSFER
            case XFER_PROGRESS:
                _ui_xferKey(msg);
                break;
#endif
#ifdef CONFIG_GAMES
            case GAMES:
                if (!_ui_gamesKey(msg)) {
                    _ui_gamesExit();
                    _ui_menuBack(MENU_TOP);
                }
                break;
#endif
#ifdef CONFIG_TOOLS
            case TOOLS:
            {
                bool targetSet = false;
                if(!_ui_toolsKey(msg, &targetSet))
                {
                    _ui_toolsExit();
                    _ui_menuBack(MENU_TOP);
                }
                else if(targetSet)
                {
                    // A target for DMR calls was set: PTT is next
                    *sync_rtx = true;
                    state.ui_screen = ui_state.last_main_state;
                }
#ifdef CONFIG_EMCOM
                // F1 reads there, and is no replay
                f1Handled = _ui_paceOpen();
#endif
                break;
            }
#endif
#ifdef CONFIG_VOICE_RECORDER
            case RECORDER:
                if(!_ui_recorderKey(msg))
                {
                    _ui_recorderExit();
                    _ui_menuBack(MENU_TOP);
                }
                break;
            case SETTINGS_RECORDER:
                if (ui_state.edit_mode) {
                    const uint16_t id =
                        ui_recorderSettings[ui_state.menu_selected];
                    if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
                        _ui_settingsListChange(id, true);
                    else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
                        _ui_settingsListChange(id, false);
                    else if (msg.keys & (KEY_ENTER | KEY_ESC))
                        ui_state.edit_mode = false;
                    // FM TX rec changes how the radio transmits
                    if (id == SETTING_REC_FM_TX)
                        *sync_rtx = true;
                } else if (msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
                    _ui_menuUp(ui_recorderSettingsNum);
                } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
                    _ui_menuDown(ui_recorderSettingsNum);
                } else if (msg.keys & KEY_ESC) {
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
#endif
            // Info menu screen
            case MENU_INFO:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(info_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(info_num);
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // About screen, scroll without rollover
            case MENU_ABOUT:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected -= 1;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    ui_state.menu_selected += 1;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#ifdef CONFIG_RTC
            // Time&Date settings screen
            case SETTINGS_TIMEDATE:
                if(msg.keys & KEY_ENTER)
                {
                    // Switch to set Time&Date mode
                    state.ui_screen = SETTINGS_TIMEDATE_SET;
                    // Reset input position and selection
                    ui_state.input_position = 0;
                    memset(&ui_state.new_timedate, 0, sizeof(datetime_t));
                    vp_announceBuffer(&currentLanguage->timeAndDate,
                                      true, false, "dd/mm/yy");
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            // Time&Date settings screen, edit mode
            case SETTINGS_TIMEDATE_SET:
                if(msg.keys & KEY_ENTER)
                {
                    // Save time only if all digits have been inserted
                    if(ui_state.input_position < TIMEDATE_DIGITS)
                        break;
                    // Return to Time&Date menu, saving values
                    // NOTE: The user inserted a local time, we must save an UTC time
                    datetime_t utc_time = localTimeToUtc(ui_state.new_timedate,
                                                         state.settings.utc_timezone);
                    platform_setTime(utc_time);
                    state.time = utc_time;
                    vp_announceSettingsTimeDate();
                    state.ui_screen = SETTINGS_TIMEDATE;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(SETTINGS_TIMEDATE);
                else if(input_isNumberPressed(msg))
                {
                    // Discard excess digits
                    if(ui_state.input_position > TIMEDATE_DIGITS)
                        break;
                    ui_state.input_position += 1;
                    ui_state.input_number = input_getPressedNumber(msg);
                    _ui_timedate_add_digit(&ui_state.new_timedate, ui_state.input_position,
                                            ui_state.input_number);
                }
                break;
#endif
            case SETTINGS_DISPLAY:
                if(msg.keys & KEY_LEFT || (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)))
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(-5);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(-4);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(-1);
                            vp_announceDisplayTimer();
                            break;
                        case D_BATTERY:
                            state.settings.showBatteryIcon = !state.settings.showBatteryIcon;
                            break;
                        case D_SMETER:
                            _ui_stepTuning(TUNE_SMETER_SCALE, -1);
                            break;
#ifdef UI_LARGE_HOME
                        case D_HOME_SCREEN:
                            _ui_stepTuning(TUNE_HOME_SCREEN, -1);
                            break;
#endif
                        case D_BOOT_SCREEN:
                            _ui_stepTuning(TUNE_BOOT_SCREEN, -1);
                            break;
#ifdef CONFIG_BOOT_PICTURE
                        case D_BOOT_TIME:
                            _ui_settingsListChange(SETTING_BOOT_TIME, false);
                            break;
#endif
                        case D_MENU_MEMORY:
                            _ui_stepTuning(TUNE_MENU_MEMORY, -1);
                            break;
#ifdef CONFIG_FILE_BROWSER
                        case D_TEXT_SCROLL:
                            _ui_stepTuning(TUNE_TEXT_SCROLL, -1);
                            break;
#endif
                        case D_BATTERY_TRIM:
                            if (state.settings.vbatTrim > BATTERY_TRIM_MIN)
                                state.settings.vbatTrim--;
                            break;
                        default:
#ifdef CONFIG_PIX_FMT_RGB565
                            if (_ui_stepTheme(ui_state.menu_selected, -1))
                                break;
#endif
                            state.ui_screen = SETTINGS_DISPLAY;
                    }
                }
                else if(msg.keys & KEY_RIGHT || (ui_state.edit_mode &&
                        (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(+5);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(+4);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(+1);
                            vp_announceDisplayTimer();
                            break;
                        case D_SMETER:
                            _ui_stepTuning(TUNE_SMETER_SCALE, 1);
                            break;
#ifdef UI_LARGE_HOME
                        case D_HOME_SCREEN:
                            _ui_stepTuning(TUNE_HOME_SCREEN, 1);
                            break;
#endif
                        case D_BOOT_SCREEN:
                            _ui_stepTuning(TUNE_BOOT_SCREEN, 1);
                            break;
#ifdef CONFIG_BOOT_PICTURE
                        case D_BOOT_TIME:
                            _ui_settingsListChange(SETTING_BOOT_TIME, true);
                            break;
#endif
                        case D_MENU_MEMORY:
                            _ui_stepTuning(TUNE_MENU_MEMORY, 1);
                            break;
#ifdef CONFIG_FILE_BROWSER
                        case D_TEXT_SCROLL:
                            _ui_stepTuning(TUNE_TEXT_SCROLL, 1);
                            break;
#endif
                        case D_BATTERY_TRIM:
                            if (state.settings.vbatTrim < BATTERY_TRIM_MAX)
                                state.settings.vbatTrim++;
                            break;
                        default:
#ifdef CONFIG_PIX_FMT_RGB565
                            if (_ui_stepTheme(ui_state.menu_selected, 1))
                                break;
#endif
                            state.ui_screen = SETTINGS_DISPLAY;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(display_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(display_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#ifdef CONFIG_GPS
            case SETTINGS_GPS:
                if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                   (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                    msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case G_ENABLED:
                            if(state.settings.gps_enabled)
                                state.settings.gps_enabled = 0;
                            else
                                state.settings.gps_enabled = 1;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsEnabled,
                                                           queueFlags,
                                                           state.settings.gps_enabled);
                            break;
#ifdef CONFIG_RTC
                        case G_SET_TIME:
                            state.settings.gpsSetTime = !state.settings.gpsSetTime;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsSetTime,
                                                           queueFlags,
                                                           state.settings.gpsSetTime);
                            break;
                        case G_TIMEZONE:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_DOWN ||
                               msg.keys & KNOB_LEFT)
                                state.settings.utc_timezone -= 1;
                            else if(msg.keys & KEY_RIGHT || msg.keys & KEY_UP ||
                                    msg.keys & KNOB_RIGHT)
                                state.settings.utc_timezone += 1;
                            vp_announceTimeZone(state.settings.utc_timezone, queueFlags);
                            break;
#endif
                        case G_FORMAT:
                            if (msg.keys & (KEY_LEFT | KEY_DOWN | KNOB_LEFT))
                                state.settings.gpsFormat =
                                    (state.settings.gpsFormat + GPS_FORMATS - 1)
                                    % GPS_FORMATS;
                            else
                                state.settings.gpsFormat =
                                    (state.settings.gpsFormat + 1)
                                    % GPS_FORMATS;
                            break;
                        case G_TRIP_TO:
                            state.settings.gpsTripTo =
                                !state.settings.gpsTripTo;
                            break;
#ifdef CONFIG_FLASH_FS
                        case G_GPX_LOG:
                            if (msg.keys & (KEY_LEFT | KEY_DOWN | KNOB_LEFT))
                                state.settings.gpxLog =
                                    (state.settings.gpxLog + GPX_LOG_MODES - 1)
                                    % GPX_LOG_MODES;
                            else
                                state.settings.gpxLog =
                                    (state.settings.gpxLog + 1)
                                    % GPX_LOG_MODES;
                            break;
                        case G_SURVEY:
                            if (msg.keys & (KEY_LEFT | KEY_DOWN | KNOB_LEFT))
                                state.settings.gpsSurvey =
                                    (state.settings.gpsSurvey
                                     + GPS_SURVEY_MODES - 1)
                                    % GPS_SURVEY_MODES;
                            else
                                state.settings.gpsSurvey =
                                    (state.settings.gpsSurvey + 1)
                                    % GPS_SURVEY_MODES;
                            break;
#endif
                        default:
                            state.ui_screen = SETTINGS_GPS;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_gps_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_gps_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
            // Radio Settings
            case SETTINGS_RADIO:
            {
                if (ui_state.radio_section == RADIO_SECTION_LIST)
                {
                    _ui_radioSectionKey(msg);
                    break;
                }

                const uint8_t item = _ui_radioItem(&ui_state,
                                                   ui_state.menu_selected);
                // If the entry is selected with enter we are in edit_mode
                if (ui_state.edit_mode)
                {
                    switch(item)
                    {
                        case R_OFFSET:
                            // Handle offset frequency input
#if defined(CONFIG_UI_NO_KEYBOARD)
                            if(msg.long_press && msg.keys & KEY_ENTER)
                            {
                                // Long press on CONFIG_UI_NO_KEYBOARD causes digits to advance by one
                                ui_state.new_offset /= 10;
#else
                            if(msg.keys & KEY_ENTER)
                            {
#endif
                                // Apply new offset if it is within the hardware
                                // limits of the radio
                                freq_t new_freq = state.channel.rx_frequency + ui_state.new_offset;
                                if (_ui_freq_check_limits(new_freq))
                                {
                                    state.channel.tx_frequency = new_freq;
                                    vp_queueStringTableEntry(&currentLanguage->offset);
                                    vp_queueFrequency(ui_state.new_offset);
                                    ui_state.edit_mode = false;
                                }
                            }
                            else
                            if(msg.keys & KEY_ESC)
                            {
                                // Announce old frequency offset
                                vp_queueStringTableEntry(&currentLanguage->offset);
                                vp_queueFrequency((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                    msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_numberInputDel(&ui_state.new_offset);
                            }
#if defined(CONFIG_UI_NO_KEYBOARD)
                            else if(msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT || msg.keys & KEY_ENTER)
#else
                            else if(input_isNumberPressed(msg))
#endif
                            {
                                _ui_numberInputKeypad(&ui_state.new_offset, msg);
                                ui_state.input_position += 1;
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_queueFrequency(ui_state.new_offset);
                                f1Handled=true;
                            }
                            break;
                        case R_DIRECTION:
                            if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                               msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                // Invert frequency offset direction
                                if (state.channel.tx_frequency >= state.channel.rx_frequency)
                                    state.channel.tx_frequency -= 2 * ((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                                else // Switch to positive offset
                                    state.channel.tx_frequency -= 2 * ((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                            }
                            break;
                        case R_STEP:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                // Cycle over the available frequency steps
                                state.step_index++;
                                state.step_index %= n_freq_steps;
                            }
                            else if(msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                state.step_index += n_freq_steps;
                                state.step_index--;
                                state.step_index %= n_freq_steps;
                            }
                            break;
#ifdef CONFIG_FREQ_TRIM
                        case R_FREQ_TRIM:
                            if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
                                state.settings.freqTrim =
                                    _ui_stepClamp(state.settings.freqTrim, 1,
                                                  -FREQ_TRIM_MAX,
                                                  FREQ_TRIM_MAX);
                            else if (msg.keys
                                     & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
                                state.settings.freqTrim =
                                    _ui_stepClamp(state.settings.freqTrim, -1,
                                                  -FREQ_TRIM_MAX,
                                                  FREQ_TRIM_MAX);
                            *sync_rtx = true;
                            break;
#endif
#ifdef CONFIG_MASTER_TX_POWER
                        case R_TX_POWER:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT ||
                                msg.keys & KNOB_RIGHT) {
                                state.settings.masterTxPowerLevel =
                                    tx_power_level_next(
                                        state.settings.masterTxPowerLevel,
                                        true, true);
                            } else if (msg.keys & KEY_DOWN ||
                                       msg.keys & KEY_LEFT ||
                                       msg.keys & KNOB_LEFT) {
                                state.settings.masterTxPowerLevel =
                                    tx_power_level_next(
                                        state.settings.masterTxPowerLevel,
                                        false, true);
                            }
                            break;
                        case R_TX_LOW_TRIM:
                            if ((msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
                                && (state.settings.txLowTrim
                                    < TX_LOW_TRIM_MAX))
                                state.settings.txLowTrim++;
                            else if ((msg.keys
                                      & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
                                     && (state.settings.txLowTrim
                                         > TX_LOW_TRIM_MIN))
                                state.settings.txLowTrim--;
                            break;
                        case R_TX_POWER_CUSTOM: {
                            const uint16_t step = (msg.keys & KEY_HASH)
                                                      ? 100U : 10U;
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT ||
                                msg.keys & KNOB_RIGHT) {
                                state.settings.masterTxPowerCustom =
                                    state.settings.masterTxPowerCustom >
                                            4095U - step
                                        ? 4095U
                                        : state.settings.masterTxPowerCustom + step;
                            } else if (msg.keys & KEY_DOWN ||
                                       msg.keys & KEY_LEFT ||
                                       msg.keys & KNOB_LEFT) {
                                state.settings.masterTxPowerCustom =
                                    state.settings.masterTxPowerCustom < step
                                        ? 0U
                                        : (uint16_t)(state.settings.masterTxPowerCustom - step);
                            }
                            break;
                        }
#endif
#if defined(CONFIG_OOK) || defined(CONFIG_CW)
                        case R_PULSE_PA_HOLD:
                            if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT |
                                            KEY_RIGHT | KNOB_LEFT |
                                            KNOB_RIGHT))
                                state.settings.pulse_pa_hold =
                                    !state.settings.pulse_pa_hold;
                            break;
                        case R_PULSE_PA_LEAD: {
                            // A copy: settings_t is packed
                            uint16_t lead = state.settings.pulse_pa_lead_ms;
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT ||
                                msg.keys & KNOB_RIGHT) {
                                if (lead < PULSE_PA_LEAD_MAX_MS)
                                    lead += PULSE_PA_LEAD_STEP_MS;
                            } else if (msg.keys & KEY_DOWN ||
                                       msg.keys & KEY_LEFT ||
                                       msg.keys & KNOB_LEFT) {
                                if (lead >= PULSE_PA_LEAD_STEP_MS)
                                    lead -= PULSE_PA_LEAD_STEP_MS;
                                else
                                    lead = 0U;
                            }
                            state.settings.pulse_pa_lead_ms = lead;
                            break;
                        }
#endif
#ifdef CONFIG_DEVIATION_SETTINGS
                        // Copies: settings_t is packed
                        case R_M17_DEVIATION: {
                            uint16_t hz = state.settings.m17_deviation_hz;
                            hz = _ui_editDeviation(hz, m17Deviations, msg);
                            state.settings.m17_deviation_hz = hz;
                            *sync_rtx = true;
                            break;
                        }
                        case R_YSF_DEVIATION: {
                            uint16_t hz = state.settings.ysf_deviation_hz;
                            hz = _ui_editDeviation(hz, ysfDeviations, msg);
                            state.settings.ysf_deviation_hz = hz;
                            *sync_rtx = true;
                            break;
                        }
                        case R_DMR_DEVIATION: {
                            uint16_t hz = state.settings.dmr_deviation_hz;
                            hz = _ui_editDeviation(hz, dmrDeviations, msg);
                            state.settings.dmr_deviation_hz = hz;
                            *sync_rtx = true;
                            break;
                        }
#endif
#ifdef CONFIG_CHIP_MODEM
#ifndef CONFIG_CHIP_MODEM_ONLY
                        case R_CHIP_PATH:
                            state.settings.chip_path =
                                _ui_cycleOption(state.settings.chip_path, 1,
                                                msg);
                            *sync_rtx = true;
                            break;
#endif
                        case R_CHIP_RX_INV_VHF:
                            state.settings.chip_rx_inv_vhf =
                                _ui_cycleOption(state.settings.chip_rx_inv_vhf,
                                                1, msg);
                            *sync_rtx = true;
                            break;
                        case R_CHIP_RX_INV_UHF:
                            state.settings.chip_rx_inv_uhf =
                                _ui_cycleOption(state.settings.chip_rx_inv_uhf,
                                                1, msg);
                            *sync_rtx = true;
                            break;
                        case R_CHIP_TX_INVERT:
                            state.settings.chip_tx_invert =
                                _ui_cycleOption(state.settings.chip_tx_invert,
                                                1, msg);
                            *sync_rtx = true;
                            break;
                        case R_CHIP_RX_GAIN: {
                            // 1 to 7: cycled as 0 to 6
                            uint8_t gain = state.settings.chip_rx_gain - 1;
                            gain = _ui_cycleOption(gain, 6, msg);
                            state.settings.chip_rx_gain = gain + 1;
                            *sync_rtx = true;
                            break;
                        }
                        case R_CHIP_IDLE:
                            state.settings.chip_idle =
                                _ui_cycleOption(state.settings.chip_idle, 3,
                                                msg);
                            *sync_rtx = true;
                            break;
                        case R_CHIP_DIBITS:
                            state.settings.chip_dibits =
                                _ui_cycleOption(state.settings.chip_dibits, 3,
                                                msg);
                            *sync_rtx = true;
                            break;
                        case R_CHIP_TIMEOUT:
                            state.settings.chip_timeout =
                                _ui_cycleOption(state.settings.chip_timeout, 3,
                                                msg);
                            *sync_rtx = true;
                            break;
#endif
#ifdef CONFIG_SCAN
                        case R_SCAN_RESUME:
                        case R_SCAN_HANG:
                        case R_SCAN_DWELL:
                        case R_SCAN_LOWER:
                        case R_SCAN_UPPER:
                        case R_SCAN_PTT:
                        case R_SCAN_PRIORITY:
                        case R_SCAN_PRIORITY_TIME:
                        case R_SCAN_PRIORITY_ON_STOP:
                        case R_SCAN_GUARD:
                        case R_SCAN_LISTEN_FM:
                        case R_SCAN_LISTEN_TONE:
                        case R_SCAN_LISTEN_DMR:
                        case R_SCAN_LISTEN_M17:
                        case R_SCAN_LISTEN_YSF:
                        case R_SCAN_DELETE:
                        case R_SCAN_LIST: {
                            const freq_t vfo =
                                (ui_state.last_main_state == MAIN_MEM)
                                    ? state.vfo_channel.rx_frequency
                                    : state.channel.rx_frequency;
                            ui_scanEditSetting(item
                                                   - R_SCAN_RESUME,
                                               msg, vfo);
                            break;
                        }
#endif
#ifdef CONFIG_DUAL_WATCH
                        case R_DUAL_WATCH:
                        case R_DUAL_MODE:
                        case R_DUAL_QUIET:
                        case R_DUAL_INTERVAL:
                        case R_DUAL_HANG:
                        case R_DUAL_GUARD:
                        case R_DUAL_ALERT:
                        case R_DUAL_PTT:
                        case R_DUAL_LIST:
                        case R_DUAL_ROUND:
                            ui_dualEditSetting(item
                                                   - R_DUAL_WATCH,
                                               msg);
                            break;
#endif
#ifdef CONFIG_FLASH_FS
                        case R_LOG_FLUSH_RX:
                            state.settings.log_flush_rx =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->logFlushRx,
                                    state.settings.log_flush_rx, LOG_FLUSH_RX_COUNT);
                            break;
                        case R_LOG_PERIOD:
                            state.settings.log_period =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->logPeriod,
                                    state.settings.log_period, LOG_PERIOD_COUNT);
                            break;
                        case R_LOG_LEVEL:
                            state.settings.log_level =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->logLevel,
                                    state.settings.log_level, LOG_LEVEL_DEBUG + 1);
                            log_setLevel(state.settings.log_level);
                            break;
                        case R_LOG_RING:
                            // Takes effect at the next boot
                            state.settings.log_ring =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->logBuffer,
                                    state.settings.log_ring, LOG_RING_COUNT);
                            break;
#endif
#ifdef CONFIG_YSF
                        case R_YSF_PREAMBLE:
                            _ui_stepTuning(TUNE_YSF_PREAMBLE,
                                           _ui_stepDirection(msg));
                            break;
#endif
#ifdef CONFIG_BANDPLAN
                        case R_SHIFT_REGION:
                            state.settings.bandplan_region =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->shiftRegion,
                                    state.settings.bandplan_region,
                                    BANDPLAN_REGIONS);
                            break;
                        case R_SHIFT_AUTO:
                            state.settings.shift_auto =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->autoShift,
                                    state.settings.shift_auto, 2);
                            break;
#endif
#ifdef CONFIG_TX_STATUS
                        case R_TX_STATUS:
                            state.settings.tx_status =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->txStatus,
                                    state.settings.tx_status, 2);
                            break;
                        case R_TX_TIMER:
                            state.settings.tx_timer =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->txTimer,
                                    state.settings.tx_timer,
                                    TX_TIMER_CHOICES);
                            break;
                        case R_TX_TIMER_END:
                            state.settings.txTimerEnd =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->txTimerEnd,
                                    state.settings.txTimerEnd, 2);
                            break;
                        case R_TOT_ALERT:
                            state.settings.totAlert =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->totAlert,
                                    state.settings.totAlert, TOT_ALERTS);
                            break;
                        case R_PTT_TOGGLE:
                            state.settings.pttToggle =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->pttToggle,
                                    state.settings.pttToggle, 2);
                            break;
#endif
#ifdef CONFIG_EVENT_LOG
                        case R_EVENT_LOG:
                            state.settings.event_log =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->eventLog,
                                    state.settings.event_log, 2);
                            eventlog_setEnabled(state.settings.event_log);
                            break;
#endif
#ifdef CONFIG_SCREENSHOT
                        case R_SCREENSHOT_KEY:
                            state.settings.screenshotKey =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->screenshotKey,
                                    state.settings.screenshotKey,
                                    SCREENSHOT_KEYS);
                            break;
#endif
#ifdef CONFIG_FILE_TRANSFER
                        case R_FILE_RX:
                            state.settings.fileRx =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->fileRx,
                                    state.settings.fileRx, 2);
                            break;
                        case R_SHARE_SPARE:
                        case R_FILE_RETRY: {
                            const uint16_t id =
                                (item == R_FILE_RETRY) ? SETTING_FILE_RETRY :
                                                         SETTING_SHARE_SPARE;

                            if (msg.keys & (KEY_UP | KNOB_RIGHT))
                                _ui_settingsListChange(id, true);
                            else if (msg.keys & (KEY_DOWN | KNOB_LEFT))
                                _ui_settingsListChange(id, false);
                            break;
                        }
#endif
#ifdef CONFIG_TX_IN_MENUS
                        case R_TX_IN_MENUS:
                        case R_TX_OWN: {
                            const uint16_t id =
                                (item == R_TX_OWN) ? SETTING_TX_OWN :
                                                     SETTING_TX_IN_MENUS;
                            if (msg.keys & (KEY_UP | KNOB_RIGHT))
                                _ui_settingsListChange(id, true);
                            else if (msg.keys & (KEY_DOWN | KNOB_LEFT))
                                _ui_settingsListChange(id, false);
                            break;
                        }
#endif
#ifdef CONFIG_MIC_COMP
                        case R_MIC_COMP:
                            if (msg.keys & (KEY_UP | KNOB_RIGHT))
                                _ui_settingsListChange(SETTING_MIC_COMP, true);
                            else if (msg.keys & (KEY_DOWN | KNOB_LEFT))
                                _ui_settingsListChange(SETTING_MIC_COMP, false);
                            break;
#endif
#ifdef CONFIG_USB_MTP
                        case R_USB_FILES_END:
                            state.settings.usbFilesExit =
                                _ui_cycleChoice(
                                    msg, &currentLanguage->usbFilesEnd,
                                    state.settings.usbFilesExit, 2);
                            break;
#endif
                        default:
                            state.ui_screen = SETTINGS_RADIO;
                    }
                    // If ENTER or ESC are pressed, exit edit mode, R_OFFSET is managed separately
                    if((item != R_OFFSET && msg.keys & KEY_ENTER) || msg.keys & KEY_ESC)
                        ui_state.edit_mode = false;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(_ui_radioCount(&ui_state));
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(_ui_radioCount(&ui_state));
#ifdef CONFIG_USB_MTP
                else if((msg.keys & KEY_ENTER) &&
                        (item == R_USB_FILES)) {
                    _ui_usbFilesOpen();
                }
#endif
                else if(msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                    // If we are entering R_OFFSET clear temp offset
                    if (item == R_OFFSET)
                        ui_state.new_offset = 0;
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(msg.keys & KEY_ESC)
                {
                    // Back to the sections, on the one left
                    ui_state.menu_selected = ui_state.radio_section;
                    ui_state.radio_section = RADIO_SECTION_LIST;
                    vp_playMenuBeepIfNeeded(true);
                }
                break;
            }
#ifdef CONFIG_RTTY
            case SETTINGS_RTTY:
                if (ui_state.edit_rtty_sms_id) {
                    if (msg.keys & KEY_ENTER) {
                        _ui_textInputConfirm(ui_state.new_callsign);
                        char *end = NULL;
                        const unsigned long value =
                            strtoul(ui_state.new_callsign, &end, 10);
                        if ((end != ui_state.new_callsign) && (*end == '\0') &&
                            (value <= 0xFFFFFFUL)) {
                            if (ui_state.menu_selected == RTTY_SMS_SOURCE)
                                state.settings.rtty_sms_source = (uint32_t)value;
                            else
                                state.settings.rtty_sms_destination = (uint32_t)value;
                        }
                        ui_state.edit_rtty_sms_id = false;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_ESC) {
                        ui_state.edit_rtty_sms_id = false;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT) {
                        _ui_textInputDel(ui_state.new_callsign);
                    } else if (input_isNumberPressed(msg)) {
                        _ui_numInputKeypad(ui_state.new_callsign, 8U, msg);
                    }
                } else if (ui_state.edit_mode &&
                           (ui_state.menu_selected == RTTY_SMS_MODE)) {
                    if (msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                        msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                        msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT ||
                        msg.keys & KEY_ENTER) {
                        state.settings.rtty_sms_enabled =
                            !state.settings.rtty_sms_enabled;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_ESC) {
                        ui_state.edit_mode = false;
                    }
                } else if (msg.keys & KEY_ENTER) {
                    if (ui_state.menu_selected == RTTY_SMS_MODE) {
                        ui_state.edit_mode = true;
                    } else {
                        ui_state.edit_rtty_sms_id = true;
                        if (ui_state.menu_selected == RTTY_SMS_SOURCE)
                            sniprintf(ui_state.new_callsign,
                                      sizeof(ui_state.new_callsign), "%lu",
                                      (unsigned long)state.settings.rtty_sms_source);
                        else
                            sniprintf(ui_state.new_callsign,
                                      sizeof(ui_state.new_callsign), "%lu",
                                      (unsigned long)state.settings.rtty_sms_destination);
                        ui_state.input_position = strlen(ui_state.new_callsign);
                        ui_state.last_keypress = 0;
                    }
                    ui_state.edit_mode = true;
                } else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    _ui_menuUp(settings_rtty_num);
                }
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    _ui_menuDown(settings_rtty_num);
                }
                else if (msg.keys & KEY_ESC)
                {
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
#endif
#ifdef CONFIG_POCSAG
            case SETTINGS_POCSAG:
                if (ui_state.edit_pocsag_ric) {
                    if (msg.keys & KEY_ENTER) {
                        _ui_textInputConfirm(ui_state.new_callsign);
                        char *end = NULL;
                        const unsigned long ric = strtoul(ui_state.new_callsign,
                                                          &end, 10);
                        if ((end != ui_state.new_callsign) && (*end == '\0') &&
                            (ric <= POCSAG_MAX_RIC)) {
                            if (ui_state.menu_selected == POCSAG_RIC)
                                state.settings.pocsag_ric = (uint32_t)ric;
                            else
                                state.settings.pocsag_own_ric = (uint32_t)ric;
                        }
                        ui_state.edit_pocsag_ric = false;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_ESC) {
                        ui_state.edit_pocsag_ric = false;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT) {
                        _ui_textInputDel(ui_state.new_callsign);
                    } else if (input_isNumberPressed(msg)) {
                        _ui_numInputKeypad(ui_state.new_callsign, 9U, msg);
                    }
                } else if (ui_state.edit_mode) {
                    if (ui_state.menu_selected == POCSAG_BAUD) {
                        if (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            state.settings.pocsag_baud =
                                state.settings.pocsag_baud == 512U ? 1200U :
                                state.settings.pocsag_baud == 1200U ? 2400U : 512U;
                        else if (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                            state.settings.pocsag_baud =
                                state.settings.pocsag_baud == 512U ? 2400U :
                                state.settings.pocsag_baud == 2400U ? 1200U : 512U;
                        else if (msg.keys & KEY_ENTER || msg.keys & KEY_ESC)
                            ui_state.edit_mode = false;
                    }
#ifdef CONFIG_TX_FREQ_SHIFT
                    else if (ui_state.menu_selected == POCSAG_TX_SHIFT) {
                        if (msg.keys & KEY_ESC)
                            ui_state.edit_mode = false;
                        else
                            _ui_editTuning(TUNE_POCSAG_TX_SHIFT, msg,
                                           sync_rtx);
                    }
#endif
                }
#ifdef CONFIG_DATA_RX
#ifndef CONFIG_RX_TAP_I2S
                else if ((msg.keys & KEY_ENTER) &&
                         (ui_state.menu_selected == POCSAG_PAGERS))
                    state.settings.pagerRx =
                        (state.settings.pagerRx + 1U) % PAGER_RX_NUM;
#endif
                else if ((msg.keys & KEY_ENTER) &&
                         (ui_state.menu_selected == POCSAG_RIC_FILTER)) {
                    state.settings.pocsagRicFilter =
                        (state.settings.pocsagRicFilter + 1U) %
                        POCSAG_RIC_FILTERS;
                    // The file may have changed on the computer
                    pocsagRx_loadRics(NULL);
                } else if ((msg.keys & KEY_ENTER) &&
                           (ui_state.menu_selected == POCSAG_SAVE)) {
                    state.settings.pocsagSave = !state.settings.pocsagSave;
                } else if ((msg.keys & KEY_ENTER) &&
                           (ui_state.menu_selected == POCSAG_COMBINE)) {
                    _ui_settingsListChange(SETTING_POCSAG_COPIES, true);
                } else if ((msg.keys & KEY_ENTER) &&
                           (ui_state.menu_selected == POCSAG_RECEIVED)) {
                    pocsagRx_loadRics(NULL);
                    ui_state.menu_selected = 0U;
                    state.ui_screen = SETTINGS_POCSAG_LOG;
                }
#endif
                else if (msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                    if ((ui_state.menu_selected == POCSAG_RIC) ||
                               (ui_state.menu_selected == POCSAG_OWN_RIC)) {
                        ui_state.edit_pocsag_ric = true;
                        sniprintf(ui_state.new_callsign,
                                  sizeof(ui_state.new_callsign), "%lu",
                                  (unsigned long)(ui_state.menu_selected ==
                                                          POCSAG_RIC
                                                      ? state.settings.pocsag_ric
                                                      : state.settings.pocsag_own_ric));
                        ui_state.input_position = strlen(ui_state.new_callsign);
                        ui_state.last_keypress = 0;
                    }
                } else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT) {
                    _ui_menuUp(settings_pocsag_num);
                } else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT) {
                    _ui_menuDown(settings_pocsag_num);
                } else if (msg.keys & KEY_ESC) {
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
#endif
#if defined(CONFIG_POCSAG) && defined(CONFIG_DATA_RX)
            case SETTINGS_POCSAG_LOG: {
                // Newest page first
                const uint8_t pages = (uint8_t)pocsagRx_pageCount();
                if ((msg.keys & KEY_UP || msg.keys & KNOB_LEFT) &&
                    (pages > 0U))
                    _ui_menuUp(pages);
                else if ((msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT) &&
                         (pages > 0U))
                    _ui_menuDown(pages);
                else if (msg.keys & KEY_ESC) {
                    state.ui_screen = SETTINGS_POCSAG;
                    ui_state.menu_selected = POCSAG_RECEIVED;
                }
                break;
            }
#endif
#ifdef CONFIG_CW
            case SETTINGS_CW:
                if (ui_state.edit_mode) {
                    if (ui_state.menu_selected == CW_KEYING) {
                        if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT |
                                        KNOB_LEFT | KNOB_RIGHT | KEY_ENTER))
                            state.settings.cw_keying =
                                state.settings.cw_keying == CW_KEYING_CARRIER
                                    ? CW_KEYING_AUDIO : CW_KEYING_CARRIER;
                    } else if (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT) {
                        state.settings.cw_wpm = state.settings.cw_wpm >= 60U
                                                    ? 5U
                                                    : state.settings.cw_wpm + 5U;
                    } else if (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT) {
                        state.settings.cw_wpm = state.settings.cw_wpm <= 5U
                                                    ? 60U
                                                    : state.settings.cw_wpm - 5U;
                    }
                    if (msg.keys & KEY_ENTER || msg.keys & KEY_ESC)
                        ui_state.edit_mode = false;
                } else if (msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                } else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT) {
                    _ui_menuUp(settings_cw_num);
                } else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT) {
                    _ui_menuDown(settings_cw_num);
                } else if (msg.keys & KEY_ESC) {
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
#endif
#ifdef CONFIG_OOK
            case SETTINGS_OOK: {
                const uint8_t ookEntries = (uint8_t)_ui_ookEntries();
                if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(ookEntries);
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(ookEntries);
                else if (msg.keys & KEY_ENTER) {
                    uint8_t index = ui_state.menu_selected;
                    ui_state.edit_ook_preset = ookNewPreset;
#ifdef CONFIG_OOK_RX
                    if (index > ui_state.ook_presets.count) {
                        const int kind = _ui_ookRxEnter(
                            index - (ui_state.ook_presets.count + 1U),
                            &ui_state.edit_ook_preset);
                        if (kind < 0)
                            vp_announceError(vpqInit);
                        if (kind <= 0)
                            break;
                        // A code heard: edited as a new preset
                        index = (uint8_t)ui_state.ook_presets.count;
                    }
#endif
                    if ((index >= ui_state.ook_presets.count) &&
                        (index >= OOK_PRESETS_MAX)) {
                        vp_announceError(vpqInit);
                        break;
                    }
                    ui_state.edit_ook_profile_index = index;
                    // Opening a preset chooses it for the PTT
                    if (index < ui_state.ook_presets.count) {
                        state.settings.ook_selected_profile = index;
                        _ui_ookActivate(sync_rtx);
                        ui_state.edit_ook_preset =
                            ui_state.ook_presets.preset[index];
                    }
                    ui_state.menu_selected = 0U;
                    ui_state.edit_mode = false;
                    ui_state.edit_ook_name = false;
                    ui_state.edit_ook_number_active = false;
                    state.ui_screen = SETTINGS_OOK_PROFILE;
                } else if (msg.keys & KEY_ESC) {
                    ookPresets_free(&ui_state.ook_presets);
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
            }

            case SETTINGS_OOK_PROFILE:
                if (ui_state.edit_ook_name) {
                    if (msg.keys & KEY_ENTER) {
                        _ui_textInputConfirm(ui_state.new_channel_name);
                        memset(ui_state.edit_ook_preset.remote.name, 0,
                               sizeof(ui_state.edit_ook_preset.remote.name));
                        strncpy(ui_state.edit_ook_preset.remote.name,
                                ui_state.new_channel_name,
                                sizeof(ui_state.edit_ook_preset.remote.name) - 1U);
                        ui_state.edit_ook_name = false;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_ESC) {
                        ui_state.edit_ook_name = false;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT) {
                        _ui_textInputDel(ui_state.new_channel_name);
                    } else if (input_isCharPressed(msg)) {
                        _ui_textInputKeypad(ui_state.new_channel_name,
                                            OOK_REMOTE_NAME_SIZE - 1U,
                                            msg, false);
                    }
                } else if (ui_state.edit_ook_number_active) {
                    if (msg.keys & KEY_ENTER) {
                        _ui_textInputConfirm(ui_state.new_ook_number);
                        const bool trits =
                            (ui_state.menu_selected == OOK_PROFILE_CODE) &&
                            (ui_state.edit_ook_preset.remote.protocol ==
                             OOK_PROTOCOL_PT2262);
                        char *end = NULL;
                        const unsigned long long value =
                            strtoull(ui_state.new_ook_number, &end, 10);
                        const bool valid = (end != ui_state.new_ook_number) &&
                                           (*end == '\0') &&
                                           (value <= UINT32_MAX);

                        bool accepted = false;
                        if (trits) {
                            uint32_t code = 0U;
                            const uint8_t count = ook_parseTrits(
                                ui_state.new_ook_number, &code);
                            accepted = count != 0U;
                            if (accepted) {
                                ui_state.edit_ook_preset.remote.code = code;
                                ui_state.edit_ook_preset.remote.argument = count;
                            }
                        } else if (ui_state.menu_selected == OOK_PROFILE_FREQ) {
                            accepted = _ui_ookSetFrequency();
                        } else if (valid) {
                            accepted = true;
                            switch (ui_state.menu_selected) {
                                case OOK_PROFILE_CODE:
                                    ui_state.edit_ook_preset.remote.code =
                                        (uint32_t)value;
                                    break;
                                case OOK_PROFILE_ARGUMENT:
                                    accepted = value <= UINT8_MAX;
                                    if (accepted)
                                        ui_state.edit_ook_preset.remote.argument =
                                            (uint8_t)value;
                                    break;
                                case OOK_PROFILE_EXTRA:
                                    accepted = value <= UINT8_MAX;
                                    if (accepted)
                                        ui_state.edit_ook_preset.remote.extra =
                                            (uint8_t)value;
                                    break;
                                case OOK_PROFILE_PULSE:
                                    accepted = (value >= OOK_PULSE_MIN_US) &&
                                               (value <= OOK_PULSE_MAX_US);
                                    if (accepted)
                                        ui_state.edit_ook_preset.remote.pulse_us =
                                            (uint32_t)value;
                                    break;
                                case OOK_PROFILE_REPEATS:
                                    accepted = (value > 0U) &&
                                               (value <= OOK_MAX_REPEATS);
                                    if (accepted)
                                        ui_state.edit_ook_preset.remote.repeats =
                                            (uint16_t)value;
                                    break;
                            }
                        }
                        if (!accepted)
                            vp_announceError(vpqInit);
                        ui_state.edit_ook_number_active = false;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_ESC) {
                        ui_state.edit_ook_number_active = false;
                        ui_state.edit_mode = false;
                    } else if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT) {
                        _ui_textInputDel(ui_state.new_ook_number);
                    } else if ((ui_state.menu_selected == OOK_PROFILE_FREQ) &&
                               (msg.keys & KEY_STAR)) {
                        _ui_ookTypePoint();
                    } else if (input_isNumberPressed(msg)) {
                        _ui_numInputKeypad(ui_state.new_ook_number,
                                           sizeof(ui_state.new_ook_number) - 1U,
                                           msg);
                    }
                } else if (ui_state.edit_mode) {
                    if (ui_state.menu_selected == OOK_PROFILE_PROTOCOL) {
                        if (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT) {
                            ui_state.edit_ook_preset.remote.protocol =
                                (uint8_t)((ui_state.edit_ook_preset.remote.protocol + 1U) %
                                          OOK_PROTOCOL_COUNT);
                        } else if (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT) {
                            ui_state.edit_ook_preset.remote.protocol =
                                (uint8_t)((ui_state.edit_ook_preset.remote.protocol +
                                           OOK_PROTOCOL_COUNT - 1U) %
                                          OOK_PROTOCOL_COUNT);
                        } else if (msg.keys & KEY_ENTER || msg.keys & KEY_ESC) {
                            ui_state.edit_mode = false;
                        }
                    }
                } else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT) {
                    _ui_menuUp(ook_profile_edit_num);
                } else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT) {
                    _ui_menuDown(ook_profile_edit_num);
                } else if (msg.keys & KEY_ENTER) {
                    if ((ui_state.menu_selected == OOK_PROFILE_SAVE) ||
                        (ui_state.menu_selected == OOK_PROFILE_DELETE)) {
                        const int ret =
                            (ui_state.menu_selected == OOK_PROFILE_SAVE)
                                ? _ui_ookSave(sync_rtx)
                                : _ui_ookDelete(sync_rtx);
                        if (ret < 0) {
                            vp_announceError(vpqInit);
                            break;
                        }
                        state.ui_screen = SETTINGS_OOK;
                        ui_state.menu_selected =
                            ui_state.edit_ook_profile_index;
                        if (ui_state.menu_selected >
                            ui_state.ook_presets.count)
                            ui_state.menu_selected =
                                (uint8_t)ui_state.ook_presets.count;
                    } else if (ui_state.menu_selected == OOK_PROFILE_NAME) {
                        memset(ui_state.new_channel_name, 0,
                               sizeof(ui_state.new_channel_name));
                        strncpy(ui_state.new_channel_name,
                                ui_state.edit_ook_preset.remote.name,
                                sizeof(ui_state.new_channel_name) - 1U);
                        // Fresh multi-tap state: the first key appends
                        ui_state.input_position =
                            strlen(ui_state.new_channel_name);
                        ui_state.input_set = 0;
                        ui_state.last_keypress = 0;
                        ui_state.edit_ook_name = true;
                        ui_state.edit_mode = true;
                    } else if (ui_state.menu_selected != OOK_PROFILE_PROTOCOL) {
                        // Start from an empty field: ESC keeps the old value
                        _ui_textInputReset(ui_state.new_ook_number,
                                           sizeof(ui_state.new_ook_number));
                        ui_state.edit_ook_number_active = true;
                        ui_state.edit_mode = true;
                    } else {
                        ui_state.edit_mode = true;
                    }
                } else if (msg.keys & KEY_ESC) {
                    state.ui_screen = SETTINGS_OOK;
                    ui_state.menu_selected = ui_state.edit_ook_profile_index;
                }
                break;
#endif
#ifdef CONFIG_M17
            // M17 Settings
            case SETTINGS_M17:
                if(ui_state.edit_mode)
                {
                    switch (ui_state.menu_selected)
                    {
                        case M17_CALLSIGN:
                            // Handle text input for M17 callsign
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_callsign);
                                // Save selected callsign and disable input mode
                                strncpy(state.settings.callsign, ui_state.new_callsign, 10);
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected callsign and disable input mode
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_callsign);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  true, true, ui_state.new_callsign);
                                f1Handled=true;
                            }
                            break;
                        case M17_METATEXT:
                            // Handle text input for the M17 meta text
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_meta_text);
                                // Save selected message and disable input mode
                                strncpy(state.settings.M17_meta_text, ui_state.new_meta_text, 52);
                                ui_state.edit_meta_text = false;
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  false, true, state.settings.M17_meta_text);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected message and disable input mode
                                ui_state.edit_meta_text = false;
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  false, true, state.settings.M17_meta_text);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_meta_text);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_meta_text, 52, msg, false);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  true, true, ui_state.new_meta_text);
                                f1Handled=true;
                            }
                            break;
                        case M17_CAN:
                            if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                                _ui_changeM17Can(-1);
                            else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                                _ui_changeM17Can(+1);
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_CAN_RX:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                (ui_state.edit_mode &&
                                 (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                  msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                            {
                                state.settings.m17_can_rx =
                                    !state.settings.m17_can_rx;
                            }
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
#ifdef CONFIG_M17_DEST
                        case M17_ITEM_CMD_SEND:
                            if(msg.keys & (KEY_ENTER | KEY_ESC))
                                ui_state.edit_mode = false;
                            else
                                state.settings.m17CmdSend = _ui_cycleChoice(
                                    msg, &currentLanguage->m17CmdSend,
                                    state.settings.m17CmdSend, 2);
                            break;
                        case M17_ITEM_CMD_LENGTH:
                            if(msg.keys & (KEY_ENTER | KEY_ESC))
                                ui_state.edit_mode = false;
                            else
                                state.settings.m17CmdLength = _ui_cycleChoice(
                                    msg, &currentLanguage->m17CmdLength,
                                    state.settings.m17CmdLength, 3);
                            break;
#endif
#ifdef CONFIG_M17_BUSY_WAIT
                        case M17_ITEM_BUSY_WAIT:
                            if(msg.keys & (KEY_ENTER | KEY_ESC))
                                ui_state.edit_mode = false;
                            else
                                state.settings.m17BusyWait = _ui_cycleChoice(
                                    msg, &currentLanguage->m17BusyWait,
                                    state.settings.m17BusyWait, 4);
                            break;
#endif
#ifdef CONFIG_M17_FAST
                        case M17_ITEM_SPEED:
                        case M17_ITEM_PREAMBLE:
                        {
                            const uint16_t id =
                                (ui_state.menu_selected == M17_ITEM_SPEED) ?
                                    SETTING_M17_SPEED : SETTING_M17_PREAMBLE;
                            if(msg.keys & (KEY_ENTER | KEY_ESC))
                                ui_state.edit_mode = false;
                            else if(msg.keys & (KEY_UP | KNOB_RIGHT))
                                _ui_settingsListChange(id, true);
                            else if(msg.keys & (KEY_DOWN | KNOB_LEFT))
                                _ui_settingsListChange(id, false);
                            break;
                        }
#endif
                        default:
                            ui_state.edit_mode = false;
                            break;
                    }
                }
                else
                {
#ifdef CONFIG_M17_DEST
                    if((msg.keys & KEY_ENTER)
                       && (ui_state.menu_selected == M17_ITEM_DEST))
                    {
                        if(_ui_m17DestEnter() == 0)
                        {
                            ui_state.menu_selected = 0;
                            state.ui_screen = M17_DEST;
                        }
                    }
                    else
#endif
#ifdef CONFIG_M17_BERT
                    if((msg.keys & KEY_ENTER)
                       && (ui_state.menu_selected == M17_ITEM_BERT))
                    {
                        _ui_m17BertEnter(sync_rtx);
                        state.ui_screen = M17_BERT;
                    }
                    else
#endif
                    if(msg.keys & KEY_ENTER)
                    {
                        // Enable edit mode
                        ui_state.edit_mode = true;

                        // If callsign input, reset text input variables
                        if(ui_state.menu_selected == M17_CALLSIGN)
                        {
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                            vp_announceBuffer(&currentLanguage->callsign,
                                            true, true, ui_state.new_callsign);
                        }
                        // If message input, reset text input variables
                        if(ui_state.menu_selected == M17_METATEXT)
                        {
                            //   ui_state.edit_mode = false;
                            ui_state.edit_meta_text = true;
                            _ui_textInputReset(ui_state.new_meta_text,
                                    sizeof(ui_state.new_meta_text));
                            vp_announceBuffer(&currentLanguage->metaText,
                                            true, true, ui_state.new_meta_text);
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                        _ui_menuUp(settings_m17_num);
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                        _ui_menuDown(settings_m17_num);
                    else if((msg.keys & KEY_RIGHT) && (ui_state.menu_selected == M17_CAN))
                            _ui_changeM17Can(+1);
                    else if((msg.keys & KEY_LEFT)  && (ui_state.menu_selected == M17_CAN))
                            _ui_changeM17Can(-1);
                    else if(msg.keys & KEY_ESC)
                    {
                        *sync_rtx = true;
                        _ui_menuBack(MENU_SETTINGS);
                    }
                }
                break;
#endif
#ifdef CONFIG_YSF
            case SETTINGS_YSF:
                _ui_digitsListKey(msg, sync_rtx, ui_ysfSettings,
                                  ui_ysfSettingsNum, 0, false);
                break;
#endif
#ifdef CONFIG_NXDN
            case SETTINGS_NXDN:
                _ui_digitsListKey(msg, sync_rtx, ui_nxdnSettings,
                                  ui_nxdnSettingsNum, 0, false);
                break;
#endif
#ifdef CONFIG_DSTAR
            case SETTINGS_DSTAR:
                _ui_digitsListKey(msg, sync_rtx, ui_dstarSettings,
                                  ui_dstarSettingsNum, 0, true);
                break;
#endif
#ifdef CONFIG_RX_ALL
            case SETTINGS_RX_ALL:
                _ui_digitsListKey(msg, sync_rtx, ui_rxAllSettings,
                                  ui_rxAllSettingsNum, 0, false);
                break;
#endif
#ifdef CONFIG_SELCALL
            case SETTINGS_SELCALL:
                _ui_digitsListKey(msg, sync_rtx, ui_selcallSettings,
                                  ui_selcallSettingsNum, 0, false);
                break;
#endif
#ifdef CONFIG_PIN_LOCK
            case SETTINGS_SECURITY:
                _ui_digitsListKey(msg, sync_rtx, ui_securitySettings,
                                  ui_securitySettingsNum, 0, false);
                break;
#endif
#ifdef CONFIG_DMR
            case SETTINGS_DMR_EXTRAS:
                if (ui_state.edit_mode) {
                    const uint16_t id =
                        ui_dmrExtrasSettings[ui_state.menu_selected];
                    if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
                        _ui_settingsListChange(id, true);
                    else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
                        _ui_settingsListChange(id, false);
                    else if (msg.keys & (KEY_ENTER | KEY_ESC))
                        ui_state.edit_mode = false;
                } else if (msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
                    _ui_menuUp(ui_dmrExtrasSettingsNum);
                } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
                    _ui_menuDown(ui_dmrExtrasSettingsNum);
                } else if (msg.keys & KEY_ESC) {
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
            case SETTINGS_DMR:
                if(ui_state.edit_mode && (ui_state.menu_selected == DMR_ID))
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        _ui_textInputConfirm(ui_state.new_callsign);
                        unsigned long id = strtoul(ui_state.new_callsign, NULL, 10);
                        state.settings.dmr_id = (id <= 0xFFFFFF) ? id : 0;
                        ui_state.edit_mode = false;
                        *sync_rtx = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                            msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                    {
                        _ui_textInputDel(ui_state.new_callsign);
                    }
                    else if(input_isCharPressed(msg))
                    {
                        _ui_numInputKeypad(ui_state.new_callsign, 8, msg);
                    }
                }
                else if((msg.keys & KEY_ENTER) && (ui_state.menu_selected == DMR_ID))
                {
                    ui_state.edit_mode = true;
                    _ui_textInputReset(ui_state.new_callsign,
                                       sizeof(ui_state.new_callsign));
                }
                else if(msg.keys & (KEY_ENTER | KEY_LEFT | KEY_RIGHT))
                {
                    if(ui_state.menu_selected == DMR_TG_FILTER)
                    {
                        int8_t dir = (msg.keys & KEY_LEFT) ? -1 : 1;
                        state.settings.dmr_tgFilter =
                            (state.settings.dmr_tgFilter + 3 + dir) % 3;
                        *sync_rtx = true;
                    }
                    else if(ui_state.menu_selected == DMR_CC_FILTER)
                    {
                        state.settings.dmr_ccAny = !state.settings.dmr_ccAny;
                        *sync_rtx = true;
                    }
                    else if(ui_state.menu_selected == DMR_MIC)
                    {
                        _ui_stepTuning(TUNE_DMR_MIC_GAIN,
                                       (msg.keys & KEY_LEFT) ? -1 : 1);
                        *sync_rtx = true;
                    }
#ifdef CONFIG_TX_FREQ_SHIFT
                    else if(ui_state.menu_selected == DMR_TX_SHIFT)
                    {
                        _ui_stepTuning(TUNE_DMR_TX_SHIFT,
                                       (msg.keys & KEY_LEFT) ? -1 : 1);
                        *sync_rtx = true;
                    }
#endif
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_dmr_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_dmr_num);
                else if(msg.keys & KEY_ESC)
                {
                    *sync_rtx = true;
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
#endif
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
            case SETTINGS_SCOPE:
                if (ui_state.edit_mode) {
                    if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
                        _ui_scopeSettingsChange(ui_state.menu_selected, true);
                    else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
                        _ui_scopeSettingsChange(ui_state.menu_selected, false);
                    else if (msg.keys & (KEY_ENTER | KEY_ESC))
                        ui_state.edit_mode = false;
                } else if (msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
                    _ui_menuUp(settings_scope_num);
                } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
                    _ui_menuDown(settings_scope_num);
                } else if (msg.keys & KEY_ESC) {
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
#endif
            case SETTINGS_FM:
                if (ui_state.edit_mode)
                {
                    if (msg.keys & KEY_ESC)
                        ui_state.edit_mode = false;

                    switch (ui_state.menu_selected)
                    {
                        case CTCSS_Tone:
                            if (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                                _ui_stepTone(false);
                            else if (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                                _ui_stepTone(true);
                            else if (msg.keys & KEY_ENTER)
                                ui_state.edit_mode = false;
                            *sync_rtx = true;
                            break;
                        case CTCSS_Enabled:
                            if (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                            {
                                _ui_handleToneSelectScroll(true);
                            } else if (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            {
                                _ui_handleToneSelectScroll(false);
                            } else if (msg.keys & KEY_ENTER) {
                                ui_state.edit_mode = false;
                            }

                            *sync_rtx = true;
                            break;
#ifdef CONFIG_TONE_SEARCH
                        case FM_TONE_SEARCH:
                            ui_state.edit_mode = false;
                            break;
                        case FM_TONE_SEARCH_KIND:
                            _ui_editTuning(TUNE_TONE_SEARCH_KIND, msg,
                                           sync_rtx);
                            break;
                        case FM_TONE_SEARCH_TX:
                            if (msg.keys & KEY_ENTER)
                                ui_state.edit_mode = false;
                            else if (msg.keys & (KEY_UP | KEY_DOWN
                                                 | KNOB_LEFT | KNOB_RIGHT))
                                state.settings.toneSearchTx ^= 1;
                            break;
#endif
#ifdef CONFIG_TONE_TAIL
                        case FM_TONE_TAIL:
                        case FM_TONE_TAIL_TIME:
                            _ui_editToneTail(msg, sync_rtx);
                            break;
                        case FM_TONE_TAIL_DCS:
                            _ui_editTuning(TUNE_TONE_TAIL_DCS, msg, sync_rtx);
                            break;
#endif
#ifdef CONFIG_ROGER_BEEP
                        case FM_ROGER_BEEP:
                            _ui_editTuning(TUNE_ROGER_BEEP, msg, sync_rtx);
                            break;
#endif
                        case FM_SQL_HYSTERESIS:
                            _ui_editTuning(TUNE_SQL_HYSTERESIS, msg,
                                           sync_rtx);
                            break;
#ifdef CONFIG_NOISE_SQUELCH
                        case FM_SQL_MODE:
                            _ui_editTuning(TUNE_SQL_MODE, msg, sync_rtx);
                            break;
                        case FM_NOISE_SQL:
                            _ui_editTuning(TUNE_NOISE_SQL, msg, sync_rtx);
                            break;
#endif
#ifdef CONFIG_USB_SOUND
                        case FM_USB_SOUND:
                            _ui_editTuning(TUNE_USB_SOUND, msg, sync_rtx);
                            break;
                        case FM_USB_TX:
                            _ui_editTuning(TUNE_USB_TX, msg, sync_rtx);
                            break;
                        case FM_USB_VOX:
                            _ui_editTuning(TUNE_USB_VOX, msg, sync_rtx);
                            break;
                        case FM_USB_SPK:
                            _ui_editTuning(TUNE_USB_SPK, msg, sync_rtx);
                            break;
                        case FM_USB_48K:
                            _ui_editTuning(TUNE_USB_48K, msg, sync_rtx);
                            break;
#endif
#ifdef CONFIG_MIC_VOX
                        case FM_VOX_LEVEL:
                            _ui_editTuning(TUNE_VOX_LEVEL, msg, sync_rtx);
                            break;
                        case FM_VOX_HANG:
                            _ui_editTuning(TUNE_VOX_HANG, msg, sync_rtx);
                            break;
#endif
#ifdef CONFIG_FM_ADMIT
                        case FM_BUSY:
                            _ui_editTuning(TUNE_FM_ADMIT, msg, sync_rtx);
                            break;
#endif
#ifdef CONFIG_DTMF_KEYS
                        case FM_DTMF_KEYS:
                            _ui_editTuning(TUNE_DTMF_KEYS, msg, sync_rtx);
                            break;
#endif
#ifdef CONFIG_RSSI_CAL
                        case FM_SQL_AUTO:
                            ui_state.edit_mode = false;
                            break;
                        case FM_SQL_AUTO_MARGIN:
                            _ui_editTuning(TUNE_SQL_AUTO_MARGIN, msg,
                                           sync_rtx);
                            break;
                        case FM_SQL_STEP:
                            _ui_editTuning(TUNE_SQL_STEP, msg, sync_rtx);
                            break;
#endif
#ifdef CONFIG_FM_MIC_GAIN
                        case FM_MIC_GAIN:
                            _ui_editTuning(TUNE_FM_MIC_GAIN, msg, sync_rtx);
                            break;
#endif
                    }
                }
                else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_fm_num);
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_fm_num);
#ifdef CONFIG_RSSI_CAL
                else if ((msg.keys & KEY_ENTER)
                         && (ui_state.menu_selected == FM_SQL_AUTO))
                    _ui_sqlAutoStart();
#endif
#ifdef CONFIG_TONE_SEARCH
                else if ((msg.keys & KEY_ENTER)
                         && (ui_state.menu_selected == FM_TONE_SEARCH))
                    _ui_toneSearchEnter(sync_rtx);
#endif
                else if (msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if (msg.keys & KEY_ESC) {
#ifdef CONFIG_TONE_SEARCH
                    rtx_toneSearch(false);
#endif
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;

            case SETTINGS_ACCESSIBILITY:
                if(msg.keys & KEY_LEFT || (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(false);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(-1);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(false);
                            break;
                        case A_LONG_PRESS:
                            _ui_stepTuning(TUNE_LONG_PRESS, -1);
                            break;
#ifdef CONFIG_CHANNEL_TOOLS
                        case A_CHANNEL_DIGITS:
                            _ui_settingsListChange(SETTING_CHANNEL_DIGITS,
                                                   false);
                            break;
#endif
                        case A_KEY_F1:
                            _ui_cycleKeyAction(msg, false);
                            break;
                        case A_KEY_F1_LONG:
                            _ui_cycleKeyAction(msg, true);
                            break;
                        case A_VOLUME_LOCK:
                            _ui_toggleVolumeLock();
                            break;
#ifdef CONFIG_BATTERY_WARN
                        case A_BATTERY_WARN:
                            state.settings.batteryWarn ^= 1;
                            break;
#endif
#ifdef CONFIG_VOLUME_GAIN
                        case A_VOLUME_FINE:
                        case A_VOLUME_RANGE:
                        case A_VOLUME_LOW:
                            _ui_settingsListChange(
                                (ui_state.menu_selected - A_VOLUME_FINE)
                                    + SETTING_VOLUME_FINE,
                                false);
                            break;
#endif
                        default:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                    }
                }
                else if(msg.keys & KEY_RIGHT || (ui_state.edit_mode &&
                        (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(true);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(1);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(true);
                            break;
                        case A_LONG_PRESS:
                            _ui_stepTuning(TUNE_LONG_PRESS, 1);
                            break;
#ifdef CONFIG_CHANNEL_TOOLS
                        case A_CHANNEL_DIGITS:
                            _ui_settingsListChange(SETTING_CHANNEL_DIGITS,
                                                   true);
                            break;
#endif
                        case A_KEY_F1:
                            _ui_cycleKeyAction(msg, false);
                            break;
                        case A_KEY_F1_LONG:
                            _ui_cycleKeyAction(msg, true);
                            break;
                        case A_VOLUME_LOCK:
                            _ui_toggleVolumeLock();
                            break;
#ifdef CONFIG_BATTERY_WARN
                        case A_BATTERY_WARN:
                            state.settings.batteryWarn ^= 1;
                            break;
#endif
#ifdef CONFIG_VOLUME_GAIN
                        case A_VOLUME_FINE:
                        case A_VOLUME_RANGE:
                        case A_VOLUME_LOW:
                            _ui_settingsListChange(
                                (ui_state.menu_selected - A_VOLUME_FINE)
                                    + SETTING_VOLUME_FINE,
                                true);
                            break;
#endif
                        default:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_accessibility_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_accessibility_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#ifdef CONFIG_USB_MTP
            case SETTINGS_USB_FILES:
                if(msg.keys & KEY_ESC) {
                    _ui_usbFilesStop();
                    _ui_usbFilesBack();
                }
                break;
#endif
#ifdef CONFIG_USB_NET
            case SETTINGS_USB_NET:
                _ui_usbNetKey(msg);
                break;
#ifdef CONFIG_NET_SERVICES
            case SETTINGS_NET_PAGES:
                _ui_netListKey(msg, SETTING_NET_PAGE(ui_state.menu_selected),
                               NET_PAGE_NUM);
                break;
            case SETTINGS_NET_AIR:
                _ui_netAirKey(msg);
                break;
            case SETTINGS_NET_LIST:
                _ui_netListKey(msg, SETTING_COUNT, _ui_netOverviewRows());
                break;
#endif
#endif
            case SETTINGS_RESET2DEFAULTS:
                if(! ui_state.edit_mode){
                    //require a confirmation ENTER, then another
                    //edit_mode is slightly misused to allow for this
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        _ui_menuBack(MENU_SETTINGS);
                    }
                } else {
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = false;
                        state_resetSettingsAndVfo();
                        _ui_menuBack(MENU_SETTINGS);
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                        _ui_menuBack(MENU_SETTINGS);
                    }
                }
                break;
#ifdef CONFIG_BOOTLOADER_ENTRY
            // Two Enters, as for the defaults; ui_flushSettings() restarts
            case SETTINGS_BOOTLOADER:
                if (msg.keys & KEY_ESC) {
                    ui_state.edit_mode = false;
                    _ui_menuBack(MENU_SETTINGS);
                } else if ((msg.keys & KEY_ENTER) && !ui_state.edit_mode) {
                    ui_state.edit_mode = true;
                } else if (msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = false;
                    bootloaderAsked = true;
                }
                break;
#endif
        }

        if (!f1Handled && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
        {
            vp_replayLastPrompt();
        }
        else if ((priorUIScreen!=state.ui_screen) && state.settings.vpLevel > vpLow)
        {
            // When we switch to VFO or Channel screen, we need to announce it.
            // Likewise for information screens.
            // All other cases are handled as needed.
            vp_announceScreen(state.ui_screen);
        }
        // generic beep for any keydown if beep is enabled.
        // At vp levels higher than beep, keys will generate voice so no need
        // to beep or you'll get an unwanted click.
        if ((msg.keys &0xffff) && (state.settings.vpLevel == vpBeep))
            vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
        // If we exit and re-enter the same menu, we want to ensure it speaks.
        if (msg.keys & KEY_ESC)
            _ui_reset_menu_anouncement_tracking();
    }
    else if(event.type == EVENT_STATUS)
    {
#ifdef CONFIG_USB_MTP
        // The PC closed its session (when set so), or another screen (low
        // battery) took over: back to the serial port
        const bool filesShown = (state.ui_screen == SETTINGS_USB_FILES);
        const bool pcClosed = state.settings.usbFilesExit && usbFiles_closed();
        if (usbFiles_active() && (pcClosed || !filesShown)) {
            _ui_usbFilesStop();
            if (filesShown)
                _ui_usbFilesBack();
        }
#endif
#ifdef CONFIG_USB_NET
        // Another screen (low battery) took over: back to the serial port
        if (usbNet_active() && (_ui_usbNetShown() == false))
            usbNet_stop();
#endif
#if defined(CONFIG_SMS_HISTORY) || defined(CONFIG_RTTY) || defined(CONFIG_APRS)
        const rtxStatus_t status = rtx_getCurrentStatus();
#endif
#ifdef CONFIG_APRS
        if (status.aprsHeardGeneration != lastAprsHeardGeneration) {
            lastAprsHeardGeneration = status.aprsHeardGeneration;
            _ui_aprsHeard(&status.aprsHeard);
        }
#endif
#ifdef CONFIG_RTTY
        // The UI owns the RTTY SMS sequence: advance it by the SMS sent
        state.settings.rtty_sms_sequence += (uint8_t)(status.rttySmsSent
                                                      - lastRttySmsSent);
        lastRttySmsSent = status.rttySmsSent;
#endif
#ifdef CONFIG_SMS_HISTORY
        if ((status.smsRxGeneration != lastSmsGeneration) &&
            (status.smsRxText[0] != '\0')) {
            struct sms_history_entry received;
            memset(&received, 0, sizeof(received));
            received.source = status.smsRxSource;
            received.destination = status.smsRxDestination;
            received.transport = status.smsRxTransport;
            received.text_length = (uint8_t)strlen(status.smsRxText);
            strncpy(received.text, status.smsRxText,
                sizeof(received.text) - 1U);
            strncpy(received.source_call, status.smsRxSourceCall,
                sizeof(received.source_call) - 1U);
            strncpy(received.destination_call,
                status.smsRxDestinationCall,
                sizeof(received.destination_call) - 1U);
            _ui_sms_queue(&received, status.smsRxGeneration);
#ifdef CONFIG_SELCALL
            if (received.transport == SMS_TRANSPORT_WEATHER)
                _ui_warnAlert();
#endif
#ifdef CONFIG_PARROT
            gateway_received(&received, (uint32_t)getTick());
#endif
            lastSmsGeneration = status.smsRxGeneration;
        }
        _ui_msgDelivery(&status);
        _ui_smsModeBack(&status, sync_rtx);
#endif
#ifdef CONFIG_GPS
        if ((state.ui_screen == MENU_GPS) &&
            (!vp_isPlaying()) &&
            (state.settings.vpLevel > vpLow) &&
            (!txOngoing && !rtx_rxSquelchOpen()))
        {// automatically read speed and direction changes only!
            enum vpGPSInfoFlags whatChanged = GetGPSDirectionOrSpeedChanged();
            if (whatChanged != vpGPSNone)
                vp_announceGPSInfo(whatChanged);
        }
#endif //            CONFIG_GPS

#ifdef CONFIG_BAND_SCOPE
        if(state.ui_screen == BAND_SCOPE)
            _ui_scopeStatus(&ui_state, sync_rtx);
#endif
#ifdef CONFIG_FOX_HUNT
        if(state.ui_screen == FOX_HUNT)
            _ui_foxhuntStatus();
#endif

#ifdef CONFIG_PIN_LOCK
        _ui_autoLock(now, txOngoing);
#endif

        // Blackout with the screen: RX and TX leave the backlight alone
        const bool radioWakes = (state.settings.blackout < BLACKOUT_SCREEN)
                                && (txOngoing || rtx_rxSquelchOpen());
        if (radioWakes || (state.volume != last_state.volume))
        {
            _ui_exitStandby(now);
            return;
        }

        if (_ui_checkStandby(now - last_event_tick))
        {
            _ui_enterStandby();
        }
    }
}

#ifdef CONFIG_USB_MTP
/*
 * The files are written before the PC sees them, and read again after it
 * (core/usb_sync.h).
 *
 * @return true while the settings must not be saved: the files are the
 * PC's, or a change of the PC is not applied yet.
 */
static bool _ui_usbFilesSync(const channel_t *vfo)
{
    const bool sending = platform_getPttStatus() || rtx_isTransmitting();

    if (usbSync_poll(vfo, sending)
        && (state.ui_screen == SETTINGS_USB_FILES)) {
        usbFiles_start();
        usbFilesRedraw = true;
    }

    return usbFiles_active() || (usbSync_phase() != USB_SYNC_IDLE);
}
#endif

/*
 * The VFO that is stored: in memory mode state.channel holds a memory
 * channel and the VFO is in vfo_channel; with dual watch, side A's.
 */
static const channel_t *_ui_storedVfo(void)
{
    bool vfoActive;
    switch (state.ui_screen) {
        case MAIN_VFO:
        case MAIN_VFO_INPUT:
            vfoActive = true;
            break;
        case MAIN_MEM:
            vfoActive = false;
            break;
        default:
            vfoActive = ui_state.last_main_state == MAIN_VFO;
            break;
    }
    const channel_t *vfo = vfoActive ? &state.channel : &state.vfo_channel;
#ifdef CONFIG_EMCOM
    if (vfoActive && (_ui_scheduleHome() != NULL))
        vfo = _ui_scheduleHome();
#endif
#ifdef CONFIG_DUAL_WATCH
    // The stored VFO is side A's; side B's goes with the settings
    vfo = ui_dualVfoA(vfo);
#endif
    return vfo;
}

bool _ui_settingsSaved(void)
{
    return !state_settingsPending(_ui_storedVfo());
}

void ui_flushSettings(void)
{
    // One that runs ends also where nothing new is saved
    const bool saving = state_settingsSaving();

#ifdef CONFIG_SCAN
    // Not the channels passing by, nor a flash erase during the scan
    if (ui_scanRunning())
        return;
#endif

    channel_t copy;
    const channel_t *vfo = &copy;
    pthread_mutex_lock(&state_mutex);
#ifdef CONFIG_PARROT
    // Nor the channel the gateway sends on: later
    const bool away = gateway_isAway();
#else
    const bool away = false;
#endif
    if (away == false)
        copy = *_ui_storedVfo();
    pthread_mutex_unlock(&state_mutex);
    if (away)
        return;

#ifdef CONFIG_USB_MTP
    if (_ui_usbFilesSync(vfo))
        return;
#endif

    // Settings > Save Settings; not while sending, a flash erase stalls
    if (saveAsked && !saving && !platform_getPttStatus()
        && !rtx_isTransmitting()) {
        saveAsked = false;
        state_startSettingsSave(vfo);
    }
#ifdef CONFIG_BOOTLOADER_ENTRY
    // Settings kept, then the restart; it returns only if that failed
    if (bootloaderAsked && !platform_getPttStatus() && !rtx_isTransmitting()) {
        bootloaderAsked = false;
        state_saveSettingsNow(vfo);
        platform_rebootToBootloader();
    }
#endif
    state_flushSettings(vfo);
}

#ifdef CONFIG_SMS_HISTORY
void ui_flushSmsHistory(void)
{
    for (size_t i = 0; i < SMS_PENDING; i++) {
        if (pendingSms[i] == NULL)
            continue;
        struct sms_history_entry *entry = &pendingSms[i]->entry;
        bool shown = true;
        bool stored = false;
#ifdef CONFIG_MSG_CRYPT
        shown = msgCrypt_open(entry);
#endif
        if (shown)
            stored = (sms_history_default_append(entry) == 0);
        if (stored)
            _ui_msgStored(entry);
        if (shown && (pendingSms[i]->generation != 0U)
            && ((entry->flags & SMS_HISTORY_REPLAYED) == 0U))
            _ui_msgArrived(entry);
#ifdef CONFIG_MSG_CRYPT
        // The mode acknowledges it, unless it is an old copy or got lost
        if ((stored || !shown) && (pendingSms[i]->generation != 0U)
            && ((entry->flags & SMS_HISTORY_REPLAYED) == 0U))
            state.smsTaken = pendingSms[i]->generation;
#endif
        free(pendingSms[i]);
        pendingSms[i] = NULL;
    }
    _ui_msgDeliveryStore(&ui_state);
}
#endif

bool ui_updateGUI()
{
    theme_apply(themeDue(&last_state), last_state.settings.themeCustom);
#ifdef CONFIG_SCREENSHOT
    if (_ui_screenshotTask())
        return false;
#endif
#ifdef CONFIG_SMS_HISTORY
    static uint8_t previous_progress = 0;
    uint8_t progress = 0;
    const bool message_editing = (last_state.ui_screen == SMS_COMPOSE) &&
                                 ui_state.edit_sms_text;
    if (message_editing && !standby && !macro_menu &&
        (ui_state.last_keypress != 0)) {
        const long long elapsed = getTick() - ui_state.last_keypress;
        if ((elapsed >= 0) && (elapsed < input_longPressMs()))
            progress = 1 + (input_longPressMs() - elapsed) * 14 /
                           input_longPressMs();
    }
    if (!standby && (progress != previous_progress))
        redraw_needed = true;
    previous_progress = progress;
#endif
#ifdef CONFIG_SSTV_RX
    bool sstvDrawn;
    if (_ui_drawSstvPicture(&ui_state, &sstvDrawn))
    {
        redraw_needed = false;
        return sstvDrawn;
    }
#endif
#ifdef CONFIG_USB_SOUND
    static bool usbNotice = false;
    if (usbNotice != usbSound_blocked()) {
        usbNotice = !usbNotice;
        redraw_needed = redraw_needed || !standby;
    }
#endif
#ifdef CONFIG_TX_IN_MENUS
    const bool txMark = _ui_txBehindMenu();
    if (txMark != txMarked) {
        txMarked = txMark;
        redraw_needed = redraw_needed || !standby;
    }
#endif
#ifdef CONFIG_TX_LOCK
    const bool refused = (last_state.settings.txLock != 0)
                      && platform_getPttStatus();
    if (refused != txRefused) {
        txRefused = refused;
        redraw_needed = redraw_needed || !standby;
    }
#endif
    if(redraw_needed == false)
        return false;

    if(!layout_ready)
    {
        _ui_calculateLayout(&layout);
        layout_ready = true;
    }
    // Draw current GUI page, or the lock or help page over it
#ifdef CONFIG_PIN_LOCK
    if (ui_state.pin_locked)
        _ui_drawPinLock(&ui_state);
    else
#endif
    if (_ui_helpOpen())
        _ui_drawHelp();
    else switch(last_state.ui_screen)
    {
        // VFO main screen
        case MAIN_VFO:
            _ui_drawMainVFO(&ui_state);
            break;
        // VFO frequency input screen
        case MAIN_VFO_INPUT:
            _ui_drawMainVFOInput(&ui_state);
            break;
        // MEM main screen
        case MAIN_MEM:
            _ui_drawMainMEM(&ui_state);
            break;
        // Top menu screen
        case MENU_TOP:
            _ui_drawMenuTop(&ui_state);
            break;
        // Zone menu screen
        case MENU_BANK:
            _ui_drawMenuBank(&ui_state);
            break;
        // Channel menu screen
        case MENU_CHANNEL:
            _ui_drawMenuChannel(&ui_state);
            break;
#ifdef CONFIG_CPS_EDIT
        case CPS_EDIT:
            _ui_drawCpsEdit(&ui_state);
            break;
#endif
#ifdef CONFIG_CHANNEL_TOOLS
        case CPS_FIND:
            _ui_drawFind();
            break;
#endif
        // Contacts menu screen
        case MENU_CONTACTS:
            _ui_drawMenuContacts(&ui_state);
            break;
#ifdef CONFIG_SMS_HISTORY
        case SMS_MENU:
            _ui_drawSmsMenu(&ui_state);
            break;
        case SMS_COMPOSE:
            _ui_drawSmsCompose(&ui_state);
            break;
        case SMS_TRANSPORT:
            _ui_drawSmsTransport(&ui_state);
            break;
        case SMS_INBOX:
            _ui_drawSmsInbox(&ui_state);
            break;
        case SMS_READ:
            _ui_drawSmsRead(&ui_state);
            break;
        case MSG_CONTACTS:
        case MSG_CONTACT_EDIT:
        case MSG_ACTIONS:
        case MSG_PICK:
        case MSG_QUICK:
        case MSG_PICTURES:
        case MSG_CONFIRM:
            _ui_msgDraw(&ui_state);
            break;
#ifdef CONFIG_SSTV_SAVE
        case SSTV_PICTURES:
            _ui_drawSstvPictures(&ui_state);
            break;
        case SSTV_PICTURE:
            _ui_drawSstvSaved(&ui_state);
            break;
#endif
#endif
#ifdef CONFIG_GPS
        // GPS menu screen
        case MENU_GPS:
            _ui_drawMenuGPS(&ui_state);
            break;
#ifdef CONFIG_WAYPOINTS
        case GPS_WAYPOINTS:
            _ui_drawWaypoints(&ui_state);
            break;
        case GPS_REPEATERS:
            _ui_drawRepeaters(&ui_state);
            break;
#endif
#ifdef CONFIG_GPS_TRIP
        case GPS_TRIP:
            _ui_drawTrip(&ui_state);
            break;
#endif
#ifdef CONFIG_GPS_SKY
        case GPS_SKY:
            _ui_drawSky();
            break;
#endif
#endif
        // Settings menu screen
        case MENU_SETTINGS:
            _ui_drawMenuSettings(&ui_state);
            break;
        // Flash backup and restore screen
        case MENU_BACKUP_RESTORE:
            _ui_drawMenuBackupRestore(&ui_state);
            break;
        // Flash backup screen
        case MENU_BACKUP:
            _ui_drawMenuBackup(&ui_state);
            break;
        // Flash restore screen
        case MENU_RESTORE:
            _ui_drawMenuRestore(&ui_state);
            break;
        // Info menu screen
        case MENU_INFO:
            _ui_drawMenuInfo(&ui_state);
            break;
        // About menu screen
        case MENU_ABOUT:
            _ui_drawMenuAbout(&ui_state);
            break;
#ifdef CONFIG_RTC
        // Time&Date settings screen
        case SETTINGS_TIMEDATE:
            _ui_drawSettingsTimeDate();
            break;
        // Time&Date settings screen, edit mode
        case SETTINGS_TIMEDATE_SET:
            _ui_drawSettingsTimeDateSet(&ui_state);
            break;
#endif
        // Display settings screen
        case SETTINGS_DISPLAY:
            _ui_drawSettingsDisplay(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS settings screen
        case SETTINGS_GPS:
            _ui_drawSettingsGPS(&ui_state);
            break;
#endif
#ifdef CONFIG_RTTY
        case SETTINGS_RTTY:
            _ui_drawSettingsRTTY(&ui_state);
            break;
#endif
#ifdef CONFIG_POCSAG
        case SETTINGS_POCSAG:
            _ui_drawSettingsPOCSAG(&ui_state);
            break;
#ifdef CONFIG_DATA_RX
        case SETTINGS_POCSAG_LOG:
            _ui_drawPOCSAGLog(&ui_state);
            break;
#endif
#endif
#ifdef CONFIG_OOK
        case SETTINGS_OOK:
        case SETTINGS_OOK_PROFILE:
            _ui_drawSettingsOOK(&ui_state);
            break;
#endif
#ifdef CONFIG_CW
        case SETTINGS_CW:
            _ui_drawSettingsCW(&ui_state);
            break;
#endif
#ifdef CONFIG_M17
        // M17 settings screen
        case SETTINGS_M17:
            _ui_drawSettingsM17(&ui_state);
            break;
#endif
#ifdef CONFIG_DMR
        case SETTINGS_DMR:
            _ui_drawSettingsDMR(&ui_state);
            break;
        case SETTINGS_DMR_EXTRAS:
            _ui_drawSettingsList(&ui_state, "DMR Extras", ui_dmrExtrasSettings,
                                 ui_dmrExtrasSettingsNum);
            break;
#endif
#ifdef CONFIG_YSF
        case SETTINGS_YSF:
            _ui_drawSettingsList(&ui_state, "System Fusion", ui_ysfSettings,
                                 ui_ysfSettingsNum);
            break;
#endif
#ifdef CONFIG_NXDN
        case SETTINGS_NXDN:
            _ui_drawSettingsList(&ui_state, "NXDN", ui_nxdnSettings,
                                 ui_nxdnSettingsNum);
            break;
#endif
#ifdef CONFIG_DSTAR
        case SETTINGS_DSTAR:
            _ui_drawSettingsList(&ui_state, "D-STAR", ui_dstarSettings,
                                 ui_dstarSettingsNum);
            break;
#endif
#ifdef CONFIG_RX_ALL
        case SETTINGS_RX_ALL:
            _ui_drawSettingsList(&ui_state, "All modes", ui_rxAllSettings,
                                 ui_rxAllSettingsNum);
            break;
#endif
#ifdef CONFIG_SELCALL
        case SETTINGS_SELCALL:
            _ui_drawSettingsList(&ui_state, "Selcall", ui_selcallSettings,
                                 ui_selcallSettingsNum);
            break;
#endif
#ifdef CONFIG_PIN_LOCK
        case SETTINGS_SECURITY:
            _ui_drawSettingsList(&ui_state, "Security", ui_securitySettings,
                                 ui_securitySettingsNum);
            break;
#endif
        // FM settings screen
        case SETTINGS_FM:
            _ui_drawSettingsFM(&ui_state);
            break;
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
        case SETTINGS_SCOPE:
            _ui_drawSettingsScope(&ui_state);
            break;
#endif
        case SETTINGS_ACCESSIBILITY:
            _ui_drawSettingsAccessibility(&ui_state);
            break;
        // Screen to support resetting Settings and VFO to defaults
        case SETTINGS_RESET2DEFAULTS:
            _ui_drawSettingsReset2Defaults(&ui_state);
            break;
#ifdef CONFIG_BOOTLOADER_ENTRY
        case SETTINGS_BOOTLOADER:
            _ui_drawSettingsBootloader(&ui_state);
            break;
#endif
#ifdef CONFIG_USB_MTP
        // Files shown to the PC
        case SETTINGS_USB_FILES:
            _ui_drawSettingsUsbFiles();
            break;
#endif
#ifdef CONFIG_USB_NET
        case SETTINGS_USB_NET:
            _ui_drawUsbNet(&ui_state);
            break;
#ifdef CONFIG_NET_SERVICES
        case SETTINGS_NET_PAGES:
            _ui_drawNetPages(&ui_state);
            break;
        case SETTINGS_NET_AIR:
            _ui_drawNetAir(&ui_state);
            break;
        case SETTINGS_NET_LIST:
            gfx_clearScreen();
            _ui_drawNetOverview(ui_state.menu_selected);
            break;
#endif
#endif
        // Screen to set frequency offset and step
        case SETTINGS_RADIO:
            _ui_drawSettingsRadio(&ui_state);
            break;
#ifdef CONFIG_BAND_SCOPE
        case BAND_SCOPE:
            _ui_drawScope(&ui_state);
            break;
#endif
#ifdef CONFIG_FOX_HUNT
        case FOX_HUNT:
            _ui_drawFoxhunt();
            break;
#endif
#ifdef CONFIG_EVENT_LOG
        case LAST_HEARD:
            _ui_drawLastHeard(&ui_state);
            break;
#endif
#ifdef CONFIG_APRS
        case APRS_STATIONS:
            _ui_drawAprsStations(&ui_state);
            break;
        case APRS_STATION:
            _ui_drawAprsStation();
            break;
        case SETTINGS_APRS:
            _ui_drawAprsSettings(&ui_state);
            break;
#ifdef CONFIG_APRS_AUTO
        case SETTINGS_APRS_BEACON:
            _ui_drawAprsBeacon(&ui_state);
            break;
#endif
#endif
#ifdef CONFIG_M17_DEST
        case M17_DEST:
            _ui_drawM17Dest(&ui_state);
            break;
#endif
#ifdef CONFIG_M17_BERT
        case M17_BERT:
            _ui_drawM17Bert();
            break;
#endif
#ifdef CONFIG_FILE_BROWSER
        case FILE_BROWSER:
            _ui_drawFiles(&ui_state);
            break;
#endif
#ifdef CONFIG_FILE_TRANSFER
        case XFER_PROGRESS:
            _ui_drawXfer();
            break;
#endif
#ifdef CONFIG_GAMES
        case GAMES:
            _ui_drawGames();
            break;
#endif
#ifdef CONFIG_TOOLS
        case TOOLS:
            _ui_drawTools();
            break;
#endif
#ifdef CONFIG_VOICE_RECORDER
        case RECORDER:
            _ui_drawRecorder();
            break;
        case SETTINGS_RECORDER:
            _ui_drawSettingsList(&ui_state, "Recorder", ui_recorderSettings,
                                 ui_recorderSettingsNum);
            break;
#endif
        // Low battery screen
        case LOW_BAT:
            _ui_drawLowBatteryScreen();
            break;
    }

    // If MACRO menu is active draw it
    if(macro_menu)
    {
        _ui_drawDarkOverlay();
        _ui_drawMacroMenu(&ui_state);
    }
#ifdef CONFIG_SCREENSHOT
    // Rendered once this returns: the next call saves it
    else if (screenshotState == SHOT_ASKED)
    {
        screenshotState = SHOT_DRAWN;
    }
#endif
#ifdef CONFIG_SCRIPT
#ifdef CONFIG_PIN_LOCK
    if (!ui_state.pin_locked)
#endif
        _ui_drawScriptsNotice();
#endif
#ifdef CONFIG_SMS_HISTORY
    if (!_ui_pinLocked())
        _ui_drawMsgNotice();
#endif
#ifdef CONFIG_USB_MTP
#ifdef CONFIG_PIN_LOCK
    if (!ui_state.pin_locked)
#endif
        _ui_drawUsbSyncNotice();
#endif
#ifdef CONFIG_SHORTCUTS
#ifdef CONFIG_PIN_LOCK
    if (!ui_state.pin_locked)
#endif
        _ui_drawShortcutNotice();
#endif
#ifdef CONFIG_ZONE_PLACES
#ifdef CONFIG_PIN_LOCK
    if (!ui_state.pin_locked)
#endif
        _ui_drawZonePlaceNotice();
#endif
#ifdef CONFIG_EMCOM
#ifdef CONFIG_PIN_LOCK
    if (!ui_state.pin_locked)
#endif
        _ui_drawScheduleNotice();
#endif
#ifdef CONFIG_TX_LOCK
    if (txRefused)
        _ui_drawNoticeBox("Receive only is on: Settings > Security");
#endif
#ifdef CONFIG_IDLE_OFF
    if (last_state.idleEnds)
        _ui_drawNoticeBox("Off in a minute: press a key");
#endif
#ifdef CONFIG_LONE_WORKER
    _ui_drawLone();
#endif
#ifdef CONFIG_TX_IN_MENUS
    if (txMarked)
        _ui_drawTxMark();
#endif

    redraw_needed = false;
    return true;
}

bool ui_pushEvent(const uint8_t type, const uint32_t data)
{
    uint8_t newHead = (evQueue_wrPos + 1) % MAX_NUM_EVENTS;

    // Queue is full
    if(newHead == evQueue_rdPos) return false;

    // Preserve atomicity when writing the new element into the queue.
    event_t event;
    event.type    = type;
    event.payload = data;

    evQueue[evQueue_wrPos] = event;
    evQueue_wrPos = newHead;

    return true;
}

void ui_terminate()
{
#ifdef CONFIG_SCREENSHOT
    // Its thread reads the framebuffer, which goes next
    fileJob_join(&screenshotJob);
#endif
#ifdef CONFIG_SCAN
    // The channel it began on is the one saved
    pthread_mutex_lock(&state_mutex);
    ui_scanEnd();
    pthread_mutex_unlock(&state_mutex);
#endif
#ifdef CONFIG_EMCOM
    // The channel in use is stored next
    pthread_mutex_lock(&state_mutex);
    ui_scheduleEnd();
    pthread_mutex_unlock(&state_mutex);
#endif
}
