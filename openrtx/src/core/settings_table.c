/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/morse_trainer.h"
#include "core/dmr_call.h"
#include "core/dmr_roam.h"
#include "core/voice_level.h"
#include "core/m17_speed.h"
#include "core/usb_sound.h"
#include "core/settings_table.h"
#include "core/battery.h"
#include "core/dualwatch.h"
#include "core/log.h"
#include "core/mesh.h"
#include "core/mic_vox.h"
#include "core/msg_delivery.h"
#include "core/netbridge.h"
#include "core/ook_presets.h"
#include "core/pocsag_rx.h"
#include "core/bandplan.h"
#include "core/rssi.h"
#include "core/roger_beep.h"
#include "core/rx_filter.h"
#include "core/dtmf_keys.h"
#include "core/converter.h"
#include "core/channel_digits.h"
#include "core/freq_trim.h"
#include "core/fm_rxid.h"
#include "core/mdc_tx.h"
#include "core/selcall.h"
#include "core/code_squelch.h"
#include "core/tone_search.h"
#include "core/sat_track.h"
#include "core/scan.h"
#include "core/sstv_save.h"
#include "core/utils.h"
#include "core/voicePrompts.h"
#include "protocols/data/dmr_udp.h"
#include "protocols/data/dsc.h"
#include "protocols/data/flex.h"
#include "interfaces/dmr.h"
#include "interfaces/platform.h"
#include "protocols/data/same.h"
#include "protocols/data/sstv.h"
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define OOK_FIELDS 8 ///< Settings of one OOK profile.
#define FIELD_SIZE(f) sizeof(((settings_t *)0)->f)
#define MHZ 1000000U ///< Hz in a MHz.

/*
 * Limits of the settings that no header gives. The counts of the lookup
 * tables of core/scope.c and core/foxhunt.c are checked against
 * scope_*Count() and foxhunt_*Count() by the unit test.
 */
enum settingLimit {
    UNIT_100MS = 100,         ///< ms in a 100 ms unit.
    UNIT_10MS = 10,           ///< ms in a 10 ms unit.
    DMR_ID_MAX = 16777215,    ///< 24-bit DMR and RTTY SMS IDs.
    POCSAG_RIC_MAX = 2097151, ///< 21-bit POCSAG capcode.
    TIMEZONE_MIN = -24,       ///< UTC-12, in half hours.
    TIMEZONE_MAX = 28,        ///< UTC+14, in half hours.
    SQL_LEVEL_MAX = 15,       ///< As the menu.
    M17_CAN_MAX = 15,
    SAT_MIN_ELEVATION_MAX = 9, ///< 45 degrees.
    CW_WPM_MIN = 5,           ///< As the menu.
    CW_WPM_MAX = 60,
    BRIGHTNESS_MIN = 5,       ///< As the menu.
    BRIGHTNESS_MAX = 100,
    APC_MAX = 4095,           ///< 12-bit DAC.
    PULSE_LEAD_MAX_MS = 5000, ///< As the menu, in its steps.
    PULSE_LEAD_STEP_MS = 100,
    CHIP_RX_GAIN_MIN = 1,
    CHIP_RX_GAIN_MAX = 7,
    SQL_HYSTERESIS_MAX = 3,
    OOK_PROFILE_MAX = OOK_PRESETS_MAX - 1,
    SCOPE_STEPS = 7,
    SCOPE_BIN_COUNTS = 3,
    SCOPE_SETTLES = 4,
    SCOPE_DECAYS = 4,
    SCOPE_RANGES = 4,
    FOX_PITCHES = 3,
    FOX_VOLUMES = 5,
    FOX_TOPS = 4,
    FOX_PERIODS = 4,
    TX_TIMER_CHOICES_COUNT = 6, ///< TX_TIMER_CHOICES of the default UI.
    M17_CMD_LENGTHS = 3,
    M17_BUSY_WAITS = 4,
};

// clang-format off
#define NUM(n, lo, hi)       { .name = (n), .min = (lo), .max = (hi), \
                               .step = 1, .type = SETTING_INT }
#define STEP(n, lo, hi, st)  { .name = (n), .min = (lo), .max = (hi), \
                               .step = (st), .type = SETTING_INT }
#define UNUM(n, hi)          { .name = (n), .min = 0, .max = (int32_t)(hi), \
                               .step = 1, .type = SETTING_UINT }
#define FLAG(n)              NUM(n, 0, 1)
#define TEXT(n, size)        { .name = (n), .max = (size), \
                               .type = SETTING_STRING }
#define RAW(n, size, fl)     { .name = (n), .max = (size), \
                               .type = SETTING_BYTES, .flags = (fl) }
#define OOK(p)                                                              \
    [SETTING_OOK##p##_NAME] = TEXT("ook" #p "_name", OOK_REMOTE_NAME_SIZE), \
    [SETTING_OOK##p##_CODE] = UNUM("ook" #p "_code", UINT32_MAX),           \
    [SETTING_OOK##p##_PULSE_US] = { .name = "ook" #p "_pulse_us",           \
        .min = OOK_PULSE_MIN_US, .max = OOK_PULSE_MAX_US, .step = 1,        \
        .type = SETTING_UINT },                                             \
    [SETTING_OOK##p##_REPEATS] = NUM("ook" #p "_repeats", 0,                \
                                     OOK_MAX_REPEATS),                      \
    [SETTING_OOK##p##_PROTOCOL] = NUM("ook" #p "_protocol", 0,              \
                                      OOK_PROTOCOL_COUNT - 1),              \
    [SETTING_OOK##p##_ARGUMENT] = NUM("ook" #p "_argument", 0, UINT8_MAX),  \
    [SETTING_OOK##p##_EXTRA] = NUM("ook" #p "_extra", 0, UINT8_MAX),        \
    [SETTING_OOK##p##_CONFIGURED] = FLAG("ook" #p "_configured")

static const struct settingInfo table[SETTING_COUNT] = {
    [SETTING_BRIGHTNESS] = NUM("brightness", BRIGHTNESS_MIN, BRIGHTNESS_MAX),
    [SETTING_CONTRAST] = NUM("contrast", 0, UINT8_MAX),
    [SETTING_SQL_LEVEL] = NUM("sql_level", 0, SQL_LEVEL_MAX),
    [SETTING_VOX_LEVEL] = NUM("vox_level", 0, MIC_VOX_LEVELS),
    [SETTING_UTC_TIMEZONE] =
        NUM("utc_offset_30min", TIMEZONE_MIN, TIMEZONE_MAX),
    [SETTING_GPS_ENABLED] = FLAG("gps_enabled"),
    [SETTING_CALLSIGN] = TEXT("callsign", FIELD_SIZE(callsign)),
    [SETTING_DISPLAY_TIMER] = NUM("display_timer", TIMER_OFF, TIMER_1H),
    [SETTING_M17_CAN] = NUM("m17_can", 0, M17_CAN_MAX),
    [SETTING_VP_LEVEL] = NUM("vp_level", vpNone, vpHigh),
    [SETTING_VP_PHONETIC] = FLAG("vp_phonetic"),
    [SETTING_MACRO_LATCH] = FLAG("macro_latch"),
    [SETTING_M17_CAN_RX] = FLAG("m17_can_rx"),
    [SETTING_M17_DEST] = TEXT("m17_dest", sizeof(((settings_t *)0)->m17_dest)),
    [SETTING_BATTERY_ICON] = FLAG("battery_icon"),
    [SETTING_GPS_SET_TIME] = FLAG("gps_set_time"),
    [SETTING_M17_META_TEXT] =
        TEXT("m17_meta_text", sizeof(((settings_t *)0)->M17_meta_text)),
    [SETTING_DMR_ID] = UNUM("dmr_id", DMR_ID_MAX),
    [SETTING_DMR_TG_FILTER] =
        NUM("dmr_tg_filter", DMR_TG_FILTER_NONE, DMR_TG_FILTER_TG),
    [SETTING_DMR_CC_ANY] = FLAG("dmr_cc_any"),
    [SETTING_RTTY_TEXT] =
        TEXT("rtty_text", FIELD_SIZE(rtty_text)),
    [SETTING_POCSAG_RIC] = UNUM("pocsag_ric", POCSAG_RIC_MAX),
    [SETTING_POCSAG_BAUD] = NUM("pocsag_baud", 512, 2400),
    [SETTING_POCSAG_TEXT] =
        TEXT("pocsag_text", FIELD_SIZE(pocsag_text)),
    OOK(1),
    OOK(2),
    OOK(3),
    OOK(4),
    [SETTING_OOK_PROFILE] = NUM("ook_profile", 0, OOK_PROFILE_MAX),
    [SETTING_RTTY_SMS] = FLAG("rtty_sms"),
    [SETTING_RTTY_SMS_SOURCE] = UNUM("rtty_sms_source", DMR_ID_MAX),
    [SETTING_RTTY_SMS_DESTINATION] = UNUM("rtty_sms_destination", DMR_ID_MAX),
    [SETTING_RTTY_SMS_SEQUENCE] = NUM("rtty_sms_sequence", 0, UINT8_MAX),
    [SETTING_CW_TEXT] = TEXT("cw_text", FIELD_SIZE(cw_text)),
    [SETTING_CW_WPM] = NUM("cw_wpm", CW_WPM_MIN, CW_WPM_MAX),
    [SETTING_POCSAG_OWN_RIC] = UNUM("pocsag_own_ric", POCSAG_RIC_MAX),
    [SETTING_CW_KEYING] = NUM("cw_keying", CW_KEYING_CARRIER, CW_KEYING_AUDIO),
    [SETTING_APRS_TO] =
        TEXT("aprs_to", FIELD_SIZE(aprs_message_to)),
    [SETTING_APRS_TEXT] =
        TEXT("aprs_text", FIELD_SIZE(aprs_message_text)),
    [SETTING_TX_POWER_LEVEL] =
        NUM("tx_power_level", 0, TX_POWER_LEVEL_COUNT - 1),
    [SETTING_TX_POWER_CUSTOM] = NUM("tx_power_custom", 0, APC_MAX),
    [SETTING_PULSE_PA_HOLD] = FLAG("pulse_pa_hold"),
    [SETTING_PULSE_PA_LEAD_MS] =
        STEP("pulse_pa_lead_ms", 0, PULSE_LEAD_MAX_MS, PULSE_LEAD_STEP_MS),
    [SETTING_SQL_DBM] = NUM("sql_dbm", RSSI_SQL_MIN, RSSI_SQL_MAX),
    [SETTING_RSSI_OFFSET_VHF] =
        NUM("rssi_offset_vhf", -RSSI_OFFSET_MAX, RSSI_OFFSET_MAX),
    [SETTING_RSSI_OFFSET_UHF] =
        NUM("rssi_offset_uhf", -RSSI_OFFSET_MAX, RSSI_OFFSET_MAX),
    [SETTING_TONE_TAIL] = NUM("tone_tail", TONE_TAIL_OFF, TONE_TAIL_ON),
    [SETTING_TONE_TAIL_MS] =
        STEP("tone_tail_ms", TONE_TAIL_MIN_MS, TONE_TAIL_MAX_MS,
             TONE_TAIL_STEP_MS),
    [SETTING_SSTV_SPEAKER] = FLAG("sstv_speaker"),
    [SETTING_SCOPE_STEP] = NUM("scope_step", 0, SCOPE_STEPS - 1),
    [SETTING_SCOPE_BINS] = NUM("scope_bins", 0, SCOPE_BIN_COUNTS - 1),
    [SETTING_SCOPE_WATERFALL] = FLAG("scope_waterfall"),
    [SETTING_FOX_BEEP] = FLAG("fox_beep"),
    [SETTING_FOX_PITCH] = NUM("fox_pitch", 0, FOX_PITCHES - 1),
    [SETTING_SCOPE_WRAP] = FLAG("scope_wrap"),
    [SETTING_SCOPE_SETTLE] = NUM("scope_settle", 0, SCOPE_SETTLES - 1),
    [SETTING_SCOPE_KEEP_FIRST] = FLAG("scope_keep_first"),
    [SETTING_SCOPE_DECAY] = NUM("scope_decay", 0, SCOPE_DECAYS - 1),
    [SETTING_SCOPE_RANGE] = NUM("scope_range", 0, SCOPE_RANGES - 1),
    [SETTING_FOX_VOLUME] = NUM("fox_volume", 0, FOX_VOLUMES - 1),
    [SETTING_FOX_TOP] = NUM("fox_top", 0, FOX_TOPS - 1),
    [SETTING_FOX_PERIOD] = NUM("fox_period", 0, FOX_PERIODS - 1),
    [SETTING_M17_DEVIATION_HZ] =
        NUM("m17_deviation_hz", DEVIATION_MIN_HZ, DEVIATION_MAX_HZ),
    [SETTING_YSF_DEVIATION_HZ] =
        NUM("ysf_deviation_hz", DEVIATION_MIN_HZ, DEVIATION_MAX_HZ),
    [SETTING_DMR_DEVIATION_HZ] =
        NUM("dmr_deviation_hz", DEVIATION_MIN_HZ, DEVIATION_MAX_HZ),
    [SETTING_CHIP_PATH] = FLAG("chip_path"),
    [SETTING_CHIP_RX_INV_VHF] = FLAG("chip_rx_invert_vhf"),
    [SETTING_CHIP_RX_INV_UHF] = FLAG("chip_rx_invert_uhf"),
    [SETTING_CHIP_TX_INVERT] = FLAG("chip_tx_invert"),
    [SETTING_CHIP_RX_GAIN] =
        NUM("chip_rx_gain", CHIP_RX_GAIN_MIN, CHIP_RX_GAIN_MAX),
    [SETTING_CHIP_IDLE] = NUM("chip_idle", CHIP_IDLE_ALTERNATE, 3),
    [SETTING_CHIP_DIBITS] = NUM("chip_dibits", CHIP_DIBITS_ETSI, 3),
    [SETTING_CHIP_TIMEOUT] = NUM("chip_timeout", CHIP_TIMEOUT_200MS, 3),
    [SETTING_SCAN_RESUME] =
        NUM("scan_resume", SCAN_RESUME_CARRIER, SCAN_RESUME_NEVER),
    [SETTING_SCAN_PTT] = NUM("scan_ptt", SCAN_PTT_JUMP, SCAN_PTT_STAY),
    [SETTING_SCAN_PRIORITY_ON_STOP] = FLAG("scan_priority_on_stop"),
    [SETTING_SCAN_HANG] =
        NUM("scan_hang_100ms", SCAN_HANG_MIN_MS / UNIT_100MS,
            SCAN_HANG_MAX_MS / UNIT_100MS),
    [SETTING_SCAN_DWELL] =
        NUM("scan_dwell_100ms", SCAN_DWELL_MIN_MS / UNIT_100MS,
            SCAN_DWELL_MAX_MS / UNIT_100MS),
    [SETTING_SCAN_LOWER] = UNUM("scan_lower_hz", UINT32_MAX),
    [SETTING_SCAN_UPPER] = UNUM("scan_upper_hz", UINT32_MAX),
    [SETTING_SCAN_PRIORITY] = NUM("scan_priority", 0, UINT16_MAX),
    [SETTING_SCAN_PRIORITY_TIME] =
        NUM("scan_priority_time_s", SCAN_PRIORITY_MIN_S, SCAN_PRIORITY_MAX_S),
    [SETTING_SCAN_SKIP] =
        RAW("scan_skip", FIELD_SIZE(scanSkip), 0),
    [SETTING_SCAN_GUARD] =
        NUM("scan_guard_10ms", SCAN_GUARD_MIN_MS / UNIT_10MS,
            SCAN_GUARD_MAX_MS / UNIT_10MS),
    [SETTING_SCAN_LISTEN_FM] =
        NUM("scan_listen_fm_10ms", SCAN_LISTEN_MIN_MS / UNIT_10MS,
            SCAN_LISTEN_MAX_MS / UNIT_10MS),
    [SETTING_SCAN_LISTEN_TONE] =
        NUM("scan_listen_tone_10ms", SCAN_LISTEN_MIN_MS / UNIT_10MS,
            SCAN_LISTEN_MAX_MS / UNIT_10MS),
    [SETTING_SCAN_LISTEN_DMR] =
        NUM("scan_listen_dmr_10ms", SCAN_LISTEN_MIN_MS / UNIT_10MS,
            SCAN_LISTEN_MAX_MS / UNIT_10MS),
    [SETTING_SCAN_LISTEN_M17] =
        NUM("scan_listen_m17_10ms", SCAN_LISTEN_MIN_MS / UNIT_10MS,
            SCAN_LISTEN_MAX_MS / UNIT_10MS),
    [SETTING_SCAN_LISTEN_YSF] =
        NUM("scan_listen_ysf_10ms", SCAN_LISTEN_MIN_MS / UNIT_10MS,
            SCAN_LISTEN_MAX_MS / UNIT_10MS),
    [SETTING_DUAL_WATCH] = FLAG("dual_watch"),
    [SETTING_DUAL_MODE] = NUM("dual_mode", DUAL_SWITCH, DUAL_STAY),
    [SETTING_DUAL_QUIET] =
        NUM("dual_quiet_100ms", DUAL_QUIET_MIN_MS / UNIT_100MS,
            DUAL_QUIET_MAX_MS / UNIT_100MS),
    [SETTING_DUAL_INTERVAL] =
        NUM("dual_interval_100ms", DUAL_INTERVAL_MIN_MS / UNIT_100MS,
            DUAL_INTERVAL_MAX_MS / UNIT_100MS),
    [SETTING_DUAL_VFO_B] =
        RAW("dual_vfo_b", sizeof(channel_t), SETTING_READ_ONLY),
    [SETTING_DUAL_HANG] =
        NUM("dual_hang_100ms", DUAL_HANG_MIN_MS / UNIT_100MS,
            DUAL_HANG_MAX_MS / UNIT_100MS),
    [SETTING_DUAL_GUARD] =
        NUM("dual_guard_10ms", DUAL_GUARD_MIN_MS / UNIT_10MS,
            DUAL_GUARD_MAX_MS / UNIT_10MS),
    [SETTING_DUAL_ALERT] =
        NUM("dual_alert", DUAL_ALERT_ONCE, DUAL_ALERT_NEVER),
    [SETTING_DUAL_PTT] = NUM("dual_ptt", DUAL_PTT_SHOWN, DUAL_PTT_HEARD),
    [SETTING_LOG_FLUSH_RX] = NUM("log_flush_rx", 0, LOG_FLUSH_RX_COUNT - 1),
    [SETTING_LOG_PERIOD] = NUM("log_period", 0, LOG_PERIOD_COUNT - 1),
    [SETTING_LOG_LEVEL] = NUM("log_level", LOG_LEVEL_ERROR, LOG_LEVEL_DEBUG),
    [SETTING_LOG_RING] =
        { .name = "log_ring", .max = LOG_RING_COUNT - 1, .step = 1,
          .type = SETTING_INT, .flags = SETTING_BOOT },
    [SETTING_FM_MIC_GAIN] =
        STEP("fm_mic_gain_db", FM_MIC_GAIN_MIN, FM_MIC_GAIN_MAX,
             FM_MIC_GAIN_STEP),
    [SETTING_DMR_MIC_GAIN] = NUM("dmr_mic_gain", 0, DMR_MIC_GAIN_MAX),
    [SETTING_DMR_TX_SHIFT] =
        NUM("dmr_tx_shift_100hz", -DMR_TX_SHIFT_MAX, DMR_TX_SHIFT_MAX),
    [SETTING_POCSAG_TX_SHIFT] =
        NUM("pocsag_tx_shift_100hz", -POCSAG_TX_SHIFT_MAX, POCSAG_TX_SHIFT_MAX),
    [SETTING_YSF_PREAMBLE] =
        NUM("ysf_preamble", YSF_PREAMBLE_MIN, YSF_PREAMBLE_MAX),
    [SETTING_SQL_HYSTERESIS] = NUM("sql_hysteresis", 0, SQL_HYSTERESIS_MAX),
    [SETTING_TONE_TAIL_DCS] =
        NUM("tone_tail_dcs", TONE_TAIL_DCS_TURN_OFF, TONE_TAIL_DCS_NO_CODE),
    [SETTING_SMETER_SCALE] = NUM("smeter_scale", 0, 1),
    [SETTING_LONG_PRESS] = NUM("long_press", LONG_PRESS_500, LONG_PRESS_1500),
    [SETTING_USB_FILES_EXIT] = FLAG("usb_files_exit"),
    [SETTING_BANDPLAN_REGION] = NUM("bandplan_region", 0,
                                    BANDPLAN_REGIONS - 1),
    [SETTING_SHIFT_AUTO] = FLAG("shift_auto"),
    [SETTING_EVENT_LOG] = FLAG("event_log"),
    [SETTING_TX_STATUS] = FLAG("tx_status"),
    [SETTING_TX_TIMER] = NUM("tx_timer", 0, TX_TIMER_CHOICES_COUNT - 1),
    [SETTING_M17_CMD_SEND] = FLAG("m17_cmd_send"),
    [SETTING_M17_CMD_LENGTH] = NUM("m17_cmd_length", 0, M17_CMD_LENGTHS - 1),
    [SETTING_M17_BUSY_WAIT] = NUM("m17_busy_wait", 0, M17_BUSY_WAITS - 1),
    [SETTING_SSTV_SAVE] = NUM("sstv_save", 0, SSTV_SAVE_MODES - 1),
    [SETTING_SSTV_KEEP] = NUM("sstv_keep", 0, SSTV_SAVE_KEEPS - 1),
    [SETTING_SCREENSHOT_KEY] = NUM("screenshot_key", 0, SCREENSHOT_KEYS - 1),
    [SETTING_CSV_MERGE] = FLAG("csv_merge"),
    [SETTING_MENU_MEMORY] = FLAG("menu_memory"),
    [SETTING_TEXT_SCROLL] = NUM("text_scroll", 0, TEXT_SCROLLS - 1),
    [SETTING_SQL_STEP] = NUM("sql_step", 0, SQL_STEPS - 1),
    [SETTING_SQL_AUTO_MARGIN] = NUM("sql_auto_margin", 0, SQL_MARGINS - 1),
    [SETTING_REC_AUTO] = NUM("rec_auto", 0, REC_DIRS - 1),
    [SETTING_REC_FM] = FLAG("rec_fm"),
    [SETTING_REC_M17] = FLAG("rec_m17"),
    [SETTING_REC_DMR] = FLAG("rec_dmr"),
    [SETTING_REC_MANUAL_DIR] = NUM("rec_manual_dir", REC_DIR_RX, REC_DIRS - 1),
    [SETTING_REC_FM_FORMAT] = NUM("rec_fm_format", 0, REC_CHOICES - 1),
    [SETTING_REC_MEMO_FORMAT] = NUM("rec_memo_format", 0, REC_CHOICES - 1),
    [SETTING_REC_FM_TX] = FLAG("rec_fm_tx"),
    [SETTING_REC_RX_STOPS_PLAY] = FLAG("rec_rx_stops_play"),
    [SETTING_REC_COMMIT] = NUM("rec_commit", 0, REC_COMMITS - 1),
    [SETTING_REC_HANG] = NUM("rec_hang", 0, REC_HANGS - 1),
    [SETTING_REC_MIN_FREE] = NUM("rec_min_free", 0, REC_MIN_FREES - 1),
    [SETTING_TX_LOW_TRIM] = NUM("tx_low_trim", TX_LOW_TRIM_MIN, TX_LOW_TRIM_MAX),
    [SETTING_KEY_F1] = NUM("key_f1", 0, KEY_ACTIONS - 1),
    [SETTING_KEY_F1_LONG] = NUM("key_f1_long", 0, KEY_ACTIONS - 1),
    [SETTING_GPS_FORMAT] = NUM("gps_format", 0, GPS_FORMATS - 1),
    [SETTING_GPS_TRIP_TO] = FLAG("gps_trip_to"),
    [SETTING_BATTERY_TRIM] = NUM("battery_trim", BATTERY_TRIM_MIN, BATTERY_TRIM_MAX),
    [SETTING_SCOPE_PEAKS_OFF] = FLAG("scope_peaks_off"),
    [SETTING_USB_SOUND] = NUM("usb_sound", 0, USB_SOUND_MODES - 1),
    [SETTING_TOT_ALERT] = NUM("tot_alert", 0, TOT_ALERTS - 1),
    [SETTING_TX_TIMER_END] = FLAG("tx_timer_end"),
    [SETTING_PTT_TOGGLE] = FLAG("ptt_toggle"),
    [SETTING_TONE_SEARCH_TX] = FLAG("tone_search_tx"),
    [SETTING_APRS_DIGI] = NUM("aprs_digi", 0, APRS_DIGI_MODES - 1),
    [SETTING_SQL_MODE] = NUM("sql_mode", 0, SQL_MODES - 1),
    [SETTING_NOISE_SQL] = NUM("noise_sql", NOISE_SQL_LEVEL_MIN,
                              NOISE_SQL_LEVEL_MAX),
    [SETTING_GPX_LOG] = NUM("gpx_log", 0, GPX_LOG_MODES - 1),
    [SETTING_USB_SOUND_TX] = NUM("usb_sound_tx", 0, USB_TX_MODES - 1),
    [SETTING_HOME_SCREEN] = NUM("home_screen", 0, HOME_SCREENS - 1),
    [SETTING_BOOT_SCREEN] = NUM("boot_screen", 0, BOOT_SCREENS - 1),
    [SETTING_THEME] = NUM("theme", 0, THEME_COUNT - 1),
    [SETTING_THEME_BACKGROUND] = NUM("theme_background", 0, PALETTE_COLORS - 1),
    [SETTING_THEME_TEXT] = NUM("theme_text", 0, PALETTE_COLORS - 1),
    [SETTING_THEME_DIM] = NUM("theme_dim", 0, PALETTE_COLORS - 1),
    [SETTING_THEME_ACCENT] = NUM("theme_accent", 0, PALETTE_COLORS - 1),
    [SETTING_THEME_HIGHLIGHT] = NUM("theme_highlight", 0, PALETTE_COLORS - 1),
    [SETTING_THEME_WARNING] = NUM("theme_warning", 0, PALETTE_COLORS - 1),
    [SETTING_THEME_BAR] = NUM("theme_bar", 0, PALETTE_COLORS - 1),
    [SETTING_THEME_GOOD] = NUM("theme_good", 0, PALETTE_COLORS - 1),
    [SETTING_THEME_GRID] = NUM("theme_grid", 0, PALETTE_COLORS - 1),
    [SETTING_POCSAG_RIC_FILTER] = NUM("pocsag_ric_filter", 0,
                                      POCSAG_RIC_FILTERS - 1),
    [SETTING_KISS_TX] = FLAG("kiss_tx"),
    [SETTING_KISS_SERIAL] = FLAG("kiss_serial"),
    [SETTING_GAMES_RADIO] = FLAG("games_radio"),
    [SETTING_DMR_ALIAS_TX] = FLAG("dmr_alias_tx"),
    [SETTING_DMR_RADIO_CHECK_REPLY] = FLAG("dmr_radio_check_reply"),
    [SETTING_DMR_CALL_ALERT_ACK] = FLAG("dmr_call_alert_ack"),
    [SETTING_DMR_EMERGENCY] = NUM("dmr_emergency", 0, DMR_EMERGENCY_MODES - 1),
    [SETTING_DMR_CC_FINDER] = FLAG("dmr_cc_finder"),
    [SETTING_MESH_RELAY] = FLAG("mesh_relay"),
    [SETTING_MESH_ACK] = FLAG("mesh_ack"),
    [SETTING_MESH_TTL] = NUM("mesh_ttl", 1, MESH_TTL_MAX),
    [SETTING_AUDIO_RATE] = NUM("audio_rate", 0, AUDIO_RATES_OFFERED - 1),
    [SETTING_FILE_RX] = FLAG("file_rx"),
    [SETTING_SHARE_SPARE] = NUM("share_spare", 0, SHARE_SPARE_NUM - 1),
    [SETTING_PTT_TEXT] = NUM("ptt_text", 0, PTT_TEXT_MODES - 1),
    [SETTING_SSTV_TX_MODE] = NUM("sstv_tx_mode", 0, SSTV_MODES - 1),
    [SETTING_REC_WAV_FORMAT] = NUM("rec_wav_format", 0, REC_WAV_FORMATS - 1),
    [SETTING_USB_SOUND_SPK] = FLAG("usb_sound_spk"),
    [SETTING_USB_SOUND_48K] = FLAG("usb_sound_48k"),
    [SETTING_POCSAG_SAVE] = FLAG("pocsag_save"),
    [SETTING_VOLUME_LOCK] = NUM("volume_lock", 0, UINT8_MAX),
    [SETTING_ROGER_BEEP] = NUM("roger_beep", 0, ROGER_BEEP_COUNT - 1),
    [SETTING_SELCALL_STD] = NUM("selcall_std", 0, SELCALL_COUNT - 1),
    [SETTING_SELCALL_WHEN] = NUM("selcall_when", SELCALL_AT_PRESS,
                                 SELCALL_AT_NEVER),
    [SETTING_SELCALL_ID] = { .name = "selcall_id",
                             .min = SELCALL_DIGITS,
                             .max = FIELD_SIZE(selcallId),
                             .type = SETTING_STRING,
                             .flags = SETTING_DIGITS },
    [SETTING_TONE_SEARCH_KIND] = NUM("tone_search_kind", TONE_SEARCH_ALL,
                                     TONE_SEARCH_DCS),
    [SETTING_PIN] = { .name = "pin",
                      .min = SETTINGS_PIN_MIN,
                      .max = FIELD_SIZE(pin),
                      .type = SETTING_STRING,
                      .flags = SETTING_DIGITS | SETTING_SECRET },
    [SETTING_BLACKOUT] = NUM("blackout", BLACKOUT_OFF, BLACKOUT_ALL),
    [SETTING_AUTO_LOCK] = NUM("auto_lock", 0, AUTO_LOCK_NUM - 1),
    [SETTING_LOCK_PTT] = FLAG("lock_ptt"),
    [SETTING_VOX_HANG] = NUM("vox_hang", 0, VOX_HANG_NUM - 1),
    [SETTING_USB_VOX_HANG] = NUM("usb_vox_hang", 1, USB_SOUND_VOX_HANG_MAX),
    [SETTING_SCAN_DELETE] = NUM("scan_delete", SCAN_DELETE_SCAN,
                                SCAN_DELETE_POWER),
    [SETTING_SCOPE_CAPTURE] = NUM("scope_capture", 0, SCOPE_CAPTURE_MAX),
    [SETTING_SCAN_LIST_OFF] = FLAG("scan_list_off"),
    [SETTING_GPS_SURVEY] = NUM("gps_survey", 0, GPS_SURVEY_MODES - 1),
    [SETTING_DMR_DATA_ACK] = FLAG("dmr_data_ack"),
    [SETTING_DMR_PING_REPLY] = FLAG("dmr_ping_reply"),
    [SETTING_DMR_REPLY] = NUM("dmr_reply", 0, DMR_REPLY_NUM - 1),
    [SETTING_DMR_ADMIT] = NUM("dmr_admit", 0, DMR_ADMIT_NUM - 1),
    [SETTING_DMR_TONES] = NUM("dmr_tones", 0, DMR_TONES_NUM - 1),
    [SETTING_FM_ADMIT] = NUM("fm_admit", 0, FM_ADMIT_NUM - 1),
    [SETTING_BATTERY_WARN] = FLAG("battery_warn"),
    [SETTING_STANDBY] = NUM("standby", 0, STANDBY_MODE_NUM - 1),
    [SETTING_STANDBY_TIME] = NUM("standby_time", 0, STANDBY_TIME_NUM - 1),
    [SETTING_STANDBY_TX] = NUM("standby_tx", 0, STANDBY_TX_NUM - 1),
    [SETTING_M17_SPEED] = NUM("m17_speed", 0, M17_SPEED_AUTO),
    [SETTING_M17_PREAMBLE] = NUM("m17_preamble", 0, M17_PREAMBLE_NUM - 1),
    [SETTING_USB_NET_TX] = NUM("usb_net_tx", 0, NETBRIDGE_TX_NUM - 1),
    [SETTING_DMR_UDP_COMPRESS] =
        NUM("dmr_udp_compress", 0, DMR_UDP_COMPRESS_NUM - 1),
    [SETTING_SELCALL_RX] = FLAG("selcall_rx"),
    [SETTING_FM_DATA_ID] = NUM("fm_data_id", 0, FM_DATA_ID_NUM - 1),
    [SETTING_MDC_TX] = NUM("mdc_tx", 0, MDC_TX_NUM - 1),
    [SETTING_MDC_ID] = { .name = "mdc_id",
                         .min = MDC_ID_DIGITS,
                         .max = FIELD_SIZE(mdcId),
                         .type = SETTING_STRING,
                         .flags = SETTING_DIGITS },
    [SETTING_MDC_DELAY] = NUM("mdc_delay", 0, MDC_DELAY_NUM - 1),
    [SETTING_SCRIPT_TX] = NUM("script_tx", 0, 1),
    [SETTING_SCRIPT_BOOT] = NUM("script_boot", 0, 1),
    [SETTING_SCRIPT_TX_TIME] = NUM("script_tx_time", 0, SCRIPT_TX_TIMES - 1),
    [SETTING_SCRIPT_TX_SHARE] = NUM("script_tx_share", 0, SCRIPT_TX_SHARES - 1),
    [SETTING_SCRIPT_TX_LOW] = UNUM("script_tx_low_hz", UINT32_MAX),
    [SETTING_SCRIPT_TX_HIGH] = UNUM("script_tx_high_hz", UINT32_MAX),
    [SETTING_RX_SAVE] = NUM("rx_save", 0, RX_SAVE_NUM - 1),
    [SETTING_RX_SAVE_SLEEP] = NUM("rx_save_sleep", 0, RX_SAVE_SLEEP_NUM - 1),
    [SETTING_NET_SERVICES] = NUM("net_services", 0, NET_SERVICES_NUM - 1),
    [SETTING_NET_CHANGE] = FLAG("net_change"),
    [SETTING_NET_PASSWORD] = { .name = "net_password",
                               .min = SETTINGS_NET_PASSWORD_MIN,
                               .max = FIELD_SIZE(netPassword),
                               .type = SETTING_STRING,
                               .flags = SETTING_SECRET },
    [SETTING_NET_PAGE(NET_PAGE_POSITION)] = FLAG("net_page_position"),
    [SETTING_NET_PAGE(NET_PAGE_MESSAGES)] = FLAG("net_page_messages"),
    [SETTING_NET_PAGE(NET_PAGE_CALLS)] = FLAG("net_page_calls"),
    [SETTING_NET_PAGE(NET_PAGE_LOG)] = FLAG("net_page_log"),
    [SETTING_NET_PAGE(NET_PAGE_CONTACTS)] = FLAG("net_page_contacts"),
    [SETTING_NET_PAGE(NET_PAGE_CHANNELS)] = FLAG("net_page_channels"),
    [SETTING_NET_PAGE(NET_PAGE_RECORDINGS)] = FLAG("net_page_recordings"),
    [SETTING_NET_PAGE(NET_PAGE_PICTURES)] = FLAG("net_page_pictures"),
    [SETTING_NET_PAGE(NET_PAGE_DETAILS)] = FLAG("net_page_details"),
    [SETTING_NET_PAGE(NET_PAGE_SCRIPTS)] = FLAG("net_page_scripts"),
    [SETTING_NET_PAGE(NET_PAGE_WWW)] = FLAG("net_page_www"),
    [SETTING_NET_PAGE(NET_PAGE_BOARD)] = FLAG("net_page_board"),
    [SETTING_NET_PAGE(NET_PAGE_CONFIG)] = FLAG("net_page_config"),
    [SETTING_NET_PAGE(NET_PAGE_RUN)] = FLAG("net_page_run"),
    [SETTING_NET_PAGE(NET_PAGE_FILES)] = FLAG("net_page_files"),
    [SETTING_NET_AIR] = FLAG("net_air"),
    [SETTING_NET_AIR_CHANGE] = FLAG("net_air_change"),
    [SETTING_NET_AIR_HOSTLINK] = FLAG("net_air_hostlink"),
    [SETTING_NET_AIR_ERRORS] = FLAG("net_air_errors"),
    [SETTING_NET_AIR_KNOWN] = FLAG("net_air_contacts"),
    [SETTING_NET_AIR_TIME] = NUM("net_air_time", 0, SCRIPT_TX_TIMES - 1),
    [SETTING_NET_AIR_SHARE] = NUM("net_air_share", 0, SCRIPT_TX_SHARES - 1),
    [SETTING_NET_ADDRESS] = NUM("net_address", 0, NET_ADDRESS_NUM - 1),
    [SETTING_NET_IP] = { .name = "net_ip",
                         .min = SETTINGS_NET_IP_MIN,
                         .max = FIELD_SIZE(netIp),
                         .type = SETTING_STRING },
    [SETTING_APRS_FEC] = NUM("aprs_fec", 0, APRS_FEC_NUM - 1),
    [SETTING_SAME_RX] = NUM("same_rx", 0, SAME_RX_NUM - 1),
    [SETTING_SAT_DOPPLER] = NUM("sat_doppler", 0, SAT_DOPPLER_NUM - 1),
    [SETTING_SAT_MIN_ELEVATION] = NUM("sat_min_elevation", 0, SAT_MIN_ELEVATION_MAX),
    [SETTING_RADAR_COURSE_UP] = FLAG("radar_course_up"),
    [SETTING_GPS_FIXED] = FLAG("gps_fixed"),
    [SETTING_GPS_FIXED_SEND] = FLAG("gps_fixed_send"),
    [SETTING_GPS_FIXED_LAT] = NUM("gps_fixed_lat", -90000000, 90000000),
    [SETTING_GPS_FIXED_LON] = NUM("gps_fixed_lon", -180000000, 180000000),
    [SETTING_REC_MISSED] = NUM("rec_missed", 0, MISSED_NUM - 1),
    [SETTING_CW_TRAIN_SPEED] = NUM("cw_train_speed", 0, MORSE_SPEED_NUM - 1),
    [SETTING_CW_TRAIN_LESSON] = NUM("cw_train_lesson", 1, MORSE_LESSONS),
    [SETTING_DMR_PREAMBLE] = NUM("dmr_preamble", 0, 7),
    [SETTING_DTMF_KEYS] = NUM("dtmf_keys", 0, DTMF_KEYS_NUM - 1),
    [SETTING_FREQ_TRIM] = NUM("freq_trim", -FREQ_TRIM_MAX, FREQ_TRIM_MAX),
    [SETTING_STANDBY_START] = NUM("standby_start", 0, STANDBY_START_NUM - 1),
    [SETTING_STANDBY_PIN] = NUM("standby_pin", 0, 1),
    [SETTING_APRS_BEACON] = NUM("aprs_beacon", 0, APRS_BEACON_NUM - 1),
    [SETTING_APRS_MOVE] = NUM("aprs_move", 0, APRS_MOVE_NUM - 1),
    [SETTING_APRS_ACK] = NUM("aprs_ack", 0, 1),
    [SETTING_APRS_PATH] = NUM("aprs_path", 0, APRS_PATH_NUM - 1),
    [SETTING_MSG_REPEAT] = NUM("msg_repeat", 0, MSG_REPEAT_NUM - 1),
    [SETTING_DMR_ROAM] = NUM("dmr_roam", 0, DMR_ROAM_NUM - 1),
    [SETTING_DMR_ROAM_WAKE] = NUM("dmr_roam_wake", 0, 1),
    [SETTING_DMR_POSITION_TX] = NUM("dmr_position_tx", 0, 1),
    [SETTING_DMR_VOICE_LEVEL] = NUM("dmr_voice_level", 0, VOICE_LEVEL_NUM - 1),
    [SETTING_YSF_DGID_TX] = NUM("ysf_dgid_tx", 0, YSF_DGID_MAX),
    [SETTING_YSF_DGID_RX] = NUM("ysf_dgid_rx", 0, YSF_DGID_MAX),
    [SETTING_OOK_RX] = FLAG("ook_rx"),
    [SETTING_OOK_RX_LEVEL] = NUM("ook_rx_level", 0, 9),
    [SETTING_CONVERTER_ON] = FLAG("converter_on"),
    [SETTING_CONVERTER_OFFSET] = NUM("converter_offset", -CONVERTER_OFFSET_MAX, CONVERTER_OFFSET_MAX),
    [SETTING_CONVERTER_TX] = FLAG("converter_tx"),
    [SETTING_RX_BASS] = NUM("rx_bass", -RX_EQ_STEPS, RX_EQ_STEPS),
    [SETTING_RX_MID] = NUM("rx_mid", -RX_EQ_STEPS, RX_EQ_STEPS),
    [SETTING_RX_TREBLE] = NUM("rx_treble", -RX_EQ_STEPS, RX_EQ_STEPS),
    [SETTING_RX_NOTCH] = NUM("rx_notch", 0, RX_NOTCH_NUM - 1),
    [SETTING_RX_NOTCH_HZ] = STEP("rx_notch_hz", RX_NOTCH_HZ_MIN, RX_NOTCH_HZ_MAX, RX_NOTCH_HZ_STEP),
    [SETTING_PARROT] = NUM("parrot", 0, RELAY_MODES - 1),
    [SETTING_PARROT_PAUSE] = NUM("parrot_pause", 0, PARROT_PAUSES - 1),
    [SETTING_PARROT_ID] = FLAG("parrot_id"),
    [SETTING_RELAY_TIME] = NUM("relay_time", 0, SCRIPT_TX_TIMES - 1),
    [SETTING_RELAY_SHARE] = NUM("relay_share", 0, SCRIPT_TX_SHARES - 1),
    [SETTING_GATEWAY] = NUM("gateway", 0, RELAY_MODES - 1),
    [SETTING_GATEWAY_CHANNEL] = NUM("gateway_channel", 0, 9999),
    [SETTING_REMOTE_STATUS] = NUM("remote_status", 0, REMOTE_STATUS_NUM - 1),
    [SETTING_MSG_ENCRYPT] = FLAG("msg_encrypt"),
    [SETTING_NET_DNS] = { .name = "net_dns",
                          .max = FIELD_SIZE(netDns),
                          .type = SETTING_STRING },
    [SETTING_NET_WAY] = NUM("net_way", 0, NET_WAY_NUM - 1),
    [SETTING_NET_SHELL] = NUM("net_shell", 0, NET_SHELL_NUM - 1),
    [SETTING_NET_CHAT] = FLAG("net_chat"),
    [SETTING_SCHEDULE_ALERT] = NUM("schedule_alert", 0, SCHEDULE_ALERT_NUM - 1),
    [SETTING_SCHEDULE_TUNE] = FLAG("schedule_tune"),
    [SETTING_NET_AIR_USB] = NUM("net_air_usb", 0, NET_AIR_USB_NUM - 1),
    [SETTING_NET_AIR_ID] = UNUM("net_air_id", DMR_ID_MAX),
    [SETTING_TX_IN_MENUS] = FLAG("tx_in_menus"),
    [SETTING_TX_OWN] = NUM("tx_own", 0, TX_OWN_NUM - 1),
    [SETTING_DTMF_RX] = NUM("dtmf_rx", 0, 1),
    [SETTING_CODE_SQL] = NUM("code_sql", 0, CODE_SQL_NUM - 1),
    [SETTING_CODE_SQL_HOLD] = NUM("code_sql_hold", 0, CODE_SQL_HOLD_NUM - 1),
    [SETTING_CODE_SQL_BEEP] = NUM("code_sql_beep", 0, 1),
    [SETTING_DTMF_CODE] = TEXT("dtmf_code", FIELD_SIZE(dtmfCode)),
    [SETTING_APRS_SMART] = NUM("aprs_smart", 0, APRS_SMART_NUM - 1),
    [SETTING_APRS_SLOW] = NUM("aprs_slow", 0, APRS_SLOW_NUM - 1),
    [SETTING_APRS_FAST] = NUM("aprs_fast", 0, APRS_FAST_NUM - 1),
    [SETTING_APRS_DECAY] = FLAG("aprs_decay"),
    [SETTING_APRS_SYMBOL] = { .name = "aprs_symbol",
                              .min = FIELD_SIZE(aprsSymbol) - 1,
                              .max = FIELD_SIZE(aprsSymbol),
                              .type = SETTING_STRING },
    [SETTING_APRS_COMMENT] = TEXT("aprs_comment", FIELD_SIZE(aprsComment)),
    [SETTING_APRS_DATA] = NUM("aprs_data", 0, APRS_DATA_NUM - 1),
    [SETTING_APRS_SSID] = NUM("aprs_ssid", 0, 16),
    [SETTING_APRS_FREQUENCY] = UNUM("aprs_frequency", UINT32_MAX),
    [SETTING_APRS_POWER] = NUM("aprs_power", 0, TX_POWER_LEVEL_COUNT),
    [SETTING_APRS_WIDE] = FLAG("aprs_wide"),
    [SETTING_CHANNEL_DIGITS] = NUM("channel_digits", 0, CHANNEL_DIGITS_NUM - 1),
    [SETTING_NET_PAGE(NET_PAGE_APRS)] = FLAG("net_page_aprs"),
    [SETTING_NET_PAGE(NET_PAGE_POCSAG)] = FLAG("net_page_pocsag"),
    [SETTING_NET_PAGE(NET_PAGE_SENSORS)] = FLAG("net_page_sensors"),
    [SETTING_NET_PAGE(NET_PAGE_SONDE)] = FLAG("net_page_sonde"),
    [SETTING_NET_PAGE(NET_PAGE_WARNINGS)] = FLAG("net_page_warnings"),
    [SETTING_NET_PAGE(NET_PAGE_SIGNAL)] = FLAG("net_page_signal"),
    [SETTING_NET_PAGE(NET_PAGE_SATELLITES)] = FLAG("net_page_satellites"),
    [SETTING_NET_PAGE(NET_PAGE_CHAT)] = FLAG("net_page_chat"),
    [SETTING_NET_PAGE(NET_PAGE_GAMES)] = FLAG("net_page_games"),
    [SETTING_NET_PAGE(NET_PAGE_ABOUT)] = FLAG("net_page_about"),
    [SETTING_NET_WRITE] = NUM("net_write", 0, NET_WRITE_NUM - 1),
    [SETTING_NET_AIR_WRITE] = NUM("net_air_write", 0, NET_WRITE_NUM - 1),
    [SETTING_NXDN_RATE] = NUM("nxdn_rate", 0, 1),
    [SETTING_NXDN_RX_RAN] = NUM("nxdn_rx_ran", 0, NXDN_RAN_MAX),
    [SETTING_NXDN_TX_RAN] = NUM("nxdn_tx_ran", 0, NXDN_RAN_MAX),
    [SETTING_NXDN_ID] = NUM("nxdn_id", 0, NXDN_ID_MAX),
    [SETTING_NXDN_DEST] = NUM("nxdn_dest", 1, NXDN_ID_ALL),
    [SETTING_NXDN_PRIVATE] = NUM("nxdn_private", 0, 1),
    [SETTING_DSTAR_TX] = NUM("dstar_tx", 0, 1),
    [SETTING_DSTAR_SUFFIX] = TEXT("dstar_suffix", FIELD_SIZE(dstarSuffix)),
    [SETTING_DSTAR_UR] = TEXT("dstar_ur", FIELD_SIZE(dstarUr)),
    [SETTING_DSTAR_RPT1] = TEXT("dstar_rpt1", FIELD_SIZE(dstarRpt1)),
    [SETTING_DSTAR_RPT2] = TEXT("dstar_rpt2", FIELD_SIZE(dstarRpt2)),
    [SETTING_DSTAR_TEXT] = TEXT("dstar_text", FIELD_SIZE(dstarText)),
    [SETTING_MARINE_RX] = NUM("marine_rx", 0, MARINE_RX_NUM - 1),
    [SETTING_PAGER_RX] = NUM("pager_rx", 0, PAGER_RX_NUM - 1),
    [SETTING_OVER_REPORT] = NUM("over_report", 0, OVER_REPORT_NUM - 1),
    [SETTING_ROLL_QUIET] = NUM("roll_quiet", 0, ROLL_QUIET_NUM - 1),
    [SETTING_DUAL_LIST] = NUM("dual_list", 0, UINT8_MAX),
    [SETTING_DUAL_ROUND] = NUM("dual_round", 0, 1),
    [SETTING_SHORTCUTS] = NUM("shortcuts", 0, SHORTCUT_USE_NUM - 1),
    [SETTING_ZONE_AUTO] = NUM("zone_auto", 0, ZONE_AUTO_NUM - 1),
};
// clang-format on

static bool isNumber(const struct settingInfo *info)
{
    return (info->type == SETTING_INT) || (info->type == SETTING_UINT);
}

/*
 * 0, for none, or a frequency inside a band.
 */
static bool frequencyOk(const int64_t freq)
{
    const hwInfo_t *hw = platform_getHwInfo();

    if (freq == 0)
        return true;

    const bool vhf = hw->vhf_band && (freq >= (int64_t)hw->vhf_minFreq * MHZ)
                  && (freq < (int64_t)hw->vhf_maxFreq * MHZ);
    const bool uhf = hw->uhf_band && (freq >= (int64_t)hw->uhf_minFreq * MHZ)
                  && (freq < (int64_t)hw->uhf_maxFreq * MHZ);
    return vhf || uhf;
}

/*
 * Checks a plain range does not express.
 */
static bool valueOk(const uint16_t id, const int64_t value)
{
    switch (id) {
        case SETTING_POCSAG_BAUD:
            return (value == 512) || (value == 1200) || (value == 2400);
        case SETTING_SCAN_LOWER:
        case SETTING_SCAN_UPPER:
        case SETTING_APRS_FREQUENCY:
            return frequencyOk(value);
        default:
            return true;
    }
}

static bool inRange(const struct settingInfo *info, const int64_t value)
{
    int64_t min = info->min;
    int64_t max = info->max;

    if (info->type == SETTING_UINT) {
        min = (uint32_t)info->min;
        max = (uint32_t)info->max;
    }

    return (value >= min) && (value <= max)
        && (((value - min) % info->step) == 0);
}

/*
 * Profile of an OOK setting id; the fields are reached through the array,
 * since settings_t is packed.
 */
static size_t ookIndex(const uint16_t id)
{
    return (id - SETTING_OOK1_NAME) / OOK_FIELDS;
}

static int64_t ookGet(const settings_t *s, const uint16_t id)
{
    const size_t i = ookIndex(id);

    switch ((id - SETTING_OOK1_NAME) % OOK_FIELDS) {
        case SETTING_OOK1_CODE - SETTING_OOK1_NAME:
            return s->ook_profiles[i].code;
        case SETTING_OOK1_PULSE_US - SETTING_OOK1_NAME:
            return s->ook_profiles[i].pulse_us;
        case SETTING_OOK1_REPEATS - SETTING_OOK1_NAME:
            return s->ook_profiles[i].repeats;
        case SETTING_OOK1_PROTOCOL - SETTING_OOK1_NAME:
            return s->ook_profiles[i].protocol;
        case SETTING_OOK1_ARGUMENT - SETTING_OOK1_NAME:
            return s->ook_profiles[i].argument;
        case SETTING_OOK1_EXTRA - SETTING_OOK1_NAME:
            return s->ook_profiles[i].extra;
        default:
            return s->ook_profiles[i].configured;
    }
}

static void ookSet(settings_t *s, const uint16_t id, const int64_t value)
{
    const size_t i = ookIndex(id);

    switch ((id - SETTING_OOK1_NAME) % OOK_FIELDS) {
        case SETTING_OOK1_CODE - SETTING_OOK1_NAME:
            s->ook_profiles[i].code = (uint32_t)value;
            break;
        case SETTING_OOK1_PULSE_US - SETTING_OOK1_NAME:
            s->ook_profiles[i].pulse_us = (uint32_t)value;
            break;
        case SETTING_OOK1_REPEATS - SETTING_OOK1_NAME:
            s->ook_profiles[i].repeats = (uint16_t)value;
            break;
        case SETTING_OOK1_PROTOCOL - SETTING_OOK1_NAME:
            s->ook_profiles[i].protocol = (uint8_t)value;
            break;
        case SETTING_OOK1_ARGUMENT - SETTING_OOK1_NAME:
            s->ook_profiles[i].argument = (uint8_t)value;
            break;
        case SETTING_OOK1_EXTRA - SETTING_OOK1_NAME:
            s->ook_profiles[i].extra = (uint8_t)value;
            break;
        default:
            s->ook_profiles[i].configured = (value != 0);
            break;
    }
}

static int64_t getField(const settings_t *s, const uint16_t id)
{
    if (id == SETTING_TX_LOW_TRIM)
        return s->txLowTrim;
    if (id == SETTING_BATTERY_TRIM)
        return s->vbatTrim;
    if (id == SETTING_FREQ_TRIM)
        return s->freqTrim;
    if ((id >= SETTING_OOK1_NAME) && (id <= SETTING_OOK4_CONFIGURED))
        return ookGet(s, id);
    if ((id >= SETTING_SCAN_LISTEN_FM) && (id <= SETTING_SCAN_LISTEN_YSF))
        return s->scanListen[id - SETTING_SCAN_LISTEN_FM];
#ifdef CONFIG_NET_SERVICES
    if ((id >= SETTING_NET_PAGE_FIRST) && (id <= SETTING_NET_PAGE_LAST))
        return settings_netPage(s, id - SETTING_NET_PAGE_FIRST);
    if ((id >= SETTING_NET_MORE_FIRST) && (id <= SETTING_NET_MORE_LAST))
        return settings_netPage(s, id - SETTING_NET_MORE_FIRST + NET_PAGE_APRS);
#endif
    if ((id >= SETTING_THEME_BACKGROUND) && (id <= SETTING_THEME_GRID))
        return s->themeCustom[id - SETTING_THEME_BACKGROUND];

    switch (id) {
        case SETTING_BRIGHTNESS:
            return s->brightness;
        case SETTING_CONTRAST:
            return s->contrast;
        case SETTING_SQL_LEVEL:
            return s->sqlLevel;
        case SETTING_VOX_LEVEL:
            return s->voxLevel;
        case SETTING_UTC_TIMEZONE:
            return s->utc_timezone;
        case SETTING_GPS_ENABLED:
            return s->gps_enabled;
        case SETTING_DISPLAY_TIMER:
            return s->display_timer;
        case SETTING_M17_CAN:
            return s->m17_can;
        case SETTING_VP_LEVEL:
            return s->vpLevel;
        case SETTING_VP_PHONETIC:
            return s->vpPhoneticSpell;
        case SETTING_MACRO_LATCH:
            return s->macroMenuLatch;
        case SETTING_M17_CAN_RX:
            return s->m17_can_rx;
        case SETTING_BATTERY_ICON:
            return s->showBatteryIcon;
        case SETTING_GPS_SET_TIME:
            return s->gpsSetTime;
        case SETTING_DMR_ID:
            return s->dmr_id;
        case SETTING_DMR_TG_FILTER:
            return s->dmr_tgFilter;
        case SETTING_DMR_CC_ANY:
            return s->dmr_ccAny;
        case SETTING_POCSAG_RIC:
            return s->pocsag_ric;
        case SETTING_POCSAG_BAUD:
            return s->pocsag_baud;
        case SETTING_OOK_PROFILE:
            return s->ook_selected_profile;
        case SETTING_RTTY_SMS:
            return s->rtty_sms_enabled;
        case SETTING_RTTY_SMS_SOURCE:
            return s->rtty_sms_source;
        case SETTING_RTTY_SMS_DESTINATION:
            return s->rtty_sms_destination;
        case SETTING_RTTY_SMS_SEQUENCE:
            return s->rtty_sms_sequence;
        case SETTING_CW_WPM:
            return s->cw_wpm;
        case SETTING_POCSAG_OWN_RIC:
            return s->pocsag_own_ric;
        case SETTING_CW_KEYING:
            return s->cw_keying;
        case SETTING_TX_POWER_LEVEL:
            return s->masterTxPowerLevel;
        case SETTING_TX_POWER_CUSTOM:
            return s->masterTxPowerCustom;
        case SETTING_PULSE_PA_HOLD:
            return s->pulse_pa_hold;
        case SETTING_PULSE_PA_LEAD_MS:
            return s->pulse_pa_lead_ms;
        case SETTING_SQL_DBM:
            return s->sqlDbm;
        case SETTING_RSSI_OFFSET_VHF:
            return s->rssiOffsetVhf;
        case SETTING_RSSI_OFFSET_UHF:
            return s->rssiOffsetUhf;
        case SETTING_TONE_TAIL:
            return s->toneTail;
        case SETTING_TONE_TAIL_MS:
            return s->toneTailMs;
        case SETTING_SSTV_SPEAKER:
            return s->sstv_rx_speaker;
        case SETTING_SCOPE_STEP:
            return s->scopeStep;
        case SETTING_SCOPE_BINS:
            return s->scopeBins;
        case SETTING_SCOPE_WATERFALL:
            return s->scopeWaterfall;
        case SETTING_FOX_BEEP:
            return s->foxBeep;
        case SETTING_FOX_PITCH:
            return s->foxPitch;
        case SETTING_SCOPE_WRAP:
            return s->scopeWrap;
        case SETTING_SCOPE_SETTLE:
            return s->scopeSettle;
        case SETTING_SCOPE_KEEP_FIRST:
            return s->scopeKeepFirst;
        case SETTING_SCOPE_DECAY:
            return s->scopeDecay;
        case SETTING_SCOPE_RANGE:
            return s->scopeRange;
        case SETTING_FOX_VOLUME:
            return s->foxVolume;
        case SETTING_FOX_TOP:
            return s->foxTop;
        case SETTING_FOX_PERIOD:
            return s->foxPeriod;
        case SETTING_M17_DEVIATION_HZ:
            return s->m17_deviation_hz;
        case SETTING_YSF_DEVIATION_HZ:
            return s->ysf_deviation_hz;
        case SETTING_DMR_DEVIATION_HZ:
            return s->dmr_deviation_hz;
        case SETTING_CHIP_PATH:
            return s->chip_path;
        case SETTING_CHIP_RX_INV_VHF:
            return s->chip_rx_inv_vhf;
        case SETTING_CHIP_RX_INV_UHF:
            return s->chip_rx_inv_uhf;
        case SETTING_CHIP_TX_INVERT:
            return s->chip_tx_invert;
        case SETTING_CHIP_RX_GAIN:
            return s->chip_rx_gain;
        case SETTING_CHIP_IDLE:
            return s->chip_idle;
        case SETTING_CHIP_DIBITS:
            return s->chip_dibits;
        case SETTING_CHIP_TIMEOUT:
            return s->chip_timeout;
        case SETTING_SCAN_RESUME:
            return s->scanResume;
        case SETTING_SCAN_PTT:
            return s->scanPtt;
        case SETTING_SCAN_PRIORITY_ON_STOP:
            return s->scanPriorityOnStop;
        case SETTING_SCAN_HANG:
            return s->scanHang;
        case SETTING_SCAN_DWELL:
            return s->scanDwell;
        case SETTING_SCAN_LOWER:
            return s->scanLower;
        case SETTING_SCAN_UPPER:
            return s->scanUpper;
        case SETTING_SCAN_PRIORITY:
            return s->scanPriority;
        case SETTING_SCAN_PRIORITY_TIME:
            return s->scanPriorityTime;
        case SETTING_SCAN_GUARD:
            return s->scanGuard;
        case SETTING_DUAL_WATCH:
            return s->dualWatch;
        case SETTING_DUAL_MODE:
            return s->dualMode;
        case SETTING_DUAL_QUIET:
            return s->dualQuiet;
        case SETTING_DUAL_INTERVAL:
            return s->dualInterval;
        case SETTING_DUAL_HANG:
            return s->dualHang;
        case SETTING_DUAL_GUARD:
            return s->dualGuard;
        case SETTING_DUAL_ALERT:
            return s->dualAlert;
        case SETTING_DUAL_PTT:
            return s->dualPtt;
        case SETTING_LOG_FLUSH_RX:
            return s->log_flush_rx;
        case SETTING_LOG_PERIOD:
            return s->log_period;
        case SETTING_LOG_LEVEL:
            return s->log_level;
        case SETTING_LOG_RING:
            return s->log_ring;
        case SETTING_FM_MIC_GAIN:
            return s->fmMicGain;
        case SETTING_DMR_MIC_GAIN:
            return s->dmrMicGain;
        case SETTING_DMR_TX_SHIFT:
            return s->dmrTxShift;
        case SETTING_POCSAG_TX_SHIFT:
            return s->pocsagTxShift;
        case SETTING_YSF_PREAMBLE:
            return s->ysfPreamble;
        case SETTING_SQL_HYSTERESIS:
            return s->sqlHysteresis;
        case SETTING_TONE_TAIL_DCS:
            return s->toneTailDcs;
        case SETTING_SMETER_SCALE:
            return s->sMeterScale;
        case SETTING_LONG_PRESS:
            return s->longPress;
        case SETTING_USB_FILES_EXIT:
            return s->usbFilesExit;
        case SETTING_BANDPLAN_REGION:
            return s->bandplan_region;
        case SETTING_SHIFT_AUTO:
            return s->shift_auto;
        case SETTING_EVENT_LOG:
            return s->event_log;
        case SETTING_TX_STATUS:
            return s->tx_status;
        case SETTING_TX_TIMER:
            return s->tx_timer;
        case SETTING_M17_CMD_SEND:
            return s->m17CmdSend;
        case SETTING_M17_CMD_LENGTH:
            return s->m17CmdLength;
        case SETTING_M17_BUSY_WAIT:
            return s->m17BusyWait;
        case SETTING_SSTV_SAVE:
            return s->sstv_save;
        case SETTING_SSTV_KEEP:
            return s->sstv_keep;
        case SETTING_SCREENSHOT_KEY:
            return s->screenshotKey;
        case SETTING_CSV_MERGE:
            return s->csvMerge;
        case SETTING_MENU_MEMORY:
            return s->menuMemory;
        case SETTING_TEXT_SCROLL:
            return s->textScroll;
        case SETTING_SQL_STEP:
            return s->sqlStep;
        case SETTING_SQL_AUTO_MARGIN:
            return s->sqlAutoMargin;
        case SETTING_REC_AUTO:
            return s->recAuto;
        case SETTING_REC_FM:
            return s->recFm;
        case SETTING_REC_M17:
            return s->recM17;
        case SETTING_REC_DMR:
            return s->recDmr;
        case SETTING_REC_MANUAL_DIR:
            return s->recManualDir;
        case SETTING_REC_FM_FORMAT:
            return s->recFmFormat;
        case SETTING_REC_MEMO_FORMAT:
            return s->recMemoFormat;
        case SETTING_REC_FM_TX:
            return s->recFmTx;
        case SETTING_REC_RX_STOPS_PLAY:
            return s->recRxStopsPlay;
        case SETTING_REC_COMMIT:
            return s->recCommit;
        case SETTING_REC_HANG:
            return s->recHang;
        case SETTING_KEY_F1:
            return settings_keyAction(s, false);
        case SETTING_KEY_F1_LONG:
            return settings_keyAction(s, true);
        case SETTING_GPS_FORMAT:
            return s->gpsFormat;
        case SETTING_GPS_TRIP_TO:
            return s->gpsTripTo;
        case SETTING_SCOPE_PEAKS_OFF:
            return s->scopePeaksOff;
        case SETTING_USB_SOUND:
            return s->usbSound;
        case SETTING_TOT_ALERT:
            return s->totAlert;
        case SETTING_TX_TIMER_END:
            return s->txTimerEnd;
        case SETTING_PTT_TOGGLE:
            return s->pttToggle;
        case SETTING_TONE_SEARCH_TX:
            return s->toneSearchTx;
        case SETTING_APRS_DIGI:
            return s->aprsDigi;
        case SETTING_APRS_FEC:
            return s->aprsFec;
        case SETTING_SAME_RX:
            return s->sameRx;
        case SETTING_MARINE_RX:
            return s->marineRx;
        case SETTING_PAGER_RX:
            return s->pagerRx;
        case SETTING_SQL_MODE:
            return s->sqlMode;
        case SETTING_NOISE_SQL:
            return s->noiseSql;
        case SETTING_GPX_LOG:
            return s->gpxLog;
        case SETTING_GPS_SURVEY:
            return s->gpsSurvey;
        case SETTING_USB_SOUND_TX:
            return s->usbSoundTx;
        case SETTING_HOME_SCREEN:
            return s->homeScreen;
        case SETTING_BOOT_SCREEN:
            return s->bootScreen;
        case SETTING_THEME:
            return s->theme;
        case SETTING_POCSAG_RIC_FILTER:
            return s->pocsagRicFilter;
        case SETTING_KISS_TX:
            return s->kissTx;
        case SETTING_KISS_SERIAL:
            return s->kissSerial;
        case SETTING_GAMES_RADIO:
            return s->gamesRadio;
        case SETTING_DMR_ALIAS_TX:
            return s->dmrAliasTx;
        case SETTING_DMR_RADIO_CHECK_REPLY:
            return s->dmrRadioCheckReply;
        case SETTING_DMR_CALL_ALERT_ACK:
            return s->dmrCallAlertAck;
        case SETTING_DTMF_KEYS:
            return s->dtmfKeys;
        case SETTING_DMR_PREAMBLE:
            return s->dmrPreamble;
        case SETTING_DMR_DATA_ACK:
            return s->dmrDataAck;
        case SETTING_DMR_PING_REPLY:
            return s->dmrPingReply;
        case SETTING_DMR_REPLY:
            return s->dmrReply;
        case SETTING_DMR_ADMIT:
            return s->dmrAdmit;
        case SETTING_DMR_TONES:
            return s->dmrTones;
        case SETTING_FM_ADMIT:
            return s->fmAdmit;
        case SETTING_BATTERY_WARN:
            return s->batteryWarn;
        case SETTING_STANDBY:
            return s->standby;
        case SETTING_STANDBY_TIME:
            return s->standbyTime;
        case SETTING_STANDBY_TX:
            return s->standbyTx;
        case SETTING_STANDBY_START:
            return s->standbyStart;
        case SETTING_STANDBY_PIN:
            return s->standbyPin;
        case SETTING_APRS_BEACON:
            return s->aprsBeacon;
        case SETTING_APRS_MOVE:
            return s->aprsMove;
        case SETTING_APRS_ACK:
            return s->aprsAck;
        case SETTING_APRS_PATH:
            return s->aprsPath;
        case SETTING_MSG_REPEAT:
            return s->msgRepeat;
        case SETTING_DMR_ROAM:
            return s->dmrRoam;
        case SETTING_DMR_ROAM_WAKE:
            return s->dmrRoamWake;
        case SETTING_DMR_POSITION_TX:
            return s->dmrPositionTx;
        case SETTING_DMR_VOICE_LEVEL:
            return s->dmrVoiceLevel;
        case SETTING_YSF_DGID_TX:
            return s->ysfDgIdTx;
        case SETTING_YSF_DGID_RX:
            return s->ysfDgIdRx;
        case SETTING_SCRIPT_TX:
            return s->scriptTx;
        case SETTING_SCRIPT_BOOT:
            return s->scriptBoot;
        case SETTING_SCRIPT_TX_TIME:
            return s->scriptTxTime;
        case SETTING_SCRIPT_TX_SHARE:
            return s->scriptTxShare;
        case SETTING_SCRIPT_TX_LOW:
            return s->scriptTxLow;
        case SETTING_SCRIPT_TX_HIGH:
            return s->scriptTxHigh;
        case SETTING_RX_SAVE:
            return s->rxSave;
        case SETTING_RX_SAVE_SLEEP:
            return s->rxSaveSleep;
        case SETTING_NET_SERVICES:
            return s->netServices;
        case SETTING_NET_CHANGE:
            return s->netChange;
        case SETTING_NET_AIR:
            return s->netAir;
        case SETTING_NET_AIR_CHANGE:
            return s->netAirChange;
        case SETTING_NET_AIR_HOSTLINK:
            return s->netAirHostlink;
        case SETTING_NET_AIR_ERRORS:
            return s->netAirErrors;
        case SETTING_NET_AIR_KNOWN:
            return s->netAirKnown;
        case SETTING_NET_AIR_TIME:
            return s->netAirTime;
        case SETTING_NET_AIR_SHARE:
            return s->netAirShare;
        case SETTING_NET_ADDRESS:
            return s->netAddress;
        case SETTING_NET_WAY:
            return s->netWay;
        case SETTING_NET_SHELL:
            return s->netShell;
        case SETTING_NET_CHAT:
            return s->netChat;
        case SETTING_NET_WRITE:
            return s->netWrite;
        case SETTING_NET_AIR_WRITE:
            return s->netAirWrite;
        case SETTING_NET_AIR_USB:
            return s->netAirUsb;
        case SETTING_NET_AIR_ID:
            return s->netAirId;
        case SETTING_SAT_DOPPLER:
            return s->satDoppler;
        case SETTING_SAT_MIN_ELEVATION:
            return s->satMinElevation;
        case SETTING_RADAR_COURSE_UP:
            return s->radarCourseUp;
        case SETTING_GPS_FIXED:
            return s->gpsFixed;
        case SETTING_GPS_FIXED_SEND:
            return s->gpsFixedSend;
        case SETTING_CONVERTER_ON:
            return s->converterOn;
        case SETTING_CONVERTER_OFFSET:
            return s->converterOffset;
        case SETTING_CONVERTER_TX:
            return s->converterTx;
        case SETTING_RX_BASS:
            return s->rxBass;
        case SETTING_RX_MID:
            return s->rxMid;
        case SETTING_RX_TREBLE:
            return s->rxTreble;
        case SETTING_RX_NOTCH:
            return s->rxNotch;
        case SETTING_RX_NOTCH_HZ:
            return s->rxNotchHz;
        case SETTING_SCHEDULE_ALERT:
            return s->scheduleAlert;
        case SETTING_SCHEDULE_TUNE:
            return s->scheduleTune;
        case SETTING_TX_IN_MENUS:
            return s->txInMenus;
        case SETTING_TX_OWN:
            return s->txOwn;
        case SETTING_ZONE_AUTO:
            return s->zoneAuto;
        case SETTING_SHORTCUTS:
            return s->shortcuts;
        case SETTING_DUAL_ROUND:
            return s->dualRound;
        case SETTING_DUAL_LIST:
            return s->dualList;
        case SETTING_ROLL_QUIET:
            return s->rollQuiet;
        case SETTING_OVER_REPORT:
            return s->overReport;
        case SETTING_DTMF_RX:
            return s->dtmfRx;
        case SETTING_CODE_SQL:
            return s->codeSql;
        case SETTING_CODE_SQL_HOLD:
            return s->codeSqlHold;
        case SETTING_CODE_SQL_BEEP:
            return s->codeSqlBeep;
        case SETTING_APRS_SMART:
            return s->aprsSmart;
        case SETTING_APRS_SLOW:
            return s->aprsSlow;
        case SETTING_APRS_FAST:
            return s->aprsFast;
        case SETTING_APRS_DECAY:
            return s->aprsDecay;
        case SETTING_APRS_DATA:
            return s->aprsData;
        case SETTING_APRS_SSID:
            return s->aprsSsid;
        case SETTING_APRS_FREQUENCY:
            return s->aprsFrequency;
        case SETTING_APRS_POWER:
            return s->aprsPower;
        case SETTING_APRS_WIDE:
            return s->aprsWide;
        case SETTING_CHANNEL_DIGITS:
            return s->channelDigits;
        case SETTING_NXDN_RATE:
            return s->nxdnRate;
        case SETTING_NXDN_RX_RAN:
            return s->nxdnRxRan;
        case SETTING_NXDN_TX_RAN:
            return s->nxdnTxRan;
        case SETTING_NXDN_ID:
            return s->nxdnId;
        case SETTING_NXDN_DEST:
            return s->nxdnDest;
        case SETTING_NXDN_PRIVATE:
            return s->nxdnPrivate;
        case SETTING_DSTAR_TX:
            return s->dstarTx;
        case SETTING_GPS_FIXED_LAT:
            return s->gpsFixedLat;
        case SETTING_GPS_FIXED_LON:
            return s->gpsFixedLon;
        case SETTING_REC_MISSED:
            return s->recMissed;
        case SETTING_CW_TRAIN_SPEED:
            return s->cwTrainSpeed;
        case SETTING_CW_TRAIN_LESSON:
            return s->cwTrainLesson;
        case SETTING_OOK_RX:
            return s->ookRx;
        case SETTING_OOK_RX_LEVEL:
            return s->ookRxLevel;
        case SETTING_PARROT:
            return s->parrot;
        case SETTING_PARROT_PAUSE:
            return s->parrotPause;
        case SETTING_PARROT_ID:
            return s->parrotId;
        case SETTING_RELAY_TIME:
            return s->relayTime;
        case SETTING_RELAY_SHARE:
            return s->relayShare;
        case SETTING_GATEWAY:
            return s->gateway;
        case SETTING_GATEWAY_CHANNEL:
            return s->gatewayChannel;
        case SETTING_REMOTE_STATUS:
            return s->remoteStatus;
        case SETTING_MSG_ENCRYPT:
            return s->msgEncrypt;
        case SETTING_M17_SPEED:
            return s->m17Speed;
        case SETTING_M17_PREAMBLE:
            return s->m17Preamble;
        case SETTING_USB_NET_TX:
            return s->usbNetTx;
        case SETTING_DMR_UDP_COMPRESS:
            return s->dmrUdpCompress;
        case SETTING_DMR_EMERGENCY:
            return s->dmrEmergency;
        case SETTING_DMR_CC_FINDER:
            return s->dmrCcFinder;
        case SETTING_MESH_RELAY:
            return s->meshRelay;
        case SETTING_MESH_ACK:
            return s->meshAck;
        case SETTING_MESH_TTL:
            return s->meshTtl;
        case SETTING_AUDIO_RATE:
            return s->audioRate;
        case SETTING_FILE_RX:
            return s->fileRx;
        case SETTING_SHARE_SPARE:
            return s->shareSpare;
        case SETTING_PTT_TEXT:
            return s->pttText;
        case SETTING_SSTV_TX_MODE:
            return settings_sstvTxMode(s);
        case SETTING_REC_WAV_FORMAT:
            return s->recWavFormat;
        case SETTING_USB_SOUND_SPK:
            return s->usbSoundSpk;
        case SETTING_USB_SOUND_48K:
            return s->usbSound48k;
        case SETTING_POCSAG_SAVE:
            return s->pocsagSave;
        case SETTING_VOLUME_LOCK:
            return s->volumeLock;
        case SETTING_ROGER_BEEP:
            return s->rogerBeep;
        case SETTING_SELCALL_STD:
            return s->selcallStd;
        case SETTING_SELCALL_WHEN:
            return s->selcallWhen;
        case SETTING_SELCALL_RX:
            return s->selcallRx;
        case SETTING_FM_DATA_ID:
            return s->fmDataId;
        case SETTING_MDC_TX:
            return s->mdcTx;
        case SETTING_MDC_DELAY:
            return s->mdcDelay;
        case SETTING_TONE_SEARCH_KIND:
            return s->toneSearchKind;
        case SETTING_BLACKOUT:
            return s->blackout;
        case SETTING_AUTO_LOCK:
            return s->autoLock;
        case SETTING_LOCK_PTT:
            return s->lockPtt;
        case SETTING_VOX_HANG:
            return s->voxHang;
        case SETTING_USB_VOX_HANG:
            return s->usbVoxHang;
        case SETTING_SCAN_DELETE:
            return s->scanDelete;
        case SETTING_SCOPE_CAPTURE:
            return s->scopeCapture;
        case SETTING_SCAN_LIST_OFF:
            return s->scanListOff;
        default:
            return s->recMinFree;
    }
}

/*
 * Store a value already checked against the table.
 */
static void setField(settings_t *s, const uint16_t id, const int64_t v)
{
    if (id == SETTING_TX_LOW_TRIM) {
        s->txLowTrim = v;
        return;
    }
    if (id == SETTING_BATTERY_TRIM) {
        s->vbatTrim = v;
        return;
    }
#ifdef CONFIG_NET_SERVICES
    if ((id >= SETTING_NET_PAGE_FIRST) && (id <= SETTING_NET_PAGE_LAST)) {
        settings_setNetPage(s, id - SETTING_NET_PAGE_FIRST, v != 0);
        return;
    }
    if ((id >= SETTING_NET_MORE_FIRST) && (id <= SETTING_NET_MORE_LAST)) {
        settings_setNetPage(s, id - SETTING_NET_MORE_FIRST + NET_PAGE_APRS,
                            v != 0);
        return;
    }
#endif
    if ((id >= SETTING_OOK1_NAME) && (id <= SETTING_OOK4_CONFIGURED)) {
        ookSet(s, id, v);
        return;
    }
    if ((id >= SETTING_SCAN_LISTEN_FM) && (id <= SETTING_SCAN_LISTEN_YSF)) {
        s->scanListen[id - SETTING_SCAN_LISTEN_FM] = (uint8_t)v;
        return;
    }
    if ((id >= SETTING_THEME_BACKGROUND) && (id <= SETTING_THEME_GRID)) {
        s->themeCustom[id - SETTING_THEME_BACKGROUND] = (uint8_t)v;
        return;
    }

    switch (id) {
        case SETTING_BRIGHTNESS:
            s->brightness = v;
            break;
        case SETTING_CONTRAST:
            s->contrast = v;
            break;
        case SETTING_SQL_LEVEL:
            s->sqlLevel = v;
            break;
        case SETTING_VOX_LEVEL:
            s->voxLevel = v;
            break;
        case SETTING_UTC_TIMEZONE:
            s->utc_timezone = v;
            break;
        case SETTING_GPS_ENABLED:
            s->gps_enabled = v;
            break;
        case SETTING_DISPLAY_TIMER:
            s->display_timer = v;
            break;
        case SETTING_M17_CAN:
            s->m17_can = v;
            break;
        case SETTING_VP_LEVEL:
            s->vpLevel = v;
            break;
        case SETTING_VP_PHONETIC:
            s->vpPhoneticSpell = v;
            break;
        case SETTING_MACRO_LATCH:
            s->macroMenuLatch = v;
            break;
        case SETTING_M17_CAN_RX:
            s->m17_can_rx = v;
            break;
        case SETTING_BATTERY_ICON:
            s->showBatteryIcon = v;
            break;
        case SETTING_GPS_SET_TIME:
            s->gpsSetTime = v;
            break;
        case SETTING_DMR_ID:
            s->dmr_id = v;
            break;
        case SETTING_DMR_TG_FILTER:
            s->dmr_tgFilter = v;
            break;
        case SETTING_DMR_CC_ANY:
            s->dmr_ccAny = v;
            break;
        case SETTING_POCSAG_RIC:
            s->pocsag_ric = v;
            break;
        case SETTING_POCSAG_BAUD:
            s->pocsag_baud = v;
            break;
        case SETTING_OOK_PROFILE:
            s->ook_selected_profile = v;
            break;
        case SETTING_RTTY_SMS:
            s->rtty_sms_enabled = v;
            break;
        case SETTING_RTTY_SMS_SOURCE:
            s->rtty_sms_source = v;
            break;
        case SETTING_RTTY_SMS_DESTINATION:
            s->rtty_sms_destination = v;
            break;
        case SETTING_RTTY_SMS_SEQUENCE:
            s->rtty_sms_sequence = v;
            break;
        case SETTING_CW_WPM:
            s->cw_wpm = v;
            break;
        case SETTING_POCSAG_OWN_RIC:
            s->pocsag_own_ric = v;
            break;
        case SETTING_CW_KEYING:
            s->cw_keying = v;
            break;
        case SETTING_TX_POWER_LEVEL:
            s->masterTxPowerLevel = v;
            break;
        case SETTING_TX_POWER_CUSTOM:
            s->masterTxPowerCustom = v;
            break;
        case SETTING_PULSE_PA_HOLD:
            s->pulse_pa_hold = v;
            break;
        case SETTING_PULSE_PA_LEAD_MS:
            s->pulse_pa_lead_ms = v;
            break;
        case SETTING_SQL_DBM:
            s->sqlDbm = v;
            break;
        case SETTING_RSSI_OFFSET_VHF:
            s->rssiOffsetVhf = v;
            break;
        case SETTING_RSSI_OFFSET_UHF:
            s->rssiOffsetUhf = v;
            break;
        case SETTING_TONE_TAIL:
            s->toneTail = v;
            break;
        case SETTING_TONE_TAIL_MS:
            s->toneTailMs = v;
            break;
        case SETTING_SSTV_SPEAKER:
            s->sstv_rx_speaker = v;
            break;
        case SETTING_SCOPE_STEP:
            s->scopeStep = v;
            break;
        case SETTING_SCOPE_BINS:
            s->scopeBins = v;
            break;
        case SETTING_SCOPE_WATERFALL:
            s->scopeWaterfall = v;
            break;
        case SETTING_FOX_BEEP:
            s->foxBeep = v;
            break;
        case SETTING_FOX_PITCH:
            s->foxPitch = v;
            break;
        case SETTING_SCOPE_WRAP:
            s->scopeWrap = v;
            break;
        case SETTING_SCOPE_SETTLE:
            s->scopeSettle = v;
            break;
        case SETTING_SCOPE_KEEP_FIRST:
            s->scopeKeepFirst = v;
            break;
        case SETTING_SCOPE_DECAY:
            s->scopeDecay = v;
            break;
        case SETTING_SCOPE_RANGE:
            s->scopeRange = v;
            break;
        case SETTING_FOX_VOLUME:
            s->foxVolume = v;
            break;
        case SETTING_FOX_TOP:
            s->foxTop = v;
            break;
        case SETTING_FOX_PERIOD:
            s->foxPeriod = v;
            break;
        case SETTING_M17_DEVIATION_HZ:
            s->m17_deviation_hz = v;
            break;
        case SETTING_YSF_DEVIATION_HZ:
            s->ysf_deviation_hz = v;
            break;
        case SETTING_DMR_DEVIATION_HZ:
            s->dmr_deviation_hz = v;
            break;
        case SETTING_CHIP_PATH:
            s->chip_path = v;
            break;
        case SETTING_CHIP_RX_INV_VHF:
            s->chip_rx_inv_vhf = v;
            break;
        case SETTING_CHIP_RX_INV_UHF:
            s->chip_rx_inv_uhf = v;
            break;
        case SETTING_CHIP_TX_INVERT:
            s->chip_tx_invert = v;
            break;
        case SETTING_CHIP_RX_GAIN:
            s->chip_rx_gain = v;
            break;
        case SETTING_CHIP_IDLE:
            s->chip_idle = v;
            break;
        case SETTING_CHIP_DIBITS:
            s->chip_dibits = v;
            break;
        case SETTING_CHIP_TIMEOUT:
            s->chip_timeout = v;
            break;
        case SETTING_SCAN_RESUME:
            s->scanResume = v;
            break;
        case SETTING_SCAN_PTT:
            s->scanPtt = v;
            break;
        case SETTING_SCAN_PRIORITY_ON_STOP:
            s->scanPriorityOnStop = v;
            break;
        case SETTING_SCAN_HANG:
            s->scanHang = v;
            break;
        case SETTING_SCAN_DWELL:
            s->scanDwell = v;
            break;
        case SETTING_SCAN_LOWER:
            s->scanLower = v;
            break;
        case SETTING_SCAN_UPPER:
            s->scanUpper = v;
            break;
        case SETTING_SCAN_PRIORITY:
            s->scanPriority = v;
            break;
        case SETTING_SCAN_PRIORITY_TIME:
            s->scanPriorityTime = v;
            break;
        case SETTING_SCAN_GUARD:
            s->scanGuard = v;
            break;
        case SETTING_DUAL_WATCH:
            s->dualWatch = v;
            break;
        case SETTING_DUAL_MODE:
            s->dualMode = v;
            break;
        case SETTING_DUAL_QUIET:
            s->dualQuiet = v;
            break;
        case SETTING_DUAL_INTERVAL:
            s->dualInterval = v;
            break;
        case SETTING_DUAL_HANG:
            s->dualHang = v;
            break;
        case SETTING_DUAL_GUARD:
            s->dualGuard = v;
            break;
        case SETTING_DUAL_ALERT:
            s->dualAlert = v;
            break;
        case SETTING_DUAL_PTT:
            s->dualPtt = v;
            break;
        case SETTING_LOG_FLUSH_RX:
            s->log_flush_rx = v;
            break;
        case SETTING_LOG_PERIOD:
            s->log_period = v;
            break;
        case SETTING_LOG_LEVEL:
            s->log_level = v;
            break;
        case SETTING_LOG_RING:
            s->log_ring = v;
            break;
        case SETTING_FM_MIC_GAIN:
            s->fmMicGain = v;
            break;
        case SETTING_DMR_MIC_GAIN:
            s->dmrMicGain = v;
            break;
        case SETTING_DMR_TX_SHIFT:
            s->dmrTxShift = v;
            break;
        case SETTING_POCSAG_TX_SHIFT:
            s->pocsagTxShift = v;
            break;
        case SETTING_YSF_PREAMBLE:
            s->ysfPreamble = v;
            break;
        case SETTING_SQL_HYSTERESIS:
            s->sqlHysteresis = v;
            break;
        case SETTING_TONE_TAIL_DCS:
            s->toneTailDcs = v;
            break;
        case SETTING_SMETER_SCALE:
            s->sMeterScale = v;
            break;
        case SETTING_LONG_PRESS:
            s->longPress = v;
            break;
        case SETTING_USB_FILES_EXIT:
            s->usbFilesExit = v;
            break;
        case SETTING_BANDPLAN_REGION:
            s->bandplan_region = v;
            break;
        case SETTING_SHIFT_AUTO:
            s->shift_auto = v;
            break;
        case SETTING_EVENT_LOG:
            s->event_log = v;
            break;
        case SETTING_TX_STATUS:
            s->tx_status = v;
            break;
        case SETTING_TX_TIMER:
            s->tx_timer = v;
            break;
        case SETTING_M17_CMD_SEND:
            s->m17CmdSend = v;
            break;
        case SETTING_M17_CMD_LENGTH:
            s->m17CmdLength = v;
            break;
        case SETTING_M17_BUSY_WAIT:
            s->m17BusyWait = v;
            break;
        case SETTING_SSTV_SAVE:
            s->sstv_save = v;
            break;
        case SETTING_SSTV_KEEP:
            s->sstv_keep = v;
            break;
        case SETTING_SCREENSHOT_KEY:
            s->screenshotKey = v;
            break;
        case SETTING_CSV_MERGE:
            s->csvMerge = v;
            break;
        case SETTING_MENU_MEMORY:
            s->menuMemory = v;
            break;
        case SETTING_TEXT_SCROLL:
            s->textScroll = v;
            break;
        case SETTING_SQL_STEP:
            s->sqlStep = v;
            break;
        case SETTING_SQL_AUTO_MARGIN:
            s->sqlAutoMargin = v;
            break;
        case SETTING_REC_AUTO:
            s->recAuto = v;
            break;
        case SETTING_REC_FM:
            s->recFm = v;
            break;
        case SETTING_REC_M17:
            s->recM17 = v;
            break;
        case SETTING_REC_DMR:
            s->recDmr = v;
            break;
        case SETTING_REC_MANUAL_DIR:
            s->recManualDir = v;
            break;
        case SETTING_REC_FM_FORMAT:
            s->recFmFormat = v;
            break;
        case SETTING_REC_MEMO_FORMAT:
            s->recMemoFormat = v;
            break;
        case SETTING_REC_FM_TX:
            s->recFmTx = v;
            break;
        case SETTING_REC_RX_STOPS_PLAY:
            s->recRxStopsPlay = v;
            break;
        case SETTING_REC_COMMIT:
            s->recCommit = v;
            break;
        case SETTING_REC_HANG:
            s->recHang = v;
            break;
        case SETTING_KEY_F1:
            settings_setKeyAction(s, false, v);
            break;
        case SETTING_KEY_F1_LONG:
            settings_setKeyAction(s, true, v);
            break;
        case SETTING_GPS_FORMAT:
            s->gpsFormat = v;
            break;
        case SETTING_GPS_TRIP_TO:
            s->gpsTripTo = v;
            break;
        case SETTING_SCOPE_PEAKS_OFF:
            s->scopePeaksOff = v;
            break;
        case SETTING_USB_SOUND:
            s->usbSound = v;
            break;
        case SETTING_TOT_ALERT:
            s->totAlert = v;
            break;
        case SETTING_TX_TIMER_END:
            s->txTimerEnd = v;
            break;
        case SETTING_PTT_TOGGLE:
            s->pttToggle = v;
            break;
        case SETTING_TONE_SEARCH_TX:
            s->toneSearchTx = v;
            break;
        case SETTING_APRS_DIGI:
            s->aprsDigi = v;
            break;
        case SETTING_APRS_FEC:
            s->aprsFec = v;
            break;
        case SETTING_SAME_RX:
            s->sameRx = v;
            break;
        case SETTING_MARINE_RX:
            s->marineRx = v;
            break;
        case SETTING_PAGER_RX:
            s->pagerRx = v;
            break;
        case SETTING_SQL_MODE:
            s->sqlMode = v;
            break;
        case SETTING_NOISE_SQL:
            s->noiseSql = v;
            break;
        case SETTING_GPX_LOG:
            s->gpxLog = v;
            break;
        case SETTING_GPS_SURVEY:
            s->gpsSurvey = v;
            break;
        case SETTING_USB_SOUND_TX:
            s->usbSoundTx = v;
            break;
        case SETTING_HOME_SCREEN:
            s->homeScreen = v;
            break;
        case SETTING_BOOT_SCREEN:
            s->bootScreen = v;
            break;
        case SETTING_THEME:
            s->theme = v;
            break;
        case SETTING_POCSAG_RIC_FILTER:
            s->pocsagRicFilter = v;
            break;
        case SETTING_KISS_TX:
            s->kissTx = v;
            break;
        case SETTING_KISS_SERIAL:
            s->kissSerial = v;
            break;
        case SETTING_GAMES_RADIO:
            s->gamesRadio = v;
            break;
        case SETTING_DMR_ALIAS_TX:
            s->dmrAliasTx = v;
            break;
        case SETTING_DMR_RADIO_CHECK_REPLY:
            s->dmrRadioCheckReply = v;
            break;
        case SETTING_DMR_CALL_ALERT_ACK:
            s->dmrCallAlertAck = v;
            break;
        case SETTING_FREQ_TRIM:
            s->freqTrim = v;
            break;
        case SETTING_DTMF_KEYS:
            s->dtmfKeys = v;
            break;
        case SETTING_DMR_PREAMBLE:
            s->dmrPreamble = v;
            break;
        case SETTING_DMR_DATA_ACK:
            s->dmrDataAck = v;
            break;
        case SETTING_DMR_PING_REPLY:
            s->dmrPingReply = v;
            break;
        case SETTING_DMR_REPLY:
            s->dmrReply = v;
            break;
        case SETTING_DMR_ADMIT:
            s->dmrAdmit = v;
            break;
        case SETTING_DMR_TONES:
            s->dmrTones = v;
            break;
        case SETTING_FM_ADMIT:
            s->fmAdmit = v;
            break;
        case SETTING_BATTERY_WARN:
            s->batteryWarn = v;
            break;
        case SETTING_STANDBY:
            s->standby = v;
            break;
        case SETTING_STANDBY_TIME:
            s->standbyTime = v;
            break;
        case SETTING_STANDBY_TX:
            s->standbyTx = v;
            break;
        case SETTING_STANDBY_START:
            s->standbyStart = v;
            break;
        case SETTING_STANDBY_PIN:
            s->standbyPin = v;
            break;
        case SETTING_APRS_BEACON:
            s->aprsBeacon = v;
            break;
        case SETTING_APRS_MOVE:
            s->aprsMove = v;
            break;
        case SETTING_APRS_ACK:
            s->aprsAck = v;
            break;
        case SETTING_APRS_PATH:
            s->aprsPath = v;
            break;
        case SETTING_MSG_REPEAT:
            s->msgRepeat = v;
            break;
        case SETTING_DMR_ROAM:
            s->dmrRoam = v;
            break;
        case SETTING_DMR_ROAM_WAKE:
            s->dmrRoamWake = v;
            break;
        case SETTING_DMR_POSITION_TX:
            s->dmrPositionTx = v;
            break;
        case SETTING_DMR_VOICE_LEVEL:
            s->dmrVoiceLevel = v;
            break;
        case SETTING_YSF_DGID_TX:
            s->ysfDgIdTx = v;
            break;
        case SETTING_YSF_DGID_RX:
            s->ysfDgIdRx = v;
            break;
        case SETTING_SCRIPT_TX:
            s->scriptTx = v;
            break;
        case SETTING_SCRIPT_BOOT:
            s->scriptBoot = v;
            break;
        case SETTING_SCRIPT_TX_TIME:
            s->scriptTxTime = v;
            break;
        case SETTING_SCRIPT_TX_SHARE:
            s->scriptTxShare = v;
            break;
        case SETTING_SCRIPT_TX_LOW:
            s->scriptTxLow = v;
            break;
        case SETTING_SCRIPT_TX_HIGH:
            s->scriptTxHigh = v;
            break;
        case SETTING_RX_SAVE:
            s->rxSave = v;
            break;
        case SETTING_RX_SAVE_SLEEP:
            s->rxSaveSleep = v;
            break;
        case SETTING_NET_SERVICES:
            s->netServices = v;
            break;
        case SETTING_NET_CHANGE:
            s->netChange = v;
            break;
        case SETTING_NET_AIR:
            s->netAir = v;
            break;
        case SETTING_NET_AIR_CHANGE:
            s->netAirChange = v;
            break;
        case SETTING_NET_AIR_HOSTLINK:
            s->netAirHostlink = v;
            break;
        case SETTING_NET_AIR_ERRORS:
            s->netAirErrors = v;
            break;
        case SETTING_NET_AIR_KNOWN:
            s->netAirKnown = v;
            break;
        case SETTING_NET_AIR_TIME:
            s->netAirTime = v;
            break;
        case SETTING_NET_AIR_SHARE:
            s->netAirShare = v;
            break;
        case SETTING_NET_ADDRESS:
            s->netAddress = v;
            break;
        case SETTING_NET_WAY:
            s->netWay = v;
            break;
        case SETTING_NET_SHELL:
            s->netShell = v;
            break;
        case SETTING_NET_CHAT:
            s->netChat = v;
            break;
        case SETTING_NET_WRITE:
            s->netWrite = v;
            break;
        case SETTING_NET_AIR_WRITE:
            s->netAirWrite = v;
            break;
        case SETTING_NET_AIR_USB:
            s->netAirUsb = v;
            break;
        case SETTING_NET_AIR_ID:
            s->netAirId = v;
            break;
        case SETTING_SAT_DOPPLER:
            s->satDoppler = v;
            break;
        case SETTING_SAT_MIN_ELEVATION:
            s->satMinElevation = v;
            break;
        case SETTING_RADAR_COURSE_UP:
            s->radarCourseUp = v;
            break;
        case SETTING_GPS_FIXED:
            s->gpsFixed = v;
            break;
        case SETTING_GPS_FIXED_SEND:
            s->gpsFixedSend = v;
            break;
        case SETTING_CONVERTER_ON:
            s->converterOn = v;
            break;
        case SETTING_CONVERTER_OFFSET:
            s->converterOffset = v;
            break;
        case SETTING_CONVERTER_TX:
            s->converterTx = v;
            break;
        case SETTING_RX_BASS:
            s->rxBass = v;
            break;
        case SETTING_RX_MID:
            s->rxMid = v;
            break;
        case SETTING_RX_TREBLE:
            s->rxTreble = v;
            break;
        case SETTING_RX_NOTCH:
            s->rxNotch = v;
            break;
        case SETTING_RX_NOTCH_HZ:
            s->rxNotchHz = v;
            break;
        case SETTING_SCHEDULE_ALERT:
            s->scheduleAlert = v;
            break;
        case SETTING_SCHEDULE_TUNE:
            s->scheduleTune = v;
            break;
        case SETTING_TX_IN_MENUS:
            s->txInMenus = v;
            break;
        case SETTING_TX_OWN:
            s->txOwn = v;
            break;
        case SETTING_ZONE_AUTO:
            s->zoneAuto = v;
            break;
        case SETTING_SHORTCUTS:
            s->shortcuts = v;
            break;
        case SETTING_DUAL_ROUND:
            s->dualRound = v;
            break;
        case SETTING_DUAL_LIST:
            s->dualList = v;
            break;
        case SETTING_ROLL_QUIET:
            s->rollQuiet = v;
            break;
        case SETTING_OVER_REPORT:
            s->overReport = v;
            break;
        case SETTING_DTMF_RX:
            s->dtmfRx = v;
            break;
        case SETTING_CODE_SQL:
            s->codeSql = v;
            break;
        case SETTING_CODE_SQL_HOLD:
            s->codeSqlHold = v;
            break;
        case SETTING_CODE_SQL_BEEP:
            s->codeSqlBeep = v;
            break;
        case SETTING_APRS_SMART:
            s->aprsSmart = v;
            break;
        case SETTING_APRS_SLOW:
            s->aprsSlow = v;
            break;
        case SETTING_APRS_FAST:
            s->aprsFast = v;
            break;
        case SETTING_APRS_DECAY:
            s->aprsDecay = v;
            break;
        case SETTING_APRS_DATA:
            s->aprsData = v;
            break;
        case SETTING_APRS_SSID:
            s->aprsSsid = v;
            break;
        case SETTING_APRS_FREQUENCY:
            s->aprsFrequency = v;
            break;
        case SETTING_APRS_POWER:
            s->aprsPower = v;
            break;
        case SETTING_APRS_WIDE:
            s->aprsWide = v;
            break;
        case SETTING_CHANNEL_DIGITS:
            s->channelDigits = v;
            break;
        case SETTING_NXDN_RATE:
            s->nxdnRate = v;
            break;
        case SETTING_NXDN_RX_RAN:
            s->nxdnRxRan = v;
            break;
        case SETTING_NXDN_TX_RAN:
            s->nxdnTxRan = v;
            break;
        case SETTING_NXDN_ID:
            s->nxdnId = v;
            break;
        case SETTING_NXDN_DEST:
            s->nxdnDest = v;
            break;
        case SETTING_NXDN_PRIVATE:
            s->nxdnPrivate = v;
            break;
        case SETTING_DSTAR_TX:
            s->dstarTx = v;
            break;
        case SETTING_GPS_FIXED_LAT:
            s->gpsFixedLat = v;
            break;
        case SETTING_GPS_FIXED_LON:
            s->gpsFixedLon = v;
            break;
        case SETTING_REC_MISSED:
            s->recMissed = v;
            break;
        case SETTING_CW_TRAIN_SPEED:
            s->cwTrainSpeed = v;
            break;
        case SETTING_CW_TRAIN_LESSON:
            s->cwTrainLesson = v;
            break;
        case SETTING_OOK_RX:
            s->ookRx = v;
            break;
        case SETTING_OOK_RX_LEVEL:
            s->ookRxLevel = v;
            break;
        case SETTING_PARROT:
            s->parrot = v;
            break;
        case SETTING_PARROT_PAUSE:
            s->parrotPause = v;
            break;
        case SETTING_PARROT_ID:
            s->parrotId = v;
            break;
        case SETTING_RELAY_TIME:
            s->relayTime = v;
            break;
        case SETTING_RELAY_SHARE:
            s->relayShare = v;
            break;
        case SETTING_GATEWAY:
            s->gateway = v;
            break;
        case SETTING_GATEWAY_CHANNEL:
            s->gatewayChannel = v;
            break;
        case SETTING_REMOTE_STATUS:
            s->remoteStatus = v;
            break;
        case SETTING_MSG_ENCRYPT:
            s->msgEncrypt = v;
            break;
        case SETTING_M17_SPEED:
            s->m17Speed = v;
            break;
        case SETTING_M17_PREAMBLE:
            s->m17Preamble = v;
            break;
        case SETTING_USB_NET_TX:
            s->usbNetTx = v;
            break;
        case SETTING_DMR_UDP_COMPRESS:
            s->dmrUdpCompress = v;
            break;
        case SETTING_DMR_EMERGENCY:
            s->dmrEmergency = v;
            break;
        case SETTING_DMR_CC_FINDER:
            s->dmrCcFinder = v;
            break;
        case SETTING_MESH_RELAY:
            s->meshRelay = v;
            break;
        case SETTING_MESH_ACK:
            s->meshAck = v;
            break;
        case SETTING_MESH_TTL:
            s->meshTtl = v;
            break;
        case SETTING_AUDIO_RATE:
            s->audioRate = v;
            break;
        case SETTING_FILE_RX:
            s->fileRx = v;
            break;
        case SETTING_SHARE_SPARE:
            s->shareSpare = v;
            break;
        case SETTING_PTT_TEXT:
            s->pttText = v;
            break;
        case SETTING_SSTV_TX_MODE:
            settings_setSstvTxMode(s, v);
            break;
        case SETTING_REC_WAV_FORMAT:
            s->recWavFormat = v;
            break;
        case SETTING_USB_SOUND_SPK:
            s->usbSoundSpk = v;
            break;
        case SETTING_USB_SOUND_48K:
            s->usbSound48k = v;
            break;
        case SETTING_POCSAG_SAVE:
            s->pocsagSave = v;
            break;
        case SETTING_VOLUME_LOCK:
            s->volumeLock = v;
            break;
        case SETTING_ROGER_BEEP:
            s->rogerBeep = v;
            break;
        case SETTING_SELCALL_STD:
            s->selcallStd = v;
            break;
        case SETTING_SELCALL_WHEN:
            s->selcallWhen = v;
            break;
        case SETTING_SELCALL_RX:
            s->selcallRx = v;
            break;
        case SETTING_FM_DATA_ID:
            s->fmDataId = v;
            break;
        case SETTING_MDC_TX:
            s->mdcTx = v;
            break;
        case SETTING_MDC_DELAY:
            s->mdcDelay = v;
            break;
        case SETTING_TONE_SEARCH_KIND:
            s->toneSearchKind = v;
            break;
        case SETTING_BLACKOUT:
            s->blackout = v;
            break;
        case SETTING_AUTO_LOCK:
            s->autoLock = v;
            break;
        case SETTING_LOCK_PTT:
            s->lockPtt = v;
            break;
        case SETTING_VOX_HANG:
            s->voxHang = v;
            break;
        case SETTING_USB_VOX_HANG:
            s->usbVoxHang = v;
            break;
        case SETTING_SCAN_DELETE:
            s->scanDelete = v;
            break;
        case SETTING_SCOPE_CAPTURE:
            s->scopeCapture = v;
            break;
        case SETTING_SCAN_LIST_OFF:
            s->scanListOff = v;
            break;
        default:
            s->recMinFree = v;
            break;
    }
}

static const uint8_t *fieldData(const settings_t *s, const uint16_t id)
{
    if ((id >= SETTING_OOK1_NAME) && (id <= SETTING_OOK4_NAME))
        return (const uint8_t *)s->ook_profiles[ookIndex(id)].name;

    switch (id) {
        case SETTING_CALLSIGN:
            return (const uint8_t *)s->callsign;
        case SETTING_M17_DEST:
            return (const uint8_t *)s->m17_dest;
        case SETTING_M17_META_TEXT:
            return (const uint8_t *)s->M17_meta_text;
        case SETTING_RTTY_TEXT:
            return (const uint8_t *)s->rtty_text;
        case SETTING_POCSAG_TEXT:
            return (const uint8_t *)s->pocsag_text;
        case SETTING_CW_TEXT:
            return (const uint8_t *)s->cw_text;
        case SETTING_APRS_TO:
            return (const uint8_t *)s->aprs_message_to;
        case SETTING_APRS_TEXT:
            return (const uint8_t *)s->aprs_message_text;
        case SETTING_SCAN_SKIP:
            return (const uint8_t *)s->scanSkip;
        case SETTING_SELCALL_ID:
            return (const uint8_t *)s->selcallId;
        case SETTING_MDC_ID:
            return (const uint8_t *)s->mdcId;
        case SETTING_DTMF_CODE:
            return (const uint8_t *)s->dtmfCode;
        case SETTING_DSTAR_SUFFIX:
            return (const uint8_t *)s->dstarSuffix;
        case SETTING_DSTAR_UR:
            return (const uint8_t *)s->dstarUr;
        case SETTING_DSTAR_RPT1:
            return (const uint8_t *)s->dstarRpt1;
        case SETTING_DSTAR_RPT2:
            return (const uint8_t *)s->dstarRpt2;
        case SETTING_DSTAR_TEXT:
            return (const uint8_t *)s->dstarText;
        case SETTING_PIN:
            return (const uint8_t *)s->pin;
        case SETTING_NET_PASSWORD:
            return (const uint8_t *)s->netPassword;
        case SETTING_NET_IP:
            return (const uint8_t *)s->netIp;
        case SETTING_NET_DNS:
            return (const uint8_t *)s->netDns;
        case SETTING_APRS_SYMBOL:
            return (const uint8_t *)s->aprsSymbol;
        case SETTING_APRS_COMMENT:
            return (const uint8_t *)s->aprsComment;
        default:
            return (const uint8_t *)&s->dualVfoB;
    }
}

const struct settingInfo *settings_info(const uint16_t id)
{
    if (id >= SETTING_COUNT)
        return NULL;

    return &table[id];
}

int settings_getNumber(const settings_t *s, const uint16_t id, int64_t *value)
{
    const struct settingInfo *info = settings_info(id);

    if (info == NULL)
        return -ENOENT;
    if (isNumber(info) == false)
        return -EINVAL;

    *value = getField(s, id);
    return 0;
}

int settings_setNumber(settings_t *s, const uint16_t id, const int64_t value)
{
    const struct settingInfo *info = settings_info(id);

    if (info == NULL)
        return -ENOENT;
    if (isNumber(info) == false)
        return -EINVAL;
    if (info->flags & SETTING_READ_ONLY)
        return -EPERM;
    if ((inRange(info, value) == false) || (valueOk(id, value) == false))
        return -ERANGE;

    setField(s, id, value);
    return 0;
}

const uint8_t *settings_getData(const settings_t *s, const uint16_t id)
{
    const struct settingInfo *info = settings_info(id);

    if ((info == NULL) || isNumber(info))
        return NULL;

    return fieldData(s, id);
}

int settings_setData(settings_t *s, const uint16_t id, const uint8_t *data,
                     const size_t len)
{
    const struct settingInfo *info = settings_info(id);

    if (info == NULL)
        return -ENOENT;
    if (isNumber(info))
        return -EINVAL;
    if (info->flags & SETTING_READ_ONLY)
        return -EPERM;

    const size_t size = (size_t)info->max;
    if (info->type == SETTING_BYTES) {
        if (len != size)
            return -EINVAL;
    } else {
        // A string with a minimum length may still be empty
        if ((len >= size) || ((len > 0) && (len < (size_t)info->min)))
            return -EINVAL;
        const bool digits = (info->flags & SETTING_DIGITS) != 0;
        for (size_t i = 0; i < len; i++) {
            if ((data[i] < ' ') || (data[i] > '~'))
                return -EINVAL;
            if (digits && ((data[i] < '0') || (data[i] > '9')))
                return -EINVAL;
        }
    }

    uint8_t *field = (uint8_t *)fieldData(s, id);
    memset(field, 0, size);
    memcpy(field, data, len);
    return 0;
}

static const char *const sectionNames[SECTION_COUNT] = {
    [SECTION_UI] = "ui",
    [SECTION_RADIO] = "radio",
    [SECTION_FM] = "fm",
    [SECTION_DMR] = "dmr",
    [SECTION_M17] = "m17",
    [SECTION_YSF] = "ysf",
    [SECTION_MODEM] = "modem",
    [SECTION_SCAN] = "scan",
    [SECTION_DUAL] = "dual",
    [SECTION_GPS] = "gps",
    [SECTION_RTTY] = "rtty",
    [SECTION_POCSAG] = "pocsag",
    [SECTION_CW] = "cw",
    [SECTION_APRS] = "aprs",
    [SECTION_OOK] = "ook",
    [SECTION_SSTV] = "sstv",
    [SECTION_SCOPE] = "scope",
    [SECTION_FOX] = "fox",
    [SECTION_LOG] = "log",
    [SECTION_STORAGE] = "storage",
    [SECTION_RECORDER] = "recorder",
    [SECTION_NXDN] = "nxdn",
    [SECTION_DSTAR] = "dstar",
};

/*
 * The section of a setting from the start of its name, first match wins;
 * a name no rule matches goes to [radio].
 */
static const struct {
    const char *prefix;
    uint8_t section;
} sectionRules[] = {
    { "brightness", SECTION_UI },  { "contrast", SECTION_UI },
    { "display_", SECTION_UI },    { "battery_", SECTION_UI },
    { "smeter_", SECTION_UI },     { "long_press", SECTION_UI },
    { "screenshot_", SECTION_UI }, { "macro_", SECTION_UI },
    { "menu_", SECTION_UI },       { "text_scroll", SECTION_UI },
    { "vp_", SECTION_UI },         { "tone_tail", SECTION_FM },
    { "fm_", SECTION_FM },         { "dmr_", SECTION_DMR },
    { "m17_", SECTION_M17 },       { "ysf_", SECTION_YSF },
    { "nxdn_", SECTION_NXDN },     { "dstar_", SECTION_DSTAR },
    { "chip_", SECTION_MODEM },    { "scan_", SECTION_SCAN },
    { "dual_", SECTION_DUAL },     { "gps_", SECTION_GPS },
    { "utc_", SECTION_GPS },       { "sat_", SECTION_GPS },
    { "radar_", SECTION_GPS },
    { "rtty_", SECTION_RTTY },
    { "pocsag_", SECTION_POCSAG }, { "cw_", SECTION_CW },
    { "aprs_", SECTION_APRS },     { "ook", SECTION_OOK },
    { "sstv_", SECTION_SSTV },     { "scope_", SECTION_SCOPE },
    { "fox_", SECTION_FOX },       { "log_", SECTION_LOG },
    { "event_log", SECTION_LOG },  { "csv_", SECTION_STORAGE },
    { "net_", SECTION_STORAGE },
    { "usb_", SECTION_STORAGE },   { "rec_", SECTION_RECORDER },  { "audio_", SECTION_RECORDER },
    { "key_", SECTION_UI },        { "theme", SECTION_UI },
    { "roger_", SECTION_FM },      { "selcall_", SECTION_FM },
    { "mdc_", SECTION_FM },        { "dtmf_", SECTION_FM },
    { "code_", SECTION_FM },
    { "games_", SECTION_UI },      { "home_", SECTION_UI },       { "boot_", SECTION_UI },
    { "pin", SECTION_UI },         { "blackout", SECTION_UI },
    { "auto_lock", SECTION_UI },   { "lock_ptt", SECTION_UI },
};

uint8_t settings_section(const uint16_t id)
{
    const char *name = table[id].name;

    for (size_t i = 0; i < ARRAY_SIZE(sectionRules); i++) {
        const char *prefix = sectionRules[i].prefix;
        if (strncmp(name, prefix, strlen(prefix)) == 0)
            return sectionRules[i].section;
    }

    return SECTION_RADIO;
}

const char *settings_sectionName(const uint8_t section)
{
    return (section < SECTION_COUNT) ? sectionNames[section] : NULL;
}

uint16_t settings_find(const char *name, const size_t len)
{
    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        if ((strncmp(table[id].name, name, len) == 0)
            && (table[id].name[len] == '\0'))
            return id;
    }

    return SETTING_COUNT;
}

int settings_setText(settings_t *s, const uint16_t id, const char *text)
{
    const struct settingInfo *info = settings_info(id);
    char *end;

    if (info == NULL)
        return -ENOENT;
    if (info->type == SETTING_STRING)
        return settings_setData(s, id, (const uint8_t *)text, strlen(text));

    const long long value = strtoll(text, &end, 10);
    if ((end == text) || (*end != '\0'))
        return -EINVAL;

    return settings_setNumber(s, id, value);
}
