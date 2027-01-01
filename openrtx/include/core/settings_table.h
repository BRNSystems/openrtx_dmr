/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_TABLE_H
#define SETTINGS_TABLE_H

#include "core/settings.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Every field of settings_t by a stable id, with its name, type and range
 * (docs/specs/config-files.md, MDUV380_HOSTLINK.md). The ids are append-only: a new setting
 * takes the next id before SETTING_COUNT, no id is ever moved or reused.
 * Values are in the unit settings_t stores them in. The functions work on
 * the settings_t given, without locking.
 */

/**
 * Kinds of value.
 */
enum settingType {
    SETTING_INT = 0,    ///< Signed number.
    SETTING_UINT = 1,   ///< Unsigned number, up to 32 bits.
    SETTING_STRING = 2, ///< Printable ASCII, NUL terminated in its field.
    SETTING_BYTES = 3,  ///< Raw array of a fixed size.
};

/**
 * Flags of a setting.
 */
enum settingFlag {
    SETTING_READ_ONLY = 0x01, ///< Set by another command.
    SETTING_BOOT = 0x02,      ///< Used at start-up only.
    SETTING_DIGITS = 0x04,    ///< A string of decimal digits only.
    SETTING_SECRET = 0x08,    ///< Shown as asterisks on the radio.
};

/**
 * Sections of the settings file (core/config_file.h), in the order they
 * are written.
 */
enum settingSection {
    SECTION_UI = 0,  ///< Display, keys, voice prompts.
    SECTION_RADIO,   ///< Squelch, TX power, shift, identity.
    SECTION_FM,      ///< FM microphone and tone tail.
    SECTION_DMR,     ///< DMR.
    SECTION_M17,     ///< M17.
    SECTION_YSF,     ///< System Fusion.
    SECTION_MODEM,   ///< The HR_C6000 modem path, debug.
    SECTION_SCAN,    ///< Channel scan.
    SECTION_DUAL,    ///< Dual watch.
    SECTION_GPS,     ///< GPS and time zone.
    SECTION_RTTY,    ///< RTTY and RTTY SMS.
    SECTION_POCSAG,  ///< POCSAG.
    SECTION_CW,      ///< CW.
    SECTION_APRS,    ///< APRS.
    SECTION_OOK,     ///< OOK remotes.
    SECTION_SSTV,    ///< SSTV.
    SECTION_SCOPE,   ///< Band scope.
    SECTION_FOX,     ///< Fox hunt.
    SECTION_LOG,     ///< Logs.
    SECTION_STORAGE, ///< USB and files.
    SECTION_RECORDER, ///< Voice recorder.
    SECTION_NXDN,    ///< NXDN.
    SECTION_DSTAR,   ///< D-STAR.
    SECTION_COUNT,   ///< Number of sections.
};

/**
 * Description of a setting. For SETTING_UINT, min and max hold the
 * unsigned values; for strings and bytes, max is the field size.
 */
struct settingInfo {
    const char *name; ///< Lower case, words joined by '_'.
    int32_t min;      ///< Lowest value.
    int32_t max;      ///< Highest value, or the field size.
    uint16_t step;    ///< Values are min plus a multiple of step.
    uint8_t type;     ///< enum settingType.
    uint8_t flags;    ///< enum settingFlag.
};

/**
 * Setting ids. Append only, before SETTING_COUNT.
 */
enum settingId {
    SETTING_BRIGHTNESS = 0,
    SETTING_CONTRAST,
    SETTING_SQL_LEVEL,
    SETTING_VOX_LEVEL,
    SETTING_UTC_TIMEZONE,
    SETTING_GPS_ENABLED,
    SETTING_CALLSIGN,
    SETTING_DISPLAY_TIMER,
    SETTING_M17_CAN,
    SETTING_VP_LEVEL,
    SETTING_VP_PHONETIC,
    SETTING_MACRO_LATCH,
    SETTING_M17_CAN_RX,
    SETTING_M17_DEST,
    SETTING_BATTERY_ICON,
    SETTING_GPS_SET_TIME,
    SETTING_M17_META_TEXT,
    SETTING_DMR_ID,
    SETTING_DMR_TG_FILTER,
    SETTING_DMR_CC_ANY,
    SETTING_RTTY_TEXT,
    SETTING_POCSAG_RIC,
    SETTING_POCSAG_BAUD,
    SETTING_POCSAG_TEXT,
    SETTING_OOK1_NAME, ///< First of four profiles, eight fields each.
    SETTING_OOK1_CODE,
    SETTING_OOK1_PULSE_US,
    SETTING_OOK1_REPEATS,
    SETTING_OOK1_PROTOCOL,
    SETTING_OOK1_ARGUMENT,
    SETTING_OOK1_EXTRA,
    SETTING_OOK1_CONFIGURED,
    SETTING_OOK2_NAME,
    SETTING_OOK2_CODE,
    SETTING_OOK2_PULSE_US,
    SETTING_OOK2_REPEATS,
    SETTING_OOK2_PROTOCOL,
    SETTING_OOK2_ARGUMENT,
    SETTING_OOK2_EXTRA,
    SETTING_OOK2_CONFIGURED,
    SETTING_OOK3_NAME,
    SETTING_OOK3_CODE,
    SETTING_OOK3_PULSE_US,
    SETTING_OOK3_REPEATS,
    SETTING_OOK3_PROTOCOL,
    SETTING_OOK3_ARGUMENT,
    SETTING_OOK3_EXTRA,
    SETTING_OOK3_CONFIGURED,
    SETTING_OOK4_NAME,
    SETTING_OOK4_CODE,
    SETTING_OOK4_PULSE_US,
    SETTING_OOK4_REPEATS,
    SETTING_OOK4_PROTOCOL,
    SETTING_OOK4_ARGUMENT,
    SETTING_OOK4_EXTRA,
    SETTING_OOK4_CONFIGURED,
    SETTING_OOK_PROFILE,
    SETTING_RTTY_SMS,
    SETTING_RTTY_SMS_SOURCE,
    SETTING_RTTY_SMS_DESTINATION,
    SETTING_RTTY_SMS_SEQUENCE,
    SETTING_CW_TEXT,
    SETTING_CW_WPM,
    SETTING_POCSAG_OWN_RIC,
    SETTING_CW_KEYING,
    SETTING_APRS_TO,
    SETTING_APRS_TEXT,
    SETTING_TX_POWER_LEVEL,
    SETTING_TX_POWER_CUSTOM,
    SETTING_PULSE_PA_HOLD,
    SETTING_PULSE_PA_LEAD_MS,
    SETTING_SQL_DBM,
    SETTING_RSSI_OFFSET_VHF,
    SETTING_RSSI_OFFSET_UHF,
    SETTING_TONE_TAIL,
    SETTING_TONE_TAIL_MS,
    SETTING_SSTV_SPEAKER,
    SETTING_SCOPE_STEP,
    SETTING_SCOPE_BINS,
    SETTING_SCOPE_WATERFALL,
    SETTING_FOX_BEEP,
    SETTING_FOX_PITCH,
    SETTING_SCOPE_WRAP,
    SETTING_SCOPE_SETTLE,
    SETTING_SCOPE_KEEP_FIRST,
    SETTING_SCOPE_DECAY,
    SETTING_SCOPE_RANGE,
    SETTING_FOX_VOLUME,
    SETTING_FOX_TOP,
    SETTING_FOX_PERIOD,
    SETTING_M17_DEVIATION_HZ,
    SETTING_YSF_DEVIATION_HZ,
    SETTING_DMR_DEVIATION_HZ,
    SETTING_CHIP_PATH,
    SETTING_CHIP_RX_INV_VHF,
    SETTING_CHIP_RX_INV_UHF,
    SETTING_CHIP_TX_INVERT,
    SETTING_CHIP_RX_GAIN,
    SETTING_CHIP_IDLE,
    SETTING_CHIP_DIBITS,
    SETTING_CHIP_TIMEOUT,
    SETTING_SCAN_RESUME,
    SETTING_SCAN_PTT,
    SETTING_SCAN_PRIORITY_ON_STOP,
    SETTING_SCAN_HANG,
    SETTING_SCAN_DWELL,
    SETTING_SCAN_LOWER,
    SETTING_SCAN_UPPER,
    SETTING_SCAN_PRIORITY,
    SETTING_SCAN_PRIORITY_TIME,
    SETTING_SCAN_SKIP,
    SETTING_SCAN_GUARD,
    SETTING_SCAN_LISTEN_FM, ///< One per enum scanListenKind.
    SETTING_SCAN_LISTEN_TONE,
    SETTING_SCAN_LISTEN_DMR,
    SETTING_SCAN_LISTEN_M17,
    SETTING_SCAN_LISTEN_YSF,
    SETTING_DUAL_WATCH,
    SETTING_DUAL_MODE,
    SETTING_DUAL_QUIET,
    SETTING_DUAL_INTERVAL,
    SETTING_DUAL_VFO_B,
    SETTING_DUAL_HANG,
    SETTING_DUAL_GUARD,
    SETTING_DUAL_ALERT,
    SETTING_DUAL_PTT,
    SETTING_LOG_FLUSH_RX,
    SETTING_LOG_PERIOD,
    SETTING_LOG_LEVEL,
    SETTING_LOG_RING,
    SETTING_FM_MIC_GAIN,
    SETTING_DMR_MIC_GAIN,
    SETTING_DMR_TX_SHIFT,
    SETTING_POCSAG_TX_SHIFT,
    SETTING_YSF_PREAMBLE,
    SETTING_SQL_HYSTERESIS,
    SETTING_TONE_TAIL_DCS,
    SETTING_SMETER_SCALE,
    SETTING_LONG_PRESS,
    SETTING_USB_FILES_EXIT,
    SETTING_BANDPLAN_REGION,
    SETTING_SHIFT_AUTO,
    SETTING_EVENT_LOG,
    SETTING_TX_STATUS,
    SETTING_TX_TIMER,
    SETTING_M17_CMD_SEND,
    SETTING_M17_CMD_LENGTH,
    SETTING_M17_BUSY_WAIT,
    SETTING_SSTV_SAVE,
    SETTING_SSTV_KEEP,
    SETTING_SCREENSHOT_KEY,
    SETTING_CSV_MERGE,
    SETTING_MENU_MEMORY,
    SETTING_TEXT_SCROLL,
    SETTING_SQL_STEP,
    SETTING_SQL_AUTO_MARGIN,
    SETTING_REC_AUTO,
    SETTING_REC_FM,
    SETTING_REC_M17,
    SETTING_REC_DMR,
    SETTING_REC_MANUAL_DIR,
    SETTING_REC_FM_FORMAT,
    SETTING_REC_MEMO_FORMAT,
    SETTING_REC_FM_TX,
    SETTING_REC_RX_STOPS_PLAY,
    SETTING_REC_COMMIT,
    SETTING_REC_HANG,
    SETTING_REC_MIN_FREE,
    SETTING_TX_LOW_TRIM,
    SETTING_KEY_F1,
    SETTING_KEY_F1_LONG,
    SETTING_GPS_FORMAT,
    SETTING_GPS_TRIP_TO,
    SETTING_BATTERY_TRIM,
    SETTING_SCOPE_PEAKS_OFF,
    SETTING_USB_SOUND,
    SETTING_TOT_ALERT,
    SETTING_TX_TIMER_END,
    SETTING_PTT_TOGGLE,
    SETTING_TONE_SEARCH_TX,
    SETTING_APRS_DIGI,
    SETTING_SQL_MODE,
    SETTING_NOISE_SQL,
    SETTING_GPX_LOG,
    SETTING_USB_SOUND_TX,
    SETTING_THEME,
    SETTING_THEME_BACKGROUND, ///< First of the custom colours, by role.
    SETTING_THEME_TEXT,
    SETTING_THEME_DIM,
    SETTING_THEME_ACCENT,
    SETTING_THEME_HIGHLIGHT,
    SETTING_THEME_WARNING,
    SETTING_THEME_BAR,
    SETTING_THEME_GOOD,
    SETTING_THEME_GRID,
    SETTING_POCSAG_RIC_FILTER,
    SETTING_KISS_TX,
    SETTING_DMR_ALIAS_TX,
    SETTING_DMR_RADIO_CHECK_REPLY,
    SETTING_DMR_CALL_ALERT_ACK,
    SETTING_DMR_EMERGENCY,
    SETTING_DMR_CC_FINDER,
    SETTING_MESH_RELAY,
    SETTING_MESH_ACK,
    SETTING_MESH_TTL,
    SETTING_AUDIO_RATE,
    SETTING_FILE_RX,
    SETTING_PTT_TEXT,
    SETTING_SSTV_TX_MODE,
    SETTING_REC_WAV_FORMAT,
    SETTING_USB_SOUND_SPK,
    SETTING_USB_SOUND_48K,
    SETTING_POCSAG_SAVE,
    SETTING_VOLUME_LOCK,
    SETTING_ROGER_BEEP,
    SETTING_SELCALL_STD,
    SETTING_SELCALL_WHEN,
    SETTING_SELCALL_ID,
    SETTING_TONE_SEARCH_KIND,
    SETTING_PIN,
    SETTING_BLACKOUT,
    SETTING_USB_VOX_HANG,
    SETTING_SCAN_DELETE,
    SETTING_SCOPE_CAPTURE,
    SETTING_SCAN_LIST_OFF,
    SETTING_GPS_SURVEY,
    SETTING_DMR_DATA_ACK,
    SETTING_USB_NET_TX,
    SETTING_DMR_UDP_COMPRESS,
    SETTING_SELCALL_RX,
    SETTING_FM_DATA_ID,
    SETTING_MDC_TX,
    SETTING_MDC_ID,
    SETTING_MDC_DELAY,
    SETTING_KISS_SERIAL,
    SETTING_HOME_SCREEN,
    SETTING_BOOT_SCREEN,
    SETTING_GAMES_RADIO,
    SETTING_DMR_PING_REPLY,
    SETTING_M17_SPEED,
    SETTING_M17_PREAMBLE,
    SETTING_SHARE_SPARE,
    SETTING_AUTO_LOCK,
    SETTING_LOCK_PTT,
    SETTING_VOX_HANG,
    SETTING_DMR_REPLY,
    SETTING_DMR_ADMIT,
    SETTING_DMR_TONES,
    SETTING_FM_ADMIT,
    SETTING_BATTERY_WARN,
    SETTING_STANDBY,
    SETTING_STANDBY_TIME,
    SETTING_STANDBY_TX,
    SETTING_SCRIPT_TX,
    SETTING_SCRIPT_BOOT,
    SETTING_SCRIPT_TX_TIME,
    SETTING_SCRIPT_TX_SHARE,
    SETTING_SCRIPT_TX_LOW,
    SETTING_SCRIPT_TX_HIGH,
    SETTING_RX_SAVE,
    SETTING_RX_SAVE_SLEEP,
    SETTING_NET_SERVICES,
    SETTING_NET_CHANGE,
    SETTING_NET_PASSWORD,
    SETTING_NET_PAGE_FIRST, ///< In the order of enum netPage.
    SETTING_NET_PAGE_LAST = SETTING_NET_PAGE_FIRST + NET_PAGE_FILES,
    SETTING_NET_AIR,
    SETTING_NET_AIR_CHANGE,
    SETTING_NET_AIR_HOSTLINK,
    SETTING_NET_AIR_ERRORS,
    SETTING_NET_AIR_KNOWN,
    SETTING_NET_AIR_TIME,
    SETTING_NET_AIR_SHARE,
    SETTING_NET_ADDRESS,
    SETTING_NET_IP,
    SETTING_APRS_FEC,
    SETTING_SAME_RX,
    SETTING_SAT_DOPPLER,
    SETTING_SAT_MIN_ELEVATION,
    SETTING_RADAR_COURSE_UP,
    SETTING_GPS_FIXED,
    SETTING_GPS_FIXED_LAT,
    SETTING_GPS_FIXED_LON,
    SETTING_REC_MISSED,
    SETTING_CW_TRAIN_SPEED,
    SETTING_CW_TRAIN_LESSON,
    SETTING_DMR_PREAMBLE,
    SETTING_DTMF_KEYS,
    SETTING_FREQ_TRIM,
    SETTING_STANDBY_START,
    SETTING_STANDBY_PIN,
    SETTING_APRS_BEACON,
    SETTING_APRS_MOVE,
    SETTING_APRS_ACK,
    SETTING_APRS_PATH,
    SETTING_MSG_REPEAT,
    SETTING_DMR_ROAM,
    SETTING_DMR_ROAM_WAKE,
    SETTING_DMR_POSITION_TX,
    SETTING_DMR_VOICE_LEVEL,
    SETTING_YSF_DGID_TX,
    SETTING_YSF_DGID_RX,
    SETTING_OOK_RX,
    SETTING_OOK_RX_LEVEL,
    SETTING_CONVERTER_ON,
    SETTING_CONVERTER_OFFSET,
    SETTING_CONVERTER_TX,
    SETTING_RX_BASS,
    SETTING_RX_MID,
    SETTING_RX_TREBLE,
    SETTING_RX_NOTCH,
    SETTING_RX_NOTCH_HZ,
    SETTING_PARROT,
    SETTING_PARROT_PAUSE,
    SETTING_PARROT_ID,
    SETTING_RELAY_TIME,
    SETTING_RELAY_SHARE,
    SETTING_GATEWAY,
    SETTING_GATEWAY_CHANNEL,
    SETTING_REMOTE_STATUS,
    SETTING_MSG_ENCRYPT,
    SETTING_NET_DNS,
    SETTING_NET_WAY,
    SETTING_NET_SHELL,
    SETTING_NET_CHAT,
    SETTING_SCHEDULE_ALERT,
    SETTING_SCHEDULE_TUNE,
    SETTING_NET_AIR_USB,
    SETTING_NET_AIR_ID,
    SETTING_TX_IN_MENUS,
    SETTING_TX_OWN,
    SETTING_DTMF_RX,
    SETTING_CODE_SQL,
    SETTING_CODE_SQL_HOLD,
    SETTING_CODE_SQL_BEEP,
    SETTING_DTMF_CODE,
    SETTING_APRS_SMART,
    SETTING_APRS_SLOW,
    SETTING_APRS_FAST,
    SETTING_APRS_DECAY,
    SETTING_APRS_SYMBOL,
    SETTING_APRS_COMMENT,
    SETTING_APRS_DATA,
    SETTING_APRS_SSID,
    SETTING_APRS_FREQUENCY,
    SETTING_APRS_POWER,
    SETTING_APRS_WIDE,
    SETTING_CHANNEL_DIGITS,
    SETTING_NET_MORE_FIRST, ///< The rest of enum netPage, from NET_PAGE_APRS.
    SETTING_NET_MORE_LAST =
        SETTING_NET_MORE_FIRST + NET_PAGE_NUM - NET_PAGE_APRS - 1,
    SETTING_NET_WRITE,
    SETTING_NET_AIR_WRITE,
    SETTING_GPS_FIXED_SEND,
    SETTING_NXDN_RATE,
    SETTING_NXDN_RX_RAN,
    SETTING_NXDN_TX_RAN,
    SETTING_NXDN_ID,
    SETTING_NXDN_DEST,
    SETTING_NXDN_PRIVATE,
    SETTING_DSTAR_TX,
    SETTING_DSTAR_SUFFIX,
    SETTING_DSTAR_UR,
    SETTING_DSTAR_RPT1,
    SETTING_DSTAR_RPT2,
    SETTING_DSTAR_TEXT,
    SETTING_MARINE_RX,
    SETTING_PAGER_RX,
    SETTING_OVER_REPORT,
    SETTING_ROLL_QUIET,
    SETTING_DUAL_LIST,
    SETTING_DUAL_ROUND,
    SETTING_SHORTCUTS,
    SETTING_ZONE_AUTO,
    SETTING_BATTERY_LOG,
    SETTING_NIGHT_MODE,
    SETTING_NIGHT_THEME,
    SETTING_NIGHT_FROM,
    SETTING_NIGHT_TO,
    SETTING_SAFE_START,
    SETTING_SAFE_START_TIME,
    SETTING_SAFE_START_VOLUME,
    SETTING_IDLE_OFF,
    SETTING_IDLE_OFF_RX,
    SETTING_FOX_HISTORY,
    SETTING_FOX_LOG,
    SETTING_BOOT_TIME,
    SETTING_QR_CONTENT,
    SETTING_SPECTRUM_PEAKS,
    SETTING_MIC_COMP,
    SETTING_LONE_TIME,
    SETTING_LONE_ANSWER,
    SETTING_LONE_ALARM,
    SETTING_SAME_PLACES,
    SETTING_SAME_SOUND,
    SETTING_NET_READ_PASSWORD,
    SETTING_MSG_NOTICE,
    SETTING_MSG_SOUND,
    SETTING_RX_ALL,
    SETTING_RX_ALL_HOLD,
    SETTING_RX_ALL_FM,
    SETTING_HOTSPOT_TX,
    SETTING_TX_LOCK,
    SETTING_AUTO_TX_MINUTE,
    SETTING_AUTO_TX_HOUR,
    SETTING_POCSAG_COPIES,
    SETTING_APRS_4800,
    SETTING_SAT_PICTURE,
    SETTING_FOX_EAR,
    SETTING_NET_EDIT,
    SETTING_VOLUME_FINE,
    SETTING_VOLUME_RANGE,
    SETTING_VOLUME_LOW,
    SETTING_MSG_MODES,
    SETTING_MSG_ROWS,
    SETTING_FILE_RETRY,
    SETTING_REC_YSF,
    SETTING_COUNT, ///< Number of settings, not a setting.
};

/**
 * Setting of one enum netPage.
 */
#define SETTING_NET_PAGE(page)                             \
    (((page) < NET_PAGE_APRS) ?                            \
         (SETTING_NET_PAGE_FIRST + (page)) :               \
         (SETTING_NET_MORE_FIRST + (page) - NET_PAGE_APRS))

/**
 * Description of a setting.
 *
 * @param id: setting id.
 * @return the description, NULL for an id at or past SETTING_COUNT.
 */
const struct settingInfo *settings_info(const uint16_t id);

/**
 * @param id: setting id, below SETTING_COUNT.
 * @return its enum settingSection, from the start of its name.
 */
uint8_t settings_section(const uint16_t id);

/**
 * @param section: enum settingSection.
 * @return its name in the settings file, NULL past the last.
 */
const char *settings_sectionName(const uint8_t section);

/**
 * Find a setting by its name.
 *
 * @param name: the name.
 * @param len: bytes of the name, which need not be NUL terminated.
 * @return its id, or SETTING_COUNT for an unknown name.
 */
uint16_t settings_find(const char *name, const size_t len);

/**
 * Read a number setting.
 *
 * @param s: settings to read.
 * @param id: setting id.
 * @param value: filled with the value.
 * @return 0, -ENOENT for an unknown id, -EINVAL for a string or bytes.
 */
int settings_getNumber(const settings_t *s, const uint16_t id, int64_t *value);

/**
 * Write a number setting after checking its range and step.
 *
 * @param s: settings to change.
 * @param id: setting id.
 * @param value: new value.
 * @return 0, -ENOENT for an unknown id, -EINVAL for a string or bytes,
 * -EPERM for a read-only setting and to lift tx_lock, which only
 * settings_liftTxLock() does, -ERANGE out of range or off the step.
 */
int settings_setNumber(settings_t *s, const uint16_t id, const int64_t value);

/**
 * Let the radio transmit again (setting tx_lock). Only for the keys of the
 * radio itself: no file, PC, script or profile may do it.
 *
 * @param s: settings to change.
 */
static inline void settings_liftTxLock(settings_t *s)
{
    s->txLock = 0;
}

/**
 * Where a string or bytes setting is stored.
 *
 * @param s: settings to read.
 * @param id: setting id.
 * @return the field, its size is the max of settings_info(); NULL for an
 * unknown id or a number.
 */
const uint8_t *settings_getData(const settings_t *s, const uint16_t id);

/**
 * Write a string or bytes setting. A string takes up to its field size
 * less one printable ASCII bytes, without the NUL; bytes take exactly the
 * field size.
 *
 * @param s: settings to change.
 * @param id: setting id.
 * @param data: new value.
 * @param len: bytes in data.
 * @return 0, -ENOENT for an unknown id, -EPERM for a read-only setting,
 * -EINVAL for a number, a wrong length, a byte outside printable ASCII or,
 * for a SETTING_DIGITS string, a byte that is not a digit.
 */
int settings_setData(settings_t *s, const uint16_t id, const uint8_t *data,
                     const size_t len);

/**
 * Set a number or a string from its text.
 *
 * @param s: settings.
 * @param id: setting id.
 * @param text: decimal number, or the string.
 * @return as settings_setNumber() and settings_setData().
 */
int settings_setText(settings_t *s, const uint16_t id, const char *text);

#ifdef __cplusplus
}
#endif

#endif // SETTINGS_TABLE_H
