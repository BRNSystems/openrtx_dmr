/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_DEFAULT_H
#define UI_DEFAULT_H

#include "core/waypoints.h"
#include "core/theme.h"
#include "core/tx_timer.h"
#include <stdbool.h>
#include "core/state.h"
#include "core/graphics.h"
#include "interfaces/keyboard.h"
#include "core/input.h"
#include <stdint.h>
#include "core/event.h"
#include "hwconfig.h"
#include "core/ui.h"
#ifdef CONFIG_SSTV_SAVE
struct sstvFileName;
#endif
#ifdef CONFIG_SMS_HISTORY
struct msgView;
#include "protocols/data/sms_history.h"
#include "core/aprs_stations.h"
#endif
#ifdef CONFIG_OOK
#include "core/ook_presets.h"
#endif

// Maximum menu entry length
#define MAX_ENTRY_LEN 21
// Frequency digits
#define FREQ_DIGITS 7
// Time & Date digits
#define TIMEDATE_DIGITS 10
// Max number of UI events
#define MAX_NUM_EVENTS 16

enum uiScreen
{
    MAIN_VFO = 0,
    MAIN_VFO_INPUT,
    MAIN_MEM,
    MODE_VFO,
    MODE_MEM,
    MENU_TOP,
    MENU_BANK,
    MENU_CHANNEL,
#ifdef CONFIG_CPS_EDIT
    CPS_EDIT,
#endif
#ifdef CONFIG_CHANNEL_TOOLS
    CPS_FIND, ///< A record of the codeplug by its name, ui_find.c.
#endif
    MENU_CONTACTS,
#ifdef CONFIG_SMS_HISTORY
    SMS_MENU,
    SMS_COMPOSE,
    SMS_TRANSPORT,
    SMS_INBOX,
    SMS_READ,
    MSG_CONTACTS,     ///< Messenger contacts, ui_messenger.c.
    MSG_CONTACT_EDIT, ///< A contact's name, mode and address.
    MSG_ACTIONS,      ///< What to do with a message or a contact.
    MSG_PICK,         ///< A contact as the recipient.
    MSG_QUICK,        ///< A quick text as the message.
    MSG_PICTURES,     ///< A picture to send over SSTV.
    MSG_CONFIRM,      ///< Enter again to confirm.
#ifdef CONFIG_SSTV_SAVE
    SSTV_PICTURES,
    SSTV_PICTURE,
#endif
#endif
    MENU_GPS,
#ifdef CONFIG_WAYPOINTS
    GPS_WAYPOINTS,
    GPS_REPEATERS,
#endif
#ifdef CONFIG_GPS_TRIP
    GPS_TRIP,
#endif
#ifdef CONFIG_GPS_SKY
    GPS_SKY,
#endif
    MENU_SETTINGS,
    MENU_BACKUP_RESTORE,
    MENU_BACKUP,
    MENU_RESTORE,
    MENU_INFO,
    MENU_ABOUT,
    SETTINGS_TIMEDATE,
    SETTINGS_TIMEDATE_SET,
    SETTINGS_DISPLAY,
    SETTINGS_GPS,
    SETTINGS_RADIO,
#ifdef CONFIG_RTTY
    SETTINGS_RTTY,
#endif
#ifdef CONFIG_POCSAG
    SETTINGS_POCSAG,
#ifdef CONFIG_DATA_RX
    SETTINGS_POCSAG_LOG,
#endif
#endif
#ifdef CONFIG_OOK
    SETTINGS_OOK,
    SETTINGS_OOK_PROFILE,
#endif
#ifdef CONFIG_CW
    SETTINGS_CW,
#endif
    SETTINGS_M17,
    SETTINGS_FM,
#ifdef CONFIG_YSF
    SETTINGS_YSF,
#endif
#ifdef CONFIG_NXDN
    SETTINGS_NXDN,
#endif
#ifdef CONFIG_DSTAR
    SETTINGS_DSTAR,
#endif
#ifdef CONFIG_RX_ALL
    SETTINGS_RX_ALL,
#endif
#ifdef CONFIG_SELCALL
    SETTINGS_SELCALL,
#endif
#ifdef CONFIG_DMR
    SETTINGS_DMR,
    SETTINGS_DMR_EXTRAS,
#endif
    SETTINGS_ACCESSIBILITY,
    SETTINGS_RESET2DEFAULTS,
#ifdef CONFIG_BOOTLOADER_ENTRY
    SETTINGS_BOOTLOADER,
#endif
#ifdef CONFIG_BAND_SCOPE
    BAND_SCOPE,
#endif
#ifdef CONFIG_FOX_HUNT
    FOX_HUNT,
#endif
#ifdef CONFIG_EVENT_LOG
    LAST_HEARD,
#endif
#ifdef CONFIG_APRS
    APRS_STATIONS,
    APRS_STATION,
    SETTINGS_APRS,
#ifdef CONFIG_APRS_AUTO
    SETTINGS_APRS_BEACON,
#endif
#endif
#ifdef CONFIG_PIN_LOCK
    SETTINGS_SECURITY,
#endif
#ifdef CONFIG_M17_DEST
    M17_DEST,
#endif
#ifdef CONFIG_M17_BERT
    M17_BERT,
#endif
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
    SETTINGS_SCOPE,
#endif
#ifdef CONFIG_USB_MTP
    SETTINGS_USB_FILES,
#endif
#ifdef CONFIG_USB_NET
    SETTINGS_USB_NET,
#ifdef CONFIG_NET_SERVICES
    SETTINGS_NET_PAGES,
    SETTINGS_NET_AIR,
    SETTINGS_NET_LIST,
#endif
#endif
#ifdef CONFIG_FILE_BROWSER
    FILE_BROWSER,
#endif
#ifdef CONFIG_FILE_TRANSFER
    XFER_PROGRESS,
#endif
#ifdef CONFIG_TOOLS
    TOOLS,
#endif
#ifdef CONFIG_GAMES
    GAMES,
#endif
#ifdef CONFIG_VOICE_RECORDER
    RECORDER,
    SETTINGS_RECORDER,
#endif
    LOW_BAT
};

enum SetRxTx
{
    SET_RX = 0,
    SET_TX
};

#ifdef CONFIG_SMS_HISTORY
enum smsMenuItem
{
    SMS_MENU_NEW = 0,
    SMS_MENU_INBOX,
    SMS_MENU_CONTACTS,
#ifdef CONFIG_SSTV
    SMS_MENU_PICTURE,
#endif
    SMS_MENU_CLEAR,
#ifdef CONFIG_SSTV
    SMS_MENU_SSTV,
    SMS_MENU_SSTV_TX_MODE,
#endif
#ifdef CONFIG_SSTV_RX
    SMS_MENU_SSTV_SPEAKER,
#endif
#ifdef CONFIG_SSTV_SAVE
    SMS_MENU_SSTV_SAVE,
    SMS_MENU_SSTV_KEEP,
    SMS_MENU_SSTV_PICTURES,
#endif
#ifdef CONFIG_M17
    SMS_MENU_MESH_RELAY,
    SMS_MENU_MESH_ACK,
    SMS_MENU_MESH_TTL,
#endif
#if defined(CONFIG_DMR) && defined(CONFIG_GPS)
    SMS_MENU_DMR_POSITION,
#endif
    SMS_MENU_PTT_TEXT,
    SMS_MENU_REPEAT,
    SMS_MENU_NOTICE,
    SMS_MENU_SOUND,
    SMS_MENU_MODES,
    SMS_MENU_ROWS,
#ifdef CONFIG_MSG_CRYPT
    SMS_MENU_PRIVATE,
#endif
#ifdef CONFIG_SSTV
    SMS_MENU_SSTV_PAGE, ///< Opens the SSTV page.
#endif
    SMS_MENU_OPTIONS,   ///< Opens the options page.
    SMS_MENU_COUNT,
};

/**
 * Pages of the Messages menu, each a list of enum smsMenuItem.
 */
enum msgMenuPage
{
    MSG_PAGE_MAIN = 0, ///< Messages, inbox, contacts and the pages.
    MSG_PAGE_SSTV,     ///< Pictures and the SSTV settings.
    MSG_PAGE_OPTIONS,  ///< Settings of the messages, clearing the inbox.
    MSG_PAGES,
};

/**
 * Lists of the modes of a new message.
 */
enum msgModeList
{
    MSG_MODES_ALL = 0, ///< Every mode.
    MSG_MODES_SHORT,   ///< The usual ones, and an entry for the others.
    MSG_MODES_MORE,    ///< The others.
    MSG_MODES_LISTS,
};

#define MSG_MODE_MORE 0 ///< The entry for the others; no enum sms_transport.

enum smsComposeItem
{
    SMS_COMPOSE_RECIPIENT = 0,
    SMS_COMPOSE_MESSAGE,
    SMS_COMPOSE_QUICK,
    SMS_COMPOSE_SEND,
    SMS_COMPOSE_COUNT,
};

#define SMS_TARGET_MAX 9U ///< Characters of the recipient typed, at most.
#endif

// This enum is needed to have item numbers that match
// menu elements even if some elements may be missing (GPS)
enum menuItems
{
    M_BANK = 0,
    M_CHANNEL,
    M_CONTACTS,
#ifdef CONFIG_SMS_HISTORY
    M_MESSAGES,
#endif
#ifdef CONFIG_GPS
    M_GPS,
#endif
#ifdef CONFIG_BAND_SCOPE
    M_SCOPE,
#endif
#ifdef CONFIG_FOX_HUNT
    M_FOXHUNT,
#endif
#ifdef CONFIG_EVENT_LOG
    M_LAST_HEARD,
#endif
#ifdef CONFIG_APRS
    M_APRS,
#endif
#ifdef CONFIG_VOICE_RECORDER
    M_RECORDER,
#endif
#ifdef CONFIG_FILE_BROWSER
    M_FILES,
#endif
#ifdef CONFIG_USB_MTP
    M_USB_FILES,
#endif
#ifdef CONFIG_USB_NET
    M_USB_NET,
#endif
#ifdef CONFIG_TOOLS
    M_TOOLS,
#endif
#ifdef CONFIG_GAMES
    M_GAMES,
#endif
    M_SETTINGS,
    M_INFO,
    M_ABOUT,
    M_HELP,
};

enum settingsItems
{
    S_DISPLAY = 0,
#ifdef CONFIG_RTC
    S_TIMEDATE,
#endif
#ifdef CONFIG_GPS
    S_GPS,
#endif
    S_RADIO,
    S_FM,
#ifdef CONFIG_SELCALL
    S_SELCALL,
#endif
#ifdef CONFIG_DMR
    S_DMR,
    S_DMR_EXTRAS,
#endif
#ifdef CONFIG_M17
    S_M17,
#endif
#ifdef CONFIG_YSF
    S_YSF,
#endif
#ifdef CONFIG_NXDN
    S_NXDN,
#endif
#ifdef CONFIG_DSTAR
    S_DSTAR,
#endif
#ifdef CONFIG_RX_ALL
    S_RX_ALL,
#endif
#ifdef CONFIG_RTTY
    S_RTTY,
#endif
#ifdef CONFIG_POCSAG
    S_POCSAG,
#endif
#ifdef CONFIG_CW
    S_CW,
#endif
#if defined(CONFIG_SSTV) && !defined(CONFIG_SMS_HISTORY)
    S_SSTV,
#endif
#ifdef CONFIG_OOK
    S_OOK,
#endif
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
    S_SCOPE,
#endif
#ifdef CONFIG_VOICE_RECORDER
    S_RECORDER,
#endif
#ifdef CONFIG_APRS
    S_APRS,
#endif
#ifdef CONFIG_PIN_LOCK
    S_SECURITY,
#endif
    S_ACCESSIBILITY,
    S_SAVE,
    S_RESET2DEFAULTS,
#ifdef CONFIG_BOOTLOADER_ENTRY
    S_BOOTLOADER,
#endif
};

#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
/**
 * Lines of Settings > Scope & Fox, ui_scope_settings.c.
 */
enum scopeSettingsItems {
#ifdef CONFIG_BAND_SCOPE
    SC_STEP = 0,
    SC_BINS,
    SC_WATERFALL,
    SC_WRAP,
    SC_SETTLE,
    SC_KEEP_FIRST,
    SC_DECAY,
    SC_RANGE,
    SC_PEAKS_OFF,
    SC_CAPTURE,
#endif
#ifdef CONFIG_FOX_HUNT
    SC_FOX_BEEP,
    SC_FOX_PITCH,
    SC_FOX_VOLUME,
    SC_FOX_TOP,
    SC_FOX_PERIOD,
#endif
#ifdef CONFIG_FOX_EAR
    SC_FOX_EAR,
#endif
#ifdef CONFIG_FOX_HISTORY
    SC_FOX_HISTORY,
    SC_FOX_LOG,
#endif
};
#endif

enum backupRestoreItems
{
    BR_BACKUP = 0,
    BR_RESTORE
};

#if CONFIG_SCREEN_HEIGHT > 127
#define UI_LARGE_HOME ///< Room for enum homeScreen.
#endif

enum displayItems
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    D_BRIGHTNESS = 0,
#endif
#ifdef CONFIG_SCREEN_CONTRAST
    D_CONTRAST,
#endif
    D_TIMER,
    D_BATTERY,
    D_SMETER,
#ifdef UI_LARGE_HOME
    D_HOME_SCREEN,
#endif
    D_BOOT_SCREEN,
#ifdef CONFIG_BOOT_PICTURE
    D_BOOT_TIME,
#endif
    D_MENU_MEMORY,
#ifdef CONFIG_FILE_BROWSER
    D_TEXT_SCROLL,
#endif
    D_BATTERY_TRIM,
#ifdef CONFIG_PIX_FMT_RGB565
    D_THEME,
#ifdef CONFIG_THEME_AUTO
    D_NIGHT, ///< First of the settings of the night theme.
    D_NIGHT_LAST = D_NIGHT + 3,
#endif
    D_THEME_COLOR, ///< First of THEME_ROLES custom colours.
    D_THEME_LAST = D_THEME_COLOR + THEME_ROLES - 1,
#endif
};

#ifdef CONFIG_GPS
enum settingsGPSItems
{
    G_ENABLED = 0,
#ifdef CONFIG_RTC
    G_SET_TIME,
    G_TIMEZONE,
#endif
    G_FORMAT,
    G_TRIP_TO,
#ifdef CONFIG_FLASH_FS
    G_GPX_LOG,
    G_SURVEY,
#endif
};
#endif

enum settingsAccessibilityItems
{
    A_MACRO_LATCH = 0,
    A_LEVEL,
    A_PHONETIC,
    A_LONG_PRESS,
    A_KEY_F1,
    A_KEY_F1_LONG,
    A_VOLUME_LOCK,
#ifdef CONFIG_CHANNEL_TOOLS
    A_CHANNEL_DIGITS,
#endif
#ifdef CONFIG_BATTERY_WARN
    A_BATTERY_WARN,
#endif
#ifdef CONFIG_VOLUME_GAIN
    A_VOLUME_FINE,
    A_VOLUME_RANGE,
    A_VOLUME_LOW,
#endif
};

enum settingsRadioItems
{
    R_OFFSET,
    R_DIRECTION,
    R_STEP,
#ifdef CONFIG_FREQ_TRIM
    R_FREQ_TRIM,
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
#ifdef CONFIG_DEVIATION_SETTINGS
    R_M17_DEVIATION,
    R_YSF_DEVIATION,
    R_DMR_DEVIATION,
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
#ifdef CONFIG_SCAN
    R_SCAN_RESUME, // The scan entries, in enum uiScanSetting order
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
#endif
#ifdef CONFIG_DUAL_WATCH
    R_DUAL_WATCH, // The dual watch entries, in enum uiDualSetting order
    R_DUAL_MODE,
    R_DUAL_QUIET,
    R_DUAL_INTERVAL,
    R_DUAL_HANG,
    R_DUAL_GUARD,
    R_DUAL_ALERT,
    R_DUAL_PTT,
    R_DUAL_LIST,
    R_DUAL_ROUND,
#endif
#ifdef CONFIG_FLASH_FS
    R_LOG_FLUSH_RX,
    R_LOG_PERIOD,
    R_LOG_LEVEL,
    R_LOG_RING,
#endif
#ifdef CONFIG_YSF
    R_YSF_PREAMBLE,
#endif
#ifdef CONFIG_USB_MTP
    R_USB_FILES,
    R_USB_FILES_END,
#endif
#ifdef CONFIG_BANDPLAN
    R_SHIFT_REGION,
    R_SHIFT_AUTO,
#endif
#ifdef CONFIG_TX_STATUS
    R_TX_STATUS,
    R_TX_TIMER,
    R_TX_TIMER_END,
    R_TOT_ALERT,
    R_PTT_TOGGLE,
#endif
#ifdef CONFIG_EVENT_LOG
    R_EVENT_LOG,
#endif
#ifdef CONFIG_SCREENSHOT
    R_SCREENSHOT_KEY,
#endif
#ifdef CONFIG_FILE_TRANSFER
    R_FILE_RX,
    R_SHARE_SPARE,
    R_FILE_RETRY,
#endif
#ifdef CONFIG_TX_IN_MENUS
    R_TX_IN_MENUS,
    R_TX_OWN,
#endif
#ifdef CONFIG_MIC_COMP
    R_MIC_COMP,
#endif
};

enum settingsM17Items
{
    M17_CALLSIGN = 0,
    M17_METATEXT,
    M17_CAN,
    M17_CAN_RX,
#ifdef CONFIG_M17_DEST
    M17_ITEM_DEST,
    M17_ITEM_CMD_SEND,
    M17_ITEM_CMD_LENGTH,
#endif
#ifdef CONFIG_M17_BERT
    M17_ITEM_BERT,
#endif
#ifdef CONFIG_M17_BUSY_WAIT
    M17_ITEM_BUSY_WAIT,
#endif
#ifdef CONFIG_M17_FAST
    M17_ITEM_SPEED,
    M17_ITEM_PREAMBLE,
#endif
};

#ifdef CONFIG_RTTY
enum settingsRTTYItems
{
    RTTY_SMS_MODE = 0,
    RTTY_SMS_SOURCE,
    RTTY_SMS_DESTINATION,
};
#endif

#ifdef CONFIG_POCSAG
enum settingsPOCSAGItems
{
    POCSAG_RIC = 0,
    POCSAG_BAUD,
    POCSAG_OWN_RIC,
#ifdef CONFIG_DATA_RX
#ifndef CONFIG_RX_TAP_I2S
    POCSAG_PAGERS,
#endif
    POCSAG_RIC_FILTER,
    POCSAG_RECEIVED,
    POCSAG_SAVE,
    POCSAG_COMBINE,
#endif
#ifdef CONFIG_TX_FREQ_SHIFT
    POCSAG_TX_SHIFT,
#endif
};
#endif

#ifdef CONFIG_OOK
enum ookProfileEditItems
{
    OOK_PROFILE_NAME = 0,
    OOK_PROFILE_PROTOCOL,
    OOK_PROFILE_CODE,
    OOK_PROFILE_ARGUMENT,
    OOK_PROFILE_EXTRA,
    OOK_PROFILE_PULSE,
    OOK_PROFILE_REPEATS,
    OOK_PROFILE_FREQ,
    OOK_PROFILE_SAVE,
    OOK_PROFILE_DELETE,
};
#endif

#ifdef CONFIG_CW
enum settingsCWItems
{
    CW_WPM = 0,
    CW_KEYING,
};
#endif

enum settingsDMRItems
{
    DMR_ID = 0,
    DMR_TG_FILTER,
    DMR_CC_FILTER,
    DMR_MIC,
#ifdef CONFIG_TX_FREQ_SHIFT
    DMR_TX_SHIFT,
#endif
};

enum settingsFMItems
{
    CTCSS_Tone,
    CTCSS_Enabled,
#ifdef CONFIG_TONE_SEARCH
    FM_TONE_SEARCH,
    FM_TONE_SEARCH_KIND,
    FM_TONE_SEARCH_TX,
#endif
#ifdef CONFIG_TONE_TAIL
    FM_TONE_TAIL,
    FM_TONE_TAIL_TIME,
    FM_TONE_TAIL_DCS,
#endif
#ifdef CONFIG_ROGER_BEEP
    FM_ROGER_BEEP,
#endif
    FM_SQL_HYSTERESIS,
#ifdef CONFIG_NOISE_SQUELCH
    FM_SQL_MODE,
    FM_NOISE_SQL,
#endif
#ifdef CONFIG_RSSI_CAL
    FM_SQL_AUTO,
    FM_SQL_AUTO_MARGIN,
    FM_SQL_STEP,
#endif
#ifdef CONFIG_FM_MIC_GAIN
    FM_MIC_GAIN,
#endif
#ifdef CONFIG_USB_SOUND
    FM_USB_SOUND,
    FM_USB_TX,
    FM_USB_VOX,
    FM_USB_SPK,
    FM_USB_48K,
#endif
#ifdef CONFIG_MIC_VOX
    FM_VOX_LEVEL,
    FM_VOX_HANG,
#endif
#ifdef CONFIG_FM_ADMIT
    FM_BUSY,
#endif
#ifdef CONFIG_DTMF_KEYS
    FM_DTMF_KEYS,
#endif
};

/**
 * Tuning settings of docs/specs/settings-candidates.md, edited and shown by
 * the same two functions from whichever menu holds them.
 */
enum tuningSetting
{
    TUNE_FM_MIC_GAIN = 0,
    TUNE_DMR_MIC_GAIN,
    TUNE_DMR_TX_SHIFT,
    TUNE_POCSAG_TX_SHIFT,
    TUNE_YSF_PREAMBLE,
    TUNE_SQL_HYSTERESIS,
    TUNE_TONE_TAIL_DCS,
    TUNE_SMETER_SCALE,
    TUNE_LONG_PRESS,
    TUNE_MENU_MEMORY,
    TUNE_TEXT_SCROLL,
    TUNE_HOME_SCREEN,
    TUNE_BOOT_SCREEN,
    TUNE_SQL_STEP,
    TUNE_SQL_AUTO_MARGIN,
    TUNE_SQL_MODE,
    TUNE_NOISE_SQL,
    TUNE_USB_SOUND,
    TUNE_USB_TX,
    TUNE_USB_VOX,
    TUNE_USB_SPK,
    TUNE_USB_48K,
    TUNE_VOX_LEVEL,
    TUNE_VOX_HANG,
    TUNE_FM_ADMIT,
#ifdef CONFIG_DTMF_KEYS
    TUNE_DTMF_KEYS,
#endif
    TUNE_ROGER_BEEP,
    TUNE_TONE_SEARCH_KIND,
};

/**
 * Struct containing a set of positions and sizes that get
 * calculated for the selected display size.
 * Using these parameters make the UI automatically adapt
 * To displays of different sizes
 */
typedef struct layout_t
{
    uint16_t hline_h;
    uint16_t top_h;
    uint16_t line1_h;
    uint16_t line2_h;
    uint16_t line3_h;
    uint16_t line3_large_h;
    uint16_t line4_h;
    uint16_t menu_h;
    uint16_t bottom_h;
    uint16_t bottom_pad;
    uint16_t status_v_pad;
    uint16_t horizontal_pad;
    uint16_t text_v_offset;
    point_t top_pos;
    point_t line1_pos;
    point_t line2_pos;
    point_t line3_pos;
    point_t line3_large_pos;
    point_t line4_pos;
    point_t bottom_pos;
    fontSize_t top_font;
    symbolSize_t top_symbol_size;
    fontSize_t line1_font;
    symbolSize_t line1_symbol_size;
    fontSize_t line2_font;
    symbolSize_t line2_symbol_size;
    fontSize_t line3_font;
    symbolSize_t line3_symbol_size;
    fontSize_t line3_large_font;
    fontSize_t line4_font;
    symbolSize_t line4_symbol_size;
    fontSize_t bottom_font;
    fontSize_t input_font;
    fontSize_t menu_font;
    fontSize_t message_font;
} layout_t;

/**
 * This structs contains state variables internal to the
 * UI that need to be kept between executions of the UI
 * This state does not need to be saved on device poweroff
 */
typedef struct ui_state_t
{
    // Index of the currently selected menu entry
    uint8_t menu_selected;
    // Section of Settings > Radio shown, or RADIO_SECTION_LIST
    uint8_t radio_section;
    // If true we can change a menu entry value with UP/DOWN
    bool edit_mode;
    bool input_locked;
#ifdef CONFIG_PIN_LOCK
    bool pin_locked;                     // Power-on PIN not entered yet
    bool pin_wrong;                      // The last PIN entered was wrong
    char pin_entry[SETTINGS_PIN_MAX + 1]; // Digits typed on the lock screen
#endif
    // Variables used for VFO input
    uint8_t input_number;
    uint8_t input_position;
    uint8_t input_set;
    long long last_keypress;
    freq_t new_rx_frequency;
    freq_t new_tx_frequency;
    char new_rx_freq_buf[14];
    char new_tx_freq_buf[14];
    size_t m17_meta_text_scroll_position;
    long long m17_meta_text_last_scroll_tick;
    char new_meta_text[53];
    bool edit_meta_text;
#ifdef CONFIG_RTTY
    bool edit_rtty_sms_id;
#endif
#ifdef CONFIG_POCSAG
    bool edit_pocsag_ric;
#endif
#ifdef CONFIG_OOK
    struct ookPresets ook_presets;          ///< Presets of the OOK list.
    struct ookPreset edit_ook_preset;
    uint8_t edit_ook_profile_index;
    char new_ook_number[OOK_PT2262_MAX_TRITS + 1];
    bool edit_ook_name;
    bool edit_ook_number_active;
#endif
#ifdef CONFIG_SMS_HISTORY
    uint8_t sms_transport;
    char new_sms_target[10];
    char new_sms_text[SMS_HISTORY_TEXT_SIZE];
    bool text_ptt_held;     // PTT seen held, in a text mode or not
    bool edit_sms_target;
    bool sms_target_call;   // Mesh: a callsign is typed, no number
    bool edit_sms_text;
    struct sms_history_entry sms_history[8]; // Inbox rows on screen
    uint8_t sms_history_count;               // Rows loaded
    uint8_t sms_history_selected;            // Row of the message read
    uint16_t sms_inbox_total;    // Messages in the inbox
    uint16_t sms_inbox_selected; // Selected message, 0 the newest
    uint16_t sms_inbox_first;    // Message of the first row loaded
    uint16_t sms_inbox_newest;   // Slot of the newest message
    uint16_t sms_inbox_oldest;   // Slot of the oldest message
    struct msgView *msg;         // Messenger screens, heap, ui_messenger.c
    uint8_t msg_page;            // enum msgMenuPage shown
    uint8_t msg_modes;           // enum msgModeList shown
#endif
#ifdef CONFIG_RTC
    // Variables used for Time & Date input
    datetime_t new_timedate;
    char new_date_buf[9];
    char new_time_buf[9];
#endif
    char new_callsign[SETTINGS_SAME_PLACES_MAX + 1]; ///< Longest typed
#ifdef CONFIG_CPS_EDIT
    char new_channel_name[CPS_STR_SIZE + 1U];
    bool edit_channel_name;
#endif
    freq_t new_offset;
    // Which state to return to when we exit menu
    uint8_t last_main_state;
#ifdef CONFIG_RSSI_CAL
    // Tick until which the mode line shows the squelch
    long long sql_shown_until;
    // ... or the tuning step in its place
    bool step_shown;
    // Auto squelch: end of the listening, 0 when not listening
    long long sql_auto_until;
    // Auto squelch: loudest noise heard, dBm
    int16_t sql_auto_peak;
#endif
#if defined(CONFIG_UI_NO_KEYBOARD)
    uint8_t macro_menu_selected;
#endif // UI_NO_KEYBOARD
#ifdef CONFIG_SSTV_RX
    uint16_t sstv_pictures; // SSTV pictures started, as last seen
    bool sstv_picture;      // Received SSTV picture on the main screen
#endif
#ifdef CONFIG_SSTV_SAVE
    struct sstvFileName *sstv_files; // Saved SSTV pictures listed, heap
    uint8_t sstv_file_count;         // Entries of sstv_files
    bool sstv_view_drawn;            // The saved picture is on the screen
#endif
#ifdef CONFIG_BAND_SCOPE
    // Band scope screen, on the heap while it is open, ui_scope.c
    struct scopeView *scope;
#endif
#ifdef CONFIG_FILE_BROWSER
    // File browser screen, on the heap while it is open, ui_files.c
    struct fileBrowser *files;
#endif
#ifdef CONFIG_GPS
    int32_t tripLat; // GPS screen trip start, millionths of a degree
    int32_t tripLon;
    bool tripSet;    // The trip start is set
#ifdef CONFIG_WAYPOINTS
    char tripName[WAYPOINT_NAME_SIZE]; // Waypoint led to, empty for none
    char tripNote[24];                 // Shown until the next key
#endif
#endif
}
ui_state_t;

extern layout_t layout;
extern state_t last_state;
extern bool    macro_latched;
extern const char *const menu_items[];
extern const char *const settings_items[];
extern const char *const display_items[];
extern const char *const settings_gps_items[];
extern const char *const settings_radio_items[];
#ifdef CONFIG_RTTY
extern const char *const settings_rtty_items[];
#endif
#ifdef CONFIG_POCSAG
extern const char *const settings_pocsag_items[];
#endif
#ifdef CONFIG_OOK
extern const char *const ook_profile_edit_items[];
#endif
#ifdef CONFIG_CW
extern const char *const settings_cw_items[];
extern const uint8_t settings_cw_num;
#endif
extern const char *const settings_m17_items[];
extern const char *const settings_dmr_items[];
extern const char *const settings_fm_items[];
extern const char *const settings_accessibility_items[];
extern const char *const backup_restore_items[];
extern const char *const info_items[];
extern const char *const authors[];
extern const uint8_t menu_num;
extern const uint8_t settings_num;
extern const uint8_t display_num;
extern const uint8_t settings_gps_num;
extern const uint8_t settings_radio_num;

/** ui_state_t radio_section while the list of sections is shown. */
#define RADIO_SECTION_LIST 0xFF

/**
 * Settings > Radio is shown in sections: rows of the list on screen, the
 * sections or the settings of the section entered.
 *
 * @return number of rows.
 */
uint8_t _ui_radioCount(const ui_state_t *ui_state);

/**
 * @param index: a row of the section entered.
 * @return its enum settingsRadioItems entry.
 */
uint8_t _ui_radioItem(const ui_state_t *ui_state, const uint8_t index);

/**
 * @param index: a section.
 * @return its name, NULL past the last.
 */
const char *_ui_radioSectionName(const uint8_t index);
#ifdef CONFIG_RTTY
extern const uint8_t settings_rtty_num;
#endif
#ifdef CONFIG_POCSAG
extern const uint8_t settings_pocsag_num;
#endif
#ifdef CONFIG_OOK
extern const uint8_t ook_profile_edit_num;
#endif
extern const uint8_t settings_m17_num;
extern const uint8_t settings_dmr_num;
extern const uint8_t settings_fm_num;
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
extern const uint8_t settings_scope_num;
#ifdef CONFIG_VOICE_RECORDER
extern const uint16_t ui_recorderSettings[];
extern const uint8_t ui_recorderSettingsNum;
#endif
#endif
extern const uint8_t settings_accessibility_num;
extern const uint8_t backup_restore_num;
extern const uint8_t info_num;
extern const uint8_t author_num;

#ifdef CONFIG_RTTY
void _ui_drawSettingsRTTY(ui_state_t *ui_state);
#endif
#ifdef CONFIG_POCSAG
void _ui_drawSettingsPOCSAG(ui_state_t *ui_state);
#ifdef CONFIG_DATA_RX
void _ui_drawPOCSAGLog(ui_state_t *ui_state);
#endif
#endif
#ifdef CONFIG_OOK
void _ui_drawSettingsOOK(ui_state_t *ui_state);

/**
 * Entries of the list of OOK presets after New preset, then the devices
 * heard.
 */
enum ookRxEntry {
    OOK_RX_ENTRY_ON = 0, ///< Setting ook_rx.
    OOK_RX_ENTRY_LEVEL,  ///< Setting ook_rx_level.
    OOK_RX_ENTRY_NUM,    ///< Number of them, not one.
};

#define OOK_RX_LEVEL_MAX 9U ///< As OokReader::LEVEL_MAX.
#endif
#ifdef CONFIG_CW
void _ui_drawSettingsCW(ui_state_t *ui_state);
#endif
/**
 * Check that a frequency is inside a band of the radio.
 *
 * @param freq: frequency in Hz.
 * @return true if the radio tunes it.
 */
bool _ui_freq_check_limits(freq_t freq);

/**
 * Draw a frequency in tall digits over the width of the screen.
 *
 * @param freq: the frequency, below 1 GHz.
 * @param top: y of the top of the digits.
 * @param height: height of the digits.
 */
void _ui_drawLargeFrequency(const freq_t freq, const int16_t top,
                            const uint8_t height);

/**
 * For a while after the squelch changed, print it in dBm and S-units, as
 * "SQL -110dBm S2", centred on a line. Only with CONFIG_RSSI_CAL.
 *
 * @param ui_state: the UI state, which records when the squelch changed.
 * @param pos: position, as for gfx_print().
 * @param font: font of the line.
 * @return true if the squelch was printed, false if the line is free.
 */
bool _ui_drawSquelch(const ui_state_t *ui_state, point_t pos,
                     fontSize_t font);

/**
 * Print one line of text in at most maxWidth pixels, so that it never runs
 * over its neighbours or onto the next line: in a font one size smaller if
 * it does not fit, then cut short at the end.
 *
 * @param pos: position, as for gfx_print().
 * @param font: font of the line.
 * @param align: alignment, as for gfx_print().
 * @param color: text colour.
 * @param maxWidth: width available, in pixels.
 * @param fmt: printf style format string.
 */
void _ui_printFitted(point_t pos, fontSize_t font, textAlign_t align,
                     color_t color, uint16_t maxWidth, const char *fmt, ...);

/**
 * Like _ui_printFitted(), but cut at the start, keeping the end of the text:
 * for received text, whose newest characters come last.
 *
 * @param pos: position, as for gfx_print().
 * @param font: font of the line.
 * @param align: alignment, as for gfx_print().
 * @param color: text colour.
 * @param maxWidth: width available, in pixels.
 * @param text: text to print.
 */
void _ui_printFittedTail(point_t pos, fontSize_t font, textAlign_t align,
                         color_t color, uint16_t maxWidth, const char *text);

/**
 * Width of a line between the screen side paddings.
 *
 * @return width, in pixels.
 */
uint16_t _ui_lineWidth(void);

/**
 * @return true while the PTT of the radio or that of the PC is held.
 */
bool _ui_pttHeld(void);

/**
 * Width of a centred line with a symbol on its left: room is left for the
 * symbol on both sides, so the centred text clears it.
 *
 * @param size: symbol size.
 * @param symbol: symbol drawn on the left.
 * @return width, in pixels.
 */
uint16_t _ui_lineWidthBeside(symbolSize_t size, symbol_t symbol);

/**
 * Rows of a menu list that fit on the screen.
 *
 * @return number of rows.
 */
uint8_t _ui_menuRows(void);

#ifdef CONFIG_NET_TOOLS
/**
 * Open the network tools of the Tools menu, ui_nettools.c,
 * docs/specs/net-tools.md.
 *
 * @return 0, or -ENOMEM.
 */
int _ui_netToolsEnter(void);

/**
 * Close them, and stop pinging. Safe when closed.
 */
void _ui_netToolsExit(void);

/**
 * A key in Ping, or in the list of packets heard.
 *
 * @return false when the tool is to be left.
 */
bool _ui_pingKey(const kbd_msg_t msg);
bool _ui_heardKey(const kbd_msg_t msg);

/**
 * Draw Ping, or the list of packets heard, on a cleared screen.
 */
void _ui_drawPing(void);
void _ui_drawHeard(void);

#ifdef CONFIG_NET_SERVICES
/**
 * A key in Remote status, docs/specs/remote-status.md.
 *
 * @return false when the tool is to be left.
 */
bool _ui_remoteKey(const kbd_msg_t msg);

/**
 * Draw Remote status on a cleared screen.
 */
void _ui_drawRemote(void);

/**
 * @return rows of the list of all addresses, core/net_overview.h.
 */
uint8_t _ui_netOverviewRows(void);

/**
 * Draw the list of all addresses on a cleared screen: in Tools, and in USB
 * Network.
 *
 * @param selected: selected row.
 */
void _ui_drawNetOverview(const uint8_t selected);
#endif
#endif

/**
 * The next way to use the repeater channel shown: talkaround, reverse, as
 * stored (docs/specs/fm-everyday.md).
 *
 * @param sync_rtx: set when it changed.
 * @return false on a simplex channel.
 */
bool _ui_stepChannelDir(bool *sync_rtx);

/**
 * @param ch: the channel shown.
 * @return what the top bar shows for it, "" when used as stored.
 */
const char *_ui_channelDirMark(const channel_t *ch);

#ifdef CONFIG_DMR
/**
 * Whom the DMR modes call (docs/specs/dmr-calls.md): a screen of the Tools
 * menu to type an ID, and Enter in the contact list.
 */

/**
 * Open the screen, with the target in use.
 */
void _ui_dmrCallEnter(void);

/**
 * A key on the screen.
 *
 * @param msg: the key.
 * @param sync_rtx: set when the target changed.
 * @return false when the screen is to be left.
 */
bool _ui_dmrCallKey(const kbd_msg_t msg, bool *sync_rtx);

/**
 * Draw the screen on a cleared one.
 */
void _ui_drawDmrCall(void);

/**
 * Call a contact from now on, on the DMR channel in use.
 *
 * @param pos: its position in the codeplug.
 * @return true if the target was set.
 */
bool _ui_dmrCallContact(const uint16_t pos);

/**
 * Ask the rtx thread for a call alert, a radio check or the emergency, on
 * the DMR channel in use (docs/specs/dmr-extras.md). Transmits.
 *
 * @param action: KEY_ACTION_DMR_ALERT, _CHECK or _EMERGENCY.
 * @param sync_rtx: set when it was asked for.
 */
void _ui_dmrSignalRequest(const uint8_t action, bool *sync_rtx);

/**
 * @param kind: enum dmrTargetKind.
 * @return what the main screen puts before the target, empty for the
 * channel's contact.
 */
const char *_ui_dmrTargetMark(const uint8_t kind);
#endif

#ifdef CONFIG_TOOLS
/**
 * Draw one row of a tool: left text, and right text kept whole.
 */
void _ui_toolsRow(const point_t pos, const bool selected, const char *left,
                  const char *right);

/**
 * Open the diagnostics page of the Tools menu, ui_diag.c: memory, the last
 * reset and crash, and the stacks (docs/specs/diagnostics.md).
 *
 * @return 0, or -ENOMEM.
 */
int _ui_diagEnter(void);

/**
 * Close it. Safe when closed.
 */
void _ui_diagExit(void);

/**
 * A key on the page: up and down scroll, Enter reads the values again.
 *
 * @return false when it is to be left.
 */
bool _ui_diagKey(const kbd_msg_t msg);

/**
 * Draw the page on a cleared screen.
 */
void _ui_drawDiag(void);
#endif

#ifdef CONFIG_GAMES
/**
 * What the games want from the screen.
 */
enum gamesTick {
    GAMES_NOTHING = 0,
    GAMES_REDRAW,
    GAMES_WAKE, ///< Also from standby: the other radio did something.
};

/**
 * Open the games, ui_games.c, docs/specs/games.md. Their state is on the
 * heap until _ui_gamesExit().
 *
 * @return 0, or -ENOMEM.
 */
int _ui_gamesEnter(void);

/**
 * Close the games; another radio playing is told. Safe when closed.
 */
void _ui_gamesExit(void);

/**
 * @return true while the games are open.
 */
bool _ui_gamesOpen(void);

/**
 * A key on the Games screen.
 *
 * @return false when the screen is to be left.
 */
bool _ui_gamesKey(const kbd_msg_t msg);

/**
 * Open the help page of the selected game.
 *
 * @return 0, -ENOENT when the list of games is not shown, or -ENOMEM.
 */
int _ui_gamesHelp(void);

/**
 * Time goes on, each period of the UI, whatever the screen.
 *
 * @param hidden: the screen shows something else, or nothing: games that
 * move wait.
 * @return enum gamesTick.
 */
uint8_t _ui_gamesTick(const bool hidden);

/**
 * Draw the Games screen.
 */
void _ui_drawGames(void);
#endif

#ifdef CONFIG_TOOLS
#ifdef CONFIG_SCRIPT
/**
 * Open the scripts of the Tools menu, ui_scripts.c.
 *
 * @return 0 or -ENOMEM.
 */
int _ui_scriptsEnter(void);

/**
 * Close them; nothing happens if they are not open.
 */
void _ui_scriptsExit(void);

/**
 * Handle a key.
 *
 * @param msg: the key.
 * @return false when the screen is left.
 */
bool _ui_scriptsKey(const kbd_msg_t msg);

/**
 * Draw the screen.
 */
void _ui_drawScripts(void);

/**
 * Play the beeps scripts ask for and follow their state. Called at each
 * pass of the UI thread, whatever the screen.
 *
 * @return true if the screen has to be drawn again.
 */
bool _ui_scriptsTick(void);

/**
 * Whether the text of a script over the screen came, changed or went.
 *
 * @param up: set to whether there is one.
 * @return true since the last call.
 */
bool _ui_scriptsNoticeChanged(bool *up);

/**
 * Draw the text of a script over the screen, if there is one.
 */
void _ui_drawScriptsNotice(void);

/**
 * Draw a text in a box over the bottom of any screen.
 */
void _ui_drawNoticeBox(const char *text);
#endif

/**
 * Open the Tools screen, ui_tools.c: calculator, ciphers, RF calculations
 * and unit conversions. Its state is on the heap, about 1.3 KB, until
 * _ui_toolsExit().
 *
 * @return 0, or -ENOMEM.
 */
int _ui_toolsEnter(void);

/**
 * Close the Tools screen. Safe when it is closed.
 */
void _ui_toolsExit(void);

/**
 * @return true while the Tools screen is open.
 */
bool _ui_toolsOpen(void);

#ifdef CONFIG_FIELD_TOOLS
struct fieldTool;

/**
 * Open the tools at one of the field tools. Esc leaves both.
 *
 * @param tool: the field tool.
 * @return 0, or a negative errno value: nothing is open.
 */
int _ui_toolsEnterField(const struct fieldTool *tool);
#endif

/**
 * A key on the Tools screen.
 *
 * @return false when the screen is to be left.
 */
bool _ui_toolsKey(const kbd_msg_t msg, bool *sync_rtx);

/**
 * Open the help page of the selected entry of the Tools menu.
 *
 * @return 0, -ENOENT when no menu is shown, or -ENOMEM.
 */
int _ui_toolsHelp(void);

/**
 * Draw the Tools screen.
 */
void _ui_drawTools(void);
#endif

/**
 * @return true while a help page, ui_help.c, is shown over the screen.
 */
bool _ui_helpOpen(void);

/**
 * Close the help page. Safe when it is closed.
 */
void _ui_helpClose(void);

/**
 * Open the help page of a menu entry: its label, the help text of its
 * setting and the setting's choices, or a "No help" line.
 *
 * @param menu: the menu the entry is in, a part of the setting's menu
 * path in core/settings_help.c; NULL: any.
 * @param label: the entry, as the menu shows it.
 * @return 0, or -ENOMEM.
 */
int _ui_helpShowSetting(const char *menu, const char *label);

/**
 * Open the help page with a text.
 *
 * @param title: the entry it is about.
 * @param text: the help.
 * @return 0, or -ENOMEM.
 */
int _ui_helpShowText(const char *title, const char *text);

/**
 * @return title, line break and text of the open page, or NULL.
 */
const char *_ui_helpText(void);

/**
 * Open the help page with the key map of the radio.
 *
 * @return 0, or -ENOMEM.
 */
int _ui_helpShowKeys(void);

/**
 * A key on the help page: Up and Down scroll, Esc closes it.
 *
 * @param msg: the key event.
 */
void _ui_helpKey(const kbd_msg_t msg);

/**
 * Draw the help page.
 */
void _ui_drawHelp(void);

#ifdef CONFIG_USB_NET
/**
 * Rows of the USB Network screen.
 */
enum usbNetItem {
    USB_NET_ITEM_ADDRESS = 0,
    USB_NET_ITEM_TX,
#ifdef CONFIG_NET_SERVICES
    USB_NET_ITEM_ADDRESSES,
    USB_NET_ITEM_OWN_IP,
    USB_NET_ITEM_SERVICES,
    USB_NET_ITEM_CHANGE,
    USB_NET_ITEM_PASSWORD,
    USB_NET_ITEM_READ_PASSWORD,
    USB_NET_ITEM_PAGES,
    USB_NET_ITEM_AIR,
    USB_NET_ITEM_DNS,
    USB_NET_ITEM_SHELL,
    USB_NET_ITEM_CHAT,
    USB_NET_ITEM_WRITE,
    USB_NET_ITEM_EDIT,
    USB_NET_ITEM_LIST,
#endif
    USB_NET_ITEM_COUNT,
};

/**
 * @param item: enum usbNetItem.
 * @return the enum settingId of the row, or SETTING_COUNT.
 */
uint16_t _ui_usbNetSetting(const uint8_t item);

#ifdef CONFIG_NET_SERVICES
/**
 * @param item: enum usbNetItem.
 * @return true if a password is typed there.
 */
bool _ui_usbNetIsPassword(const uint8_t item);
#endif

/**
 * Draw the USB Network screen: the address of the PC, and what may be sent
 * and asked for.
 *
 * @param ui_state: the UI state; a password being typed is in new_sms_text.
 */
void _ui_drawUsbNet(ui_state_t *ui_state);

/**
 * Draw the list of what the web page may show.
 *
 * @param ui_state: the UI state.
 */
void _ui_drawNetPages(ui_state_t *ui_state);

#define NET_AIR_ITEMS 10 ///< Rows of By radio.

/**
 * @param item: row of By radio.
 * @return its enum settingId, or SETTING_COUNT.
 */
uint16_t _ui_netAirSetting(const uint8_t item);

/**
 * Draw the list of what the services do by radio.
 *
 * @param ui_state: the UI state; an ID being typed is in new_sms_text.
 */
void _ui_drawNetAir(ui_state_t *ui_state);
#endif

/**
 * Help of a menu entry that is no setting.
 *
 * @param screen: enum uiScreen the entry is on; TOOLS for the field tools
 * too.
 * @param label: the entry, as the menu shows it.
 * @return the text, or NULL when there is none.
 */
const char *_ui_menuHelpText(const uint8_t screen, const char *label);

/**
 * Open the help page of the selected entry of a menu.
 *
 * @param ui: the UI state, its menu_selected and radio_section.
 * @param screen: enum uiScreen shown.
 * @return 0, -ENOENT when the screen is no menu, or -ENOMEM.
 */
int _ui_menuEntryHelp(const ui_state_t *ui, const uint8_t screen);

#ifdef CONFIG_SETTINGS_FILE
/**
 * Step a number setting to its next or previous value, wrapping round, on
 * a screen of _ui_drawSettingsList().
 *
 * @param id: enum settingId.
 * @param up: to the next value, else the previous one.
 */
void _ui_settingsListChange(const uint16_t id, const bool up);

/**
 * Draw a settings screen made from setting ids, ui_settings_list.c: the
 * labels and value names come from core/settings_help.c.
 *
 * @param ui_state: the UI state, its menu_selected and edit_mode.
 * @param title: the top line.
 * @param ids: enum settingId of each line.
 * @param count: lines.
 */
void _ui_drawSettingsList(ui_state_t *ui_state, const char *title,
                          const uint16_t *ids, const uint8_t count);

/**
 * Value of a setting as text: the name of the choice, or the number.
 *
 * @param buf: filled with the text.
 * @param max_len: size of buf.
 * @param id: enum settingId of a number.
 * @return 0, -1 if it is no number.
 */
int _ui_settingsListValue(char *buf, uint8_t max_len, const uint16_t id);

/**
 * As _ui_settingsListValue(), of other settings than those in use.
 *
 * @param buf: buffer for the text.
 * @param max_len: bytes in buf.
 * @param settings: the settings.
 * @param id: setting id, a number.
 * @return 0, or -1 if the setting is not a number.
 */
int _ui_settingsListText(char *buf, uint8_t max_len, const settings_t *settings,
                         const uint16_t id);

/**
 * Label of a setting: the end of its menu path in its help.
 *
 * @param buf: filled with the label.
 * @param max_len: size of buf.
 * @param id: enum settingId.
 */
void _ui_settingsListLabel(char *buf, uint8_t max_len, const uint16_t id);

/**
 * Label of an entry of the settings list drawn last, for the help of the
 * screen showing it.
 *
 * @param buf: filled with the label.
 * @param max_len: size of buf.
 * @param index: the entry.
 * @return 0, -1 past the last entry.
 */
int _ui_settingsListEntryName(char *buf, uint8_t max_len, uint8_t index);
#endif

#ifdef CONFIG_VOICE_RECORDER
/**
 * Open the Recorder screen, ui_recorder.c: the recorder's state and the
 * recordings of /rec. Its state is on the heap, about 2.1 KB, until
 * _ui_recorderExit(). A recording or playback goes on when it closes.
 *
 * @return 0, or -ENOMEM.
 */
int _ui_recorderEnter(void);

/**
 * Close the Recorder screen. Safe when it is closed.
 */
void _ui_recorderExit(void);

/**
 * @return true while the Recorder screen is open.
 */
bool _ui_recorderOpen(void);

/**
 * A key on the Recorder screen: Enter record or stop, * pause, # play or
 * stop, 0 source Mic or Radio, 5 send (asks first), Up and Down the
 * recording.
 *
 * @return false when the screen is to be left.
 */
bool _ui_recorderKey(const kbd_msg_t msg);

/**
 * Draw the Recorder screen.
 */
void _ui_drawRecorder(void);

/**
 * Text of an error of recorder_play(), _record() or _send(), for the
 * screen.
 *
 * @param buf: FBROWSER_ERROR_TEXT bytes.
 * @param err: the negative errno value.
 */
void _ui_recorderErrorText(char *buf, const int err);

/**
 * @return true while the recorder plays or sends a file, which `#` stops
 * on the Recorder and Files screens.
 */
bool _ui_recorderPlaying(void);

/**
 * Stop a playback or a send.
 *
 * @return true if one was stopped.
 */
bool _ui_recorderStopPlaying(void);
#endif

#ifdef CONFIG_SMS_HISTORY
void _ui_drawSmsMenu(ui_state_t *ui_state);
void _ui_drawSmsCompose(ui_state_t *ui_state);
void _ui_drawSmsTransport(ui_state_t *ui_state);
void _ui_drawSmsInbox(ui_state_t *ui_state);
void _ui_drawSmsRead(ui_state_t *ui_state);
#endif
#ifdef CONFIG_CPS_EDIT
/**
 * Find the end of a codeplug list, Channels, Contacts or Banks, as it is
 * opened: the list shows the empty slots before the last used one.
 *
 * @param kind: enum cpsKind.
 */
void _ui_cpsListOpen(const uint8_t kind);

/**
 * End of a codeplug list, from the last _ui_cpsListOpen().
 *
 * @param kind: enum cpsKind.
 * @return one past the last used slot shown.
 */
uint16_t _ui_cpsListEnd(const uint8_t kind);

/**
 * Keys of a codeplug list: F1 edits the selected record, 1 creates one in
 * the first free slot, 2 a channel of what is tuned, 0 finds by name, 9
 * deletes the selected one, after a confirmation.
 *
 * @param ui_state: the UI state.
 * @param msg: the key event.
 * @param kind: enum cpsKind of the list.
 * @return true if the key was taken.
 */
bool _ui_cpsListKey(ui_state_t *ui_state, const kbd_msg_t msg,
                    const uint8_t kind);

/**
 * Keys of the codeplug record editor, ui_cpsedit.c.
 *
 * @param ui_state: the UI state.
 * @param msg: the key event.
 * @param sync_rtx: set when the active channel was saved.
 */
void _ui_cpsEditKey(ui_state_t *ui_state, const kbd_msg_t msg,
                    bool *sync_rtx);

/**
 * Draw the codeplug record editor.
 *
 * @param ui_state: the UI state.
 */
void _ui_drawCpsEdit(ui_state_t *ui_state);
#endif
#ifdef CONFIG_CHANNEL_TOOLS
/**
 * Open the channel editor on a free slot, filled with what is tuned.
 *
 * @param ui_state: the UI state.
 * @param back: enum uiScreen the editor goes back to.
 * @return 0, or a negative errno value: the screen stays.
 */
int _ui_cpsSaveTuned(ui_state_t *ui_state, const uint8_t back);

/**
 * Open the contact editor on a station: on the contact it is already, else on
 * a new one. The editor goes back to the screen shown now.
 *
 * @param ui_state: the UI state.
 * @param contact: the station, with a name.
 * @return 0, or a negative errno value: the screen stays.
 */
int _ui_cpsSaveContact(ui_state_t *ui_state, const contact_t *contact);

/**
 * Open the editor on a record, wherever it is in the codeplug.
 *
 * @param ui_state: the UI state.
 * @param kind: enum cpsKind.
 * @param pos: the slot.
 */
void _ui_cpsEditRecord(ui_state_t *ui_state, const uint8_t kind,
                       const uint16_t pos);

/**
 * What the keys of the search ask for.
 */
enum findResult {
    FIND_STAY = 0, ///< Nothing, the search goes on.
    FIND_LEAVE,    ///< Back to the list.
    FIND_USE,      ///< What Enter in the list does with the record.
    FIND_EDIT,     ///< Edit the record.
};

/**
 * Open the search by name, on the heap until _ui_findExit(). Shows CPS_FIND.
 *
 * @param ui_state: the UI state.
 * @param kind: enum cpsKind searched.
 * @return 0, or -ENOMEM: the screen stays.
 */
int _ui_findEnter(ui_state_t *ui_state, const uint8_t kind);

/**
 * Close the search.
 *
 * @return enum cpsKind that was searched.
 */
uint8_t _ui_findExit(void);

/**
 * Look at some more records; called at every pass of the UI thread.
 *
 * @return true if there is something new to draw.
 */
bool _ui_findTick(void);

/**
 * Keys of the search.
 *
 * @param msg: the key event.
 * @param pos: set to the selected record for FIND_USE and FIND_EDIT.
 * @return enum findResult.
 */
enum findResult _ui_findKey(const kbd_msg_t msg, uint16_t *pos);

/**
 * Draw the search.
 */
void _ui_drawFind(void);

/**
 * Keys of the memory screen that type the number of a channel.
 *
 * @param msg: the key event.
 * @param index: set to the index of the channel to go to, or -1.
 * @return true if the key was taken.
 */
bool _ui_channelDigitsKey(const kbd_msg_t msg, int32_t *index);

/**
 * @return the digits of a channel number typed so far.
 */
uint8_t _ui_channelDigitsCount(void);

/**
 * Time passing while a number is typed; called at every pass of the UI.
 *
 * @param cancelled: drop what was typed, as leaving the screen does.
 * @param index: set to the index of the channel to go to, or -1.
 * @return true if the screen changes.
 */
bool _ui_channelDigitsTick(const bool cancelled, int32_t *index);

/**
 * The number typed and the name of its channel, for the memory screen.
 *
 * @param buf: filled with it.
 * @param size: size of buf.
 * @return false if nothing is typed.
 */
bool _ui_channelDigitsText(char *buf, const size_t size);
#endif

/**
 * Begin a text typed on the keypad: only the cursor.
 *
 * @param buf: the text.
 * @param bufSize: its size.
 */
void _ui_textInputReset(char *buf, size_t bufSize);

/**
 * Type a character into a text buffer with the multi-tap keypad.
 *
 * @param buf: the text.
 * @param max_len: characters it holds.
 * @param msg: the key event.
 * @param callsign: callsign characters only.
 */
void _ui_textInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg,
                         bool callsign);

/**
 * End the text typed at the cursor.
 *
 * @param buf: the text.
 */
void _ui_textInputConfirm(char *buf);

/**
 * Delete the character at the cursor.
 *
 * @param buf: the text.
 */
void _ui_textInputDel(char *buf);
#ifdef CONFIG_SSTV_RX
/**
 * Show a received SSTV picture on the main screen in SSTV mode: a new picture
 * clears the screen, then each row is drawn as it arrives. The main screen is
 * not drawn while the picture is shown; any key closes it.
 *
 * @param ui_state: UI state.
 * @param drawn: set when the framebuffer changed and needs to be rendered.
 * @return true while the picture is shown.
 */
bool _ui_drawSstvPicture(ui_state_t *ui_state, bool *drawn);

/**
 * Draw one row of an SSTV picture into the framebuffer.
 *
 * @param row: row index, from the top of the screen.
 * @param pixels: SSTV_RX_WIDTH pixels, RGB565.
 */
void _ui_drawSstvRow(uint16_t row, const uint16_t *pixels);
#endif
#ifdef CONFIG_SSTV_SAVE
/**
 * The saved SSTV pictures, newest first, from ui_state->sstv_files.
 *
 * @param ui_state: UI state.
 */
void _ui_drawSstvPictures(ui_state_t *ui_state);

/**
 * The selected saved SSTV picture, full screen. It is read from the file
 * once; later redraws leave the framebuffer as it is.
 *
 * @param ui_state: UI state.
 */
void _ui_drawSstvSaved(ui_state_t *ui_state);
#endif

#ifdef CONFIG_BAND_SCOPE
/**
 * Open the band scope around the current channel: the rtx thread starts
 * OPMODE_SCOPE at the next synchronisation.
 *
 * @param ui_state: the UI state, which keeps the scope's view.
 * @param center: centre frequency, Hz.
 * @param sync_rtx: set to reconfigure the rtx.
 * @return 0, or -ENOMEM without memory for the view.
 */
int _ui_scopeEnter(ui_state_t *ui_state, const freq_t center, bool *sync_rtx);

/**
 * Carry out a scope request of the host link: open or re-centre, close,
 * restart after a settings change, listen.
 *
 * @param ui_state: the UI state.
 * @param request: enum hostRequest, one of HOST_REQUEST_SCOPE_*.
 * @param freq: frequency of the request, Hz.
 * @param sync_rtx: set to reconfigure the rtx.
 */
void _ui_scopeHost(ui_state_t *ui_state, const uint8_t request,
                   const freq_t freq, bool *sync_rtx);

/**
 * Close the band scope: free its view and give the rtx back the channel.
 *
 * @param ui_state: the UI state.
 * @param sync_rtx: set to reconfigure the rtx.
 */
void _ui_scopeExit(ui_state_t *ui_state, bool *sync_rtx);

/**
 * Handle a key on the band scope screen, ESC and PTT excepted: marker,
 * re-centre, listen, step, bins and waterfall.
 *
 * @param ui_state: the UI state.
 * @param msg: the key event.
 * @param sync_rtx: set to reconfigure the rtx.
 */
void _ui_scopeKey(ui_state_t *ui_state, const kbd_msg_t msg, bool *sync_rtx);

/**
 * Periodic update of the band scope screen: take a new sweep, or leave the
 * scope for the main screen on PTT.
 *
 * @param ui_state: the UI state.
 * @param sync_rtx: set to reconfigure the rtx.
 */
void _ui_scopeStatus(ui_state_t *ui_state, bool *sync_rtx);

/**
 * Draw the band scope screen.
 *
 * @param ui_state: the UI state.
 */
void _ui_drawScope(const ui_state_t *ui_state);
#endif

#ifdef CONFIG_EVENT_LOG
/**
 * Open the Last Heard screen: reads the list from the event log, on the
 * heap until _ui_lastHeardExit().
 *
 * @return 0, or -ENOMEM.
 */
int _ui_lastHeardEnter(void);

/**
 * Store the position as a waypoint, core/waypoints.h, and note the outcome
 * on the GPS screen. Nothing is done without a position.
 *
 * @param ui_state: the UI state.
 */
void _ui_waypointsMark(ui_state_t *ui_state);

/**
 * Open the Waypoints screen.
 *
 * @param ui_state: the UI state.
 */
void _ui_waypointsEnter(ui_state_t *ui_state);

/**
 * Handle a key of the Waypoints screen: Enter leads to the selected one, 9
 * deletes it after Enter confirms, Esc goes back to the GPS screen.
 *
 * @param ui_state: the UI state.
 * @param msg: the key event.
 */
void _ui_waypointsKey(ui_state_t *ui_state, const kbd_msg_t msg);

/**
 * Format a distance: metres, or km with a decimal from 10 km.
 *
 * @param buf: output buffer.
 * @param size: its bytes.
 * @param metres: the distance.
 */
void _ui_waypointsDistance(char *buf, const size_t size, const uint32_t metres);

/**
 * Draw the Waypoints screen: names and distances.
 *
 * @param ui_state: the UI state, for the selected entry.
 */
void _ui_drawWaypoints(ui_state_t *ui_state);

/**
 * Put a channel on the VFO.
 *
 * @param channel: the channel.
 * @param sync_rtx: set to have the radio follow.
 * @return false, with nothing changed, if a frequency is outside the bands of
 * the radio.
 */
bool _ui_tuneVfo(const channel_t *channel, bool *sync_rtx);

#ifdef CONFIG_EMCOM
/**
 * Tune to a channel or a frequency given as text and show its main screen, the
 * zone in use left.
 *
 * @param where: core/tune_target.h.
 * @param sync_rtx: set to have the radio follow.
 * @return 0; or with nothing changed -EINVAL, -ENOENT without such a channel,
 * -ERANGE outside the bands of the radio, -ENOMEM.
 */
int _ui_tuneTarget(const char *where, bool *sync_rtx);
#endif

/**
 * Look up the repeaters nearest to the position, core/repeaters.h, and open
 * their screen.
 *
 * @param ui_state: the UI state.
 */
void _ui_repeatersEnter(ui_state_t *ui_state);

/**
 * Handle a key of the Nearest screen: Enter tunes the VFO to the selected one,
 * 1 leads to it, 4 looks again, Esc goes back to the GPS screen.
 *
 * @param ui_state: the UI state.
 * @param msg: the key event.
 * @param sync_rtx: set to have the radio follow.
 */
void _ui_repeatersKey(ui_state_t *ui_state, const kbd_msg_t msg,
                      bool *sync_rtx);

/**
 * Draw the Nearest screen: names and distances.
 *
 * @param ui_state: the UI state, for the selected entry.
 */
void _ui_drawRepeaters(ui_state_t *ui_state);

/**
 * Open the Trip screen, the figures of core/gps_trip.h.
 *
 * @param ui_state: the UI state.
 */
void _ui_tripEnter(ui_state_t *ui_state);

/**
 * Handle a key of the Trip screen: 9 resets the trip after Enter confirms,
 * Esc goes back to the GPS screen.
 *
 * @param ui_state: the UI state.
 * @param msg: the key event.
 */
void _ui_tripKey(ui_state_t *ui_state, const kbd_msg_t msg);

/**
 * Draw the Trip screen.
 *
 * @param ui_state: the UI state, for the selected row.
 */
void _ui_drawTrip(ui_state_t *ui_state);

/**
 * Open the satellites page of the GPS screen, ui_sky.c.
 */
void _ui_skyEnter(void);

/**
 * Handle a key of the satellites page: Enter changes between the sky and the
 * signals, Esc goes back to the GPS screen.
 *
 * @param msg: the key event.
 */
void _ui_skyKey(const kbd_msg_t msg);

/**
 * Draw the satellites page.
 */
void _ui_drawSky(void);

/**
 * Leave the Last Heard screen, freeing the list.
 */
void _ui_lastHeardExit(void);

/**
 * Keys of the Last Heard screen: the list, and with Enter what can be done
 * with the station selected.
 *
 * @param ui_state: the UI state.
 * @param msg: the key event.
 * @param sync_rtx: set when the call target changed.
 * @return true when the screen is to be left with Esc.
 */
bool _ui_lastHeardKey(ui_state_t *ui_state, const kbd_msg_t msg,
                      bool *sync_rtx);

/**
 * Draw the Last Heard screen: caller, mode and UTC time, newest first.
 *
 * @param ui_state: the UI state, for the selected entry.
 */
void _ui_drawLastHeard(ui_state_t *ui_state);
#endif

/**
 * Settings > NXDN, ui_nxdn.c, drawn by ui_settings_list.c.
 */
extern const uint16_t ui_nxdnSettings[];
extern const uint8_t ui_nxdnSettingsNum;

/**
 * Draw the NXDN line of the main screen: whom the PTT calls, or the call
 * being received.
 */
void _ui_drawNxdnInfo(void);

/**
 * Settings > D-STAR, ui_dstar.c, drawn by ui_settings_list.c.
 */
extern const uint16_t ui_dstarSettings[];
extern const uint8_t ui_dstarSettingsNum;

/**
 * Draw the D-STAR line of the main screen: whom the PTT calls, or the call
 * being received.
 */
void _ui_drawDstarInfo(void);

/**
 * Short name of a mode, as the macro menu and the main screen show it.
 *
 * @param mode: enum opmode.
 * @return its name, "" for a mode without one.
 */
const char *_ui_modeName(const uint8_t mode);

/**
 * Settings > All modes, ui_rx_all.c, drawn by ui_settings_list.c.
 */
extern const uint16_t ui_rxAllSettings[];
extern const uint8_t ui_rxAllSettingsNum;

/**
 * The line of the main screen while the radio is not in the mode of the
 * channel, setting rx_all.
 *
 * @param ui_state: UI state, for the squelch being set.
 * @param mode: set to the mode of the call received, whose own line is to be
 * drawn; left as it is without one.
 * @return true if the line was drawn.
 */
bool _ui_drawRxAllInfo(const ui_state_t *ui_state, uint8_t *mode);

/**
 * Draw the P25 line of the main screen: the call being received.
 */
void _ui_drawP25Info(void);

#ifdef CONFIG_DMR
/**
 * Settings > DMR Extras, ui_dmr_extras.c, drawn by ui_settings_list.c.
 */
extern const uint16_t ui_dmrExtrasSettings[];
extern const uint8_t ui_dmrExtrasSettingsNum;

/**
 * Settings > System Fusion, ui_ysf.c, drawn by ui_settings_list.c.
 */
extern const uint16_t ui_ysfSettings[];
extern const uint8_t ui_ysfSettingsNum;

/**
 * Settings > Selcall, ui_selcall.c, drawn by ui_settings_list.c.
 */
extern const uint16_t ui_selcallSettings[];
extern const uint8_t ui_selcallSettingsNum;
#endif

#ifdef CONFIG_PIN_LOCK
/**
 * Settings > Security, ui_security.c, drawn by ui_settings_list.c.
 */
extern const uint16_t ui_securitySettings[];
extern const uint8_t ui_securitySettingsNum;

/**
 * Whether the keys are to lock by themselves, setting auto_lock.
 *
 * @param idleMs: time since the last key or PTT.
 * @return true if it is time.
 */
bool _ui_autoLockDue(const long long idleMs);

/**
 * Start what the setting standby_start says, ui_standby.c.
 *
 * @param sync_rtx: set if the rtx needs a new configuration.
 */
void _ui_standbyEnter(bool *sync_rtx);

/**
 * End what _ui_standbyEnter() started.
 *
 * @param sync_rtx: set if the rtx needs a new configuration.
 */
void _ui_standbyLeave(bool *sync_rtx);

/**
 * Draw the power-on lock screen: one asterisk per digit typed, and a
 * notice after a wrong PIN.
 *
 * @param ui_state: UI state.
 */
void _ui_drawPinLock(const ui_state_t *ui_state);
#endif

#define UI_APRS_BEACONS SETTING_COUNT ///< Row of Settings > APRS, no setting.

#ifdef CONFIG_APRS
/**
 * Number of rows of Settings > APRS, ui_aprs.c.
 */
extern const uint8_t ui_aprsSettingsNum;

/**
 * @param row: a row of Settings > APRS.
 * @return its enum settingId, or UI_APRS_BEACONS.
 */
uint16_t _ui_aprsSetting(const uint8_t row);

/**
 * Name of a row of Settings > APRS.
 *
 * @param buf: the name.
 * @param max_len: its size.
 * @param index: the row.
 * @return 0, or -1 after the last row.
 */
int _ui_aprsSettingName(char *buf, uint8_t max_len, uint8_t index);

/**
 * Draw Settings > APRS.
 *
 * @param ui_state: UI state.
 */
void _ui_drawAprsSettings(ui_state_t *ui_state);

#ifdef CONFIG_APRS_AUTO
/**
 * Number of rows of Settings > APRS > Beacons, ui_aprs_beacon.c.
 */
extern const uint8_t ui_aprsBeaconRows;

/**
 * Name of a row of Settings > APRS > Beacons, as _ui_aprsSettingName().
 */
int _ui_aprsBeaconName(char *buf, uint8_t max_len, uint8_t index);

/**
 * Draw Settings > APRS > Beacons, or the status with its row open.
 *
 * @param ui_state: UI state.
 */
void _ui_drawAprsBeacon(ui_state_t *ui_state);

/**
 * Open the row selected of Settings > APRS > Beacons for a change.
 *
 * @param ui_state: UI state.
 */
void _ui_aprsBeaconOpen(ui_state_t *ui_state);

/**
 * Handle a key while a row of Settings > APRS > Beacons is open.
 *
 * @param ui_state: UI state.
 * @param msg: the key.
 */
void _ui_aprsBeaconKey(ui_state_t *ui_state, const kbd_msg_t msg);
#endif

/**
 * Record an APRS station heard, ui_aprs.c: the list of the APRS screen
 * keeps the last APRS_STATIONS_MAX ones, newest first.
 *
 * @param heard: the station, from the rtx status; its time is set here.
 */
void _ui_aprsHeard(const struct aprs_station *heard);

/**
 * @return the stations in the list of the APRS screen.
 */
size_t _ui_aprsCount(void);

/**
 * @return the list itself, only for the UI thread.
 */
const struct aprs_station_list *_ui_aprsStations(void);

/**
 * Pick the station the details screen shows. The details keep a copy, so a
 * station heard meanwhile does not change them.
 *
 * @param index: entry of the list, newest first.
 */
void _ui_aprsSelect(size_t index);

/**
 * Draw the APRS screen: the stations heard, newest first, with the time
 * since each one was heard.
 *
 * @param ui_state: the UI state, for the selected entry.
 */
void _ui_drawAprsStations(ui_state_t *ui_state);

/**
 * Draw the details of the station picked by _ui_aprsSelect(): time heard,
 * distance and bearing from the own GPS position, position and comment.
 */
void _ui_drawAprsStation(void);
#endif

#ifdef CONFIG_M17_DEST
/**
 * Open the M17 Destinations screen: reads the book from its file, on the
 * heap until _ui_m17DestExit().
 *
 * @return 0, or -ENOMEM.
 */
int _ui_m17DestEnter(void);

/**
 * Leave the Destinations screen, freeing the book.
 */
void _ui_m17DestExit(void);

/**
 * @return the lines of the Destinations screen: the commands, then the
 * reflectors and the stations.
 */
size_t _ui_m17DestCount(void);

/**
 * ENTER on a line: send a command, save the last station heard, or make
 * an entry the destination (and link to a reflector when commands are
 * sent at once).
 *
 * @param row: the line.
 * @param sync_rtx: set when the rtx configuration changes.
 */
void _ui_m17DestSelect(const uint8_t row, bool *sync_rtx);

/**
 * Remove the entry of a line and save the book; command lines are kept.
 *
 * @param row: the line.
 */
void _ui_m17DestDelete(const uint8_t row);

/**
 * Draw the Destinations screen.
 *
 * @param ui_state: the UI state, for the selected line.
 */
void _ui_drawM17Dest(ui_state_t *ui_state);
#endif

#ifdef CONFIG_M17_BERT
/**
 * Open the BERT page: the M17 mode also receives BERT frames.
 *
 * @param sync_rtx: set.
 */
void _ui_m17BertEnter(bool *sync_rtx);

/**
 * Leave the BERT page: BERT off.
 *
 * @param sync_rtx: set.
 */
void _ui_m17BertExit(bool *sync_rtx);

/**
 * A key on the BERT page, ESC excepted: ENTER clears the counters, # makes
 * the PTT send BERT frames or voice.
 *
 * @param msg: the key.
 * @param sync_rtx: set when the rtx configuration changes.
 */
void _ui_m17BertKey(const kbd_msg_t msg, bool *sync_rtx);

/**
 * Draw the BERT page: lock, frames, bits, errors, BER after the FEC and
 * on the channel.
 */
void _ui_drawM17Bert(void);
#endif

/**
 * @return true when the settings and the VFO in memory are all stored, so
 * Settings > Save Settings has nothing to do and is drawn grey.
 */
bool _ui_settingsSaved(void);

#ifdef CONFIG_TX_STATUS
/**
 * Length of a TX timer choice.
 *
 * @param index: the choice, settings_t.tx_timer.
 * @return the timer, in seconds; 0 for Off.
 */
uint16_t txstatus_timerS(const uint8_t index);

/**
 * @return true while Settings > FM > Auto squelch listens to the noise.
 */
bool _ui_sqlAutoListening(void);
#endif

/**
 * Draw a menu of lines with a value each, ui_menu.c.
 *
 * @param ui_state: the UI state, for the edit mode.
 * @param selected: line selected.
 * @param getCurrentEntry: name of a line, -1 past the last.
 * @param getCurrentValue: value of a line, -1 past the last.
 */
/**
 * Draw a menu list.
 *
 * @param selected: the selected entry.
 * @param getCurrentEntry: fills buf with entry index, -1 past the last.
 */
void _ui_drawMenuList(uint8_t selected,
                      int (*getCurrentEntry)(char *buf, uint8_t max_len,
                                             uint8_t index));
void _ui_drawMenuListValue(ui_state_t *ui_state, uint8_t selected,
                           int (*getCurrentEntry)(char *buf, uint8_t max_len,
                                                  uint8_t index),
                           int (*getCurrentValue)(char *buf, uint8_t max_len,
                                                  uint8_t index));

#ifdef CONFIG_FOX_HUNT
/**
 * Open the fox hunt screen with no maximum recorded.
 */
void _ui_foxhuntEnter(void);

/**
 * Leave the fox hunt.
 */
void _ui_foxhuntExit(void);

/**
 * Carry out a fox hunt request of the host link: open or close the screen.
 *
 * @param ui_state: the UI state, for the screen to go back to.
 * @param request: enum hostRequest, HOST_REQUEST_FOX_START or _STOP.
 */
void _ui_foxhuntHost(ui_state_t *ui_state, const uint8_t request);

#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
/**
 * Step the value of a line of Settings > Scope & Fox, wrapping round.
 *
 * @param item: enum scopeSettingsItems.
 * @param up: to the next value, else the previous one.
 */
void _ui_scopeSettingsChange(const uint8_t item, const bool up);

/**
 * Name of a line of Settings > Scope & Fox.
 *
 * @param buf: filled with the name.
 * @param max_len: size of buf.
 * @param index: enum scopeSettingsItems.
 * @return 0, or -1 past the last line.
 */
int _ui_scopeSettingsName(char *buf, uint8_t max_len, uint8_t index);

/**
 * Draw Settings > Scope & Fox.
 *
 * @param ui_state: the UI state, for the line selected and edit mode.
 */
void _ui_drawSettingsScope(ui_state_t *ui_state);
#endif

/**
 * Handle a key on the fox hunt screen, ESC excepted: reset the maximum,
 * beep on/off, pitch range.
 *
 * @param msg: the key event.
 */
void _ui_foxhuntKey(const kbd_msg_t msg);

/**
 * Periodic update of the fox hunt: record the level and beep when due.
 */
void _ui_foxhuntStatus(void);

/**
 * Draw the fox hunt screen.
 */
void _ui_drawFoxhunt(void);
#endif

#ifdef CONFIG_FILE_BROWSER
/**
 * Open the file browser at the root of the volume.
 *
 * @param ui_state: the UI state, which keeps the browser's state.
 * @return 0, or -ENOMEM without memory for it.
 */
int _ui_filesEnter(ui_state_t *ui_state);

/**
 * Close the file browser and free its state.
 *
 * @param ui_state: the UI state.
 */
void _ui_filesExit(ui_state_t *ui_state);

/**
 * Handle a key on the file browser screen, while not renaming.
 *
 * @param ui_state: the UI state.
 * @param msg: the key event.
 * @return false when the screen is to be left (Esc at the root).
 */
bool _ui_filesKey(ui_state_t *ui_state, const kbd_msg_t msg);

/**
 * Move the smooth scroll of the text viewer on, called every UI cycle.
 *
 * @param ui_state: the UI state.
 * @return true if the screen needs a redraw.
 */
bool _ui_filesTick(ui_state_t *ui_state);

/**
 * @param ui_state: the UI state.
 * @return the name being typed, for the keypad text input, while renaming;
 * NULL otherwise.
 */
char *_ui_filesRenameBuffer(ui_state_t *ui_state);

#ifdef CONFIG_FILE_TRANSFER
/**
 * @param ui_state: the UI state.
 * @return true while the name being typed is a DMR ID, typed with digits
 * only.
 */
bool _ui_filesRenameNumeric(ui_state_t *ui_state);

/**
 * Called every UI cycle: shows the transfer screen when a transfer starts
 * or ends on a main screen.
 *
 * @return true when the screen changed or its content did.
 */
bool _ui_xferTick(void);

/**
 * Show the transfer screen.
 *
 * @param back: the screen to return to; one that is not a main screen goes
 * back to the VFO.
 */
void _ui_xferShow(const uint8_t back);

/**
 * Handle a key on the transfer screen.
 *
 * @param msg: the key event.
 */
void _ui_xferKey(const kbd_msg_t msg);

/**
 * Draw the transfer screen.
 */
void _ui_drawXfer(void);
#endif

/**
 * End the typing of a new name.
 *
 * @param ui_state: the UI state.
 * @param confirm: rename to the typed name, else keep the old one.
 */
void _ui_filesRenameEnd(ui_state_t *ui_state, const bool confirm);

/**
 * Draw the file browser screen.
 *
 * @param ui_state: the UI state.
 */
void _ui_drawFiles(const ui_state_t *ui_state);

/** Bytes of a file the editor opens, at most. */
#define FILES_EDIT_MAX 4096

/**
 * Open a text file in the editor, ui_editor.c; a file that does not exist
 * opens empty and is created by the first save. One heap block of about
 * 4.5 KB until _ui_editorClose().
 *
 * @param path: the file.
 * @return 0, -EFBIG over FILES_EDIT_MAX, -EILSEQ for a file that is not
 * text, -ENOMEM, or the file system's error.
 */
int _ui_editorOpen(const char *path);

/**
 * Close the editor, dropping changes not saved. Safe when it is closed.
 */
void _ui_editorClose(void);

/**
 * A key in the editor: the keypad types (multi-tap, '#' a new line), Up
 * and Down move the cursor, Left and Right a line, Enter saves, Esc
 * deletes the character before the cursor and, held, leaves (asking
 * whether to save a changed text).
 *
 * @param msg: the key.
 * @return false when the editor is to be closed.
 */
bool _ui_editorKey(const kbd_msg_t msg);

/**
 * Draw the editor: the text around the cursor, scrolled to keep it shown.
 */
void _ui_drawEditor(void);

/**
 * Open a bitmap in the image viewer, ui_imageview.c: its header is read and
 * one row of it held on the heap until _ui_imageClose().
 *
 * @param path: the file.
 * @return 0, -ENOTSUP for a file it cannot show, -ENOMEM, or the file
 * system's error.
 */
int _ui_imageOpen(const char *path);

/**
 * Draw a bitmap alone, as the boot screen.
 *
 * @param path: the file.
 * @return false if it cannot be shown: the screen is then left cleared.
 */
bool _ui_imageShow(const char *path);

/**
 * Close the image viewer. Safe when it is closed.
 */
void _ui_imageClose(void);

/**
 * A key in the image viewer.
 *
 * @return false when it is to be closed (Esc, Enter).
 */
bool _ui_imageKey(const kbd_msg_t msg);

/**
 * @param name: a file name.
 * @return true for a name ending in ".bmp", any case.
 */
bool _ui_isImage(const char *name);

/**
 * Draw the picture, scaled to fit the screen, read row by row.
 */
void _ui_drawImage(void);
#endif


#ifdef CONFIG_SMS_HISTORY
/*
 * Messenger screens, ui_messenger.c, around the compose, inbox and read
 * screens of ui.c. The contacts are read on first use and kept until
 * _ui_msgClose().
 */

/** Free the messenger screens' memory when Messages closes. */
void _ui_msgClose(ui_state_t *ui_state);

/** Name of a transport, from the string table. */
const char *_ui_msgTransportName(uint8_t transport);

/** What a transport's address is: RIC, DMR ID, callsign... */
const char *_ui_msgAddressLabel(uint8_t transport);

/**
 * The other end of a message: its contact's name, else its address.
 *
 * @param buf: MSG_ADDRESS_SIZE bytes, filled with the address.
 * @return the name or buf.
 */
const char *_ui_msgPeerName(ui_state_t *ui_state,
                            const struct sms_history_entry *entry, char *buf);

/**
 * Print where the talker of a DMR call is: distance and direction, or the
 * locator when the own position is not known.
 *
 * @param buf: output buffer.
 * @param size: its bytes.
 * @param latitude: of the talker, millionths of a degree.
 * @param longitude: of the talker, millionths of a degree.
 */
void _ui_dmrPlace(char *buf, const size_t size, const int32_t latitude,
                  const int32_t longitude);

/**
 * Advance the roaming between DMR repeaters on the MEM screen
 * (docs/specs/dmr-roaming.md); call it on every pass of the UI thread.
 *
 * @param sync_rtx: set when the rtx needs the new channel.
 */
void ui_roamUpdate(bool *sync_rtx);

/**
 * End a round over the repeaters on the channel it began on.
 *
 * @param sync_rtx: set when the rtx needs the new channel.
 */
void ui_roamCancel(bool *sync_rtx);

/** @return true during a round, when PTT must not transmit. */
bool ui_roaming(void);

/**
 * Follow the message about to be sent, if its mode has acknowledgements:
 * tags it and the request to send it.
 */
void _ui_msgFollow(struct sms_history_entry *sent);

/** Note where an entry was just stored: outside the state mutex. */
void _ui_msgStored(const struct sms_history_entry *entry);

/** Take what became of the message followed from the rtx status. */
void _ui_msgDelivery(const rtxStatus_t *status);

/**
 * Store what became of it, and show it in the inbox: outside the state
 * mutex, as it writes to the flash.
 */
void _ui_msgDeliveryStore(ui_state_t *ui_state);

/** Mark of a message in the inbox: received, sent, confirmed, no answer. */
const char *_ui_msgMark(const struct sms_history_entry *entry);

/** What became of a message sent, or "" when nothing is known. */
const char *_ui_msgDeliveryName(const struct sms_history_entry *entry);

/** Local date and time of a message, empty when unknown. */
void _ui_msgTime(const struct sms_history_entry *entry, char *buf,
                 size_t size);

/**
 * As _ui_msgTime(), for a row of the inbox: the time of today, else the day.
 */
void _ui_msgTimeShort(const struct sms_history_entry *entry, char *buf,
                      const size_t size);

/**
 * @return lines of a message in the inbox: 2, or 1 if so set or on a screen
 * of few lines.
 */
uint8_t _ui_msgInboxLines(void);

/**
 * Open the modes of a new message, in the list that has one.
 *
 * @param ui_state: the UI state.
 * @param transport: enum sms_transport to select, the first one for 0.
 */
void _ui_msgModesShow(ui_state_t *ui_state, const uint8_t transport);

/**
 * Open the list of the other modes.
 */
void _ui_msgModesMore(ui_state_t *ui_state);

/**
 * Esc on the modes: from the others back to the usual ones.
 *
 * @return false on the first list: the modes are left.
 */
bool _ui_msgModesBack(ui_state_t *ui_state);

/**
 * @return the entries of the list of modes shown.
 */
uint8_t _ui_msgModesCount(const ui_state_t *ui_state);

/**
 * @param ui_state: the UI state.
 * @param row: row of the list of modes shown.
 * @return its enum sms_transport, MSG_MODE_MORE for the others.
 */
uint8_t _ui_msgModesItem(const ui_state_t *ui_state, const uint8_t row);

/**
 * Draw a field being typed: its label, the text with a caret, and how many
 * characters of max it holds.
 *
 * @param label: what the field is.
 * @param text: what is typed.
 * @param max: characters it holds at most.
 */
void _ui_msgDrawField(const char *label, const char *text, size_t max);

/** Show a line in a box over the screen, until the next key. */
void _ui_msgNotice(ui_state_t *ui_state, const char *text);

/** Draw the notice, if one is shown. */
void _ui_msgDrawNotice(ui_state_t *ui_state);

/**
 * Dismiss the notice on a key, which then does what it does on the screen.
 */
void _ui_msgNoticeKey(ui_state_t *ui_state, kbd_msg_t msg);

/** What _ui_msgNoticeTick() found. */
enum msgNoticeChange {
    MSG_NOTICE_SAME, ///< Nothing to do.
    MSG_NOTICE_NEW,  ///< A message to show: wake the screen, draw.
    MSG_NOTICE_GONE, ///< Its time is over: draw.
};

/**
 * Tell of a message received, from the thread that stores the messages.
 *
 * @param entry: the message, readable.
 */
void _ui_msgArrived(const struct sms_history_entry *entry);

/** Look for messages that arrived, and sound the tone. UI thread. */
enum msgNoticeChange _ui_msgNoticeTick(void);

/**
 * Close the box of a message received.
 *
 * @return true if it was shown: the key that did it is used up.
 */
bool _ui_msgNoticeSeen(void);

/** Draw the box of a message received, if there is one. */
void _ui_drawMsgNotice(void);

/** Open the contacts list. */
void _ui_msgContacts(ui_state_t *ui_state);

/** Actions on the message read: reply, add its sender as a contact. */
void _ui_msgReadActions(ui_state_t *ui_state);

/** Pick the recipient among the contacts of the compose transport. */
void _ui_msgPickRecipient(ui_state_t *ui_state);

/** Pick the message among the quick texts. */
void _ui_msgPickQuick(ui_state_t *ui_state);

/** List the pictures to send over SSTV. */
void _ui_msgPictures(ui_state_t *ui_state);

#ifdef CONFIG_MSG_CRYPT
/**
 * Turn the encryption of texts on, after a warning, or off.
 */
void _ui_msgPrivate(ui_state_t *ui_state);

/**
 * The key a recipient has in the contacts.
 *
 * @return its name, "" for none.
 */
const char *_ui_msgKeyName(ui_state_t *ui_state, const uint8_t transport,
                           const char *address);
#endif

/** Ask to remove every message. */
void _ui_msgClearInbox(ui_state_t *ui_state);

/**
 * Show the Messages menu on the page of an entry, the entry selected.
 *
 * @param item: an enum smsMenuItem.
 */
void _ui_msgMenuShow(ui_state_t *ui_state, const uint8_t item);

/**
 * @return the rows of the Messages menu page shown.
 */
uint8_t _ui_msgMenuCount(const ui_state_t *ui_state);

/**
 * @param row: row of the page shown.
 * @return its enum smsMenuItem, SMS_MENU_COUNT past the last row.
 */
uint8_t _ui_msgMenuItem(const ui_state_t *ui_state, const uint8_t row);

/**
 * @return the title of the Messages menu page shown.
 */
const char *_ui_msgMenuTitle(const ui_state_t *ui_state);

/**
 * Esc on the Messages menu: from a page back to the first one.
 *
 * @return false on the first page, where Esc leaves the menu.
 */
bool _ui_msgMenuBack(ui_state_t *ui_state);

/** A key on a messenger screen of ui_messenger.c; false if not one. */
bool _ui_msgKey(ui_state_t *ui_state, kbd_msg_t msg, bool *sync_rtx);

/** Draw a messenger screen of ui_messenger.c; false if not one. */
bool _ui_msgDraw(ui_state_t *ui_state);

/* Provided by ui.c for ui_messenger.c */

/** Compose an answer to a message. */
void _ui_msgReply(ui_state_t *ui_state, const struct sms_history_entry *entry);

/** Compose a message to an address on a transport. */
void _ui_msgComposeTo(ui_state_t *ui_state, uint8_t transport,
                      const char *address);

/** Type the recipient of the message being composed. */
void _ui_msgTypeRecipient(ui_state_t *ui_state);

/** Longest message a transport carries. */
uint8_t _ui_msgTextMax(uint8_t transport);

/** Digits-only input, one key press per digit. */
void _ui_numInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg);
#endif

#endif /* UI_DEFAULT_H */
