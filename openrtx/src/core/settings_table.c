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
#include "settings_bits.h"
#include "core/battery.h"
#include "core/dualwatch.h"
#include "core/log.h"
#include "core/lone_worker.h"
#include "core/mesh.h"
#include "core/auto_tx.h"
#include "core/mic_vox.h"
#include "core/mic_comp.h"
#include "core/msg_delivery.h"
#include "core/netbridge.h"
#include "core/ook_presets.h"
#include "core/pocsag_rx.h"
#include "core/bandplan.h"
#include "core/rssi.h"
#include "core/roger_beep.h"
#include "core/rx_all.h"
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
    [SETTING_TONE_TAIL] = NUM("tone_tail", TONE_TAIL_OFF, TONE_TAILS - 1),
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
    [SETTING_BATTERY_LOG] = FLAG("battery_log"),
    [SETTING_NIGHT_MODE] = NUM("night_mode", 0, NIGHT_MODES - 1),
    [SETTING_NIGHT_THEME] = NUM("night_theme", 0, THEME_COUNT - 1),
    [SETTING_NIGHT_FROM] = NUM("night_from", 0, 23),
    [SETTING_NIGHT_TO] = NUM("night_to", 0, 23),
    [SETTING_SAFE_START] = NUM("safe_start", 0, SAFE_START_MODES - 1),
    [SETTING_SAFE_START_TIME] = NUM("safe_start_time", 0, SAFE_START_TIMES - 1),
    [SETTING_SAFE_START_VOLUME] = NUM("safe_start_volume", 0, SAFE_START_VOLUMES - 1),
    [SETTING_IDLE_OFF] = NUM("idle_off", 0, IDLE_OFF_TIMES - 1),
    [SETTING_IDLE_OFF_RX] = FLAG("idle_off_rx"),
    [SETTING_FOX_HISTORY] = NUM("fox_history", 0, FOX_HISTORY_SPANS - 1),
    [SETTING_FOX_LOG] = FLAG("fox_log"),
    [SETTING_BOOT_TIME] = NUM("boot_time", 0, BOOT_TIMES - 1),
    [SETTING_QR_CONTENT] = NUM("qr_content", 0, QR_CONTENTS - 1),
    [SETTING_SPECTRUM_PEAKS] = FLAG("spectrum_peaks"),
    [SETTING_MIC_COMP] = NUM("mic_comp", 0, MIC_COMP_NUM - 1),
    [SETTING_LONE_TIME] = NUM("lone_time", 0, LONE_TIME_NUM - 1),
    [SETTING_LONE_ANSWER] = NUM("lone_answer", 0, LONE_ANSWER_NUM - 1),
    [SETTING_LONE_ALARM] = NUM("lone_alarm", 0, LONE_ALARM_NUM - 1),
    [SETTING_SAME_PLACES] = TEXT("same_places", FIELD_SIZE(samePlaces)),
    [SETTING_SAME_SOUND] = NUM("same_sound", 0, SAME_SOUND_NUM - 1),
    [SETTING_NET_READ_PASSWORD] = { .name = "net_read_password",
                                    .min = SETTINGS_NET_PASSWORD_MIN,
                                    .max = FIELD_SIZE(netReadPassword),
                                    .type = SETTING_STRING,
                                    .flags = SETTING_SECRET },
    [SETTING_MSG_NOTICE] = NUM("msg_notice", 0, MSG_NOTICE_NUM - 1),
    [SETTING_MSG_SOUND] = FLAG("msg_sound"),
    [SETTING_RX_ALL] = FLAG("rx_all"),
    [SETTING_RX_ALL_HOLD] = NUM("rx_all_hold", 0, RX_ALL_HOLDS - 1),
    [SETTING_RX_ALL_FM] = NUM("rx_all_fm", 0, RX_ALL_FMS - 1),
    [SETTING_HOTSPOT_TX] = FLAG("hotspot_tx"),
    [SETTING_TX_LOCK] = FLAG("tx_lock"),
    [SETTING_AUTO_TX_MINUTE] = NUM("auto_tx_minute", 0, AUTO_TX_MINUTES - 1),
    [SETTING_AUTO_TX_HOUR] = NUM("auto_tx_hour", 0, AUTO_TX_HOURS - 1),
    [SETTING_POCSAG_COPIES] = NUM("pocsag_copies", 0, POCSAG_COPIES_NUM - 1),
    [SETTING_APRS_4800] = FLAG("aprs_4800"),
    [SETTING_SAT_PICTURE] = NUM("sat_picture", 0, SAT_PICTURE_NUM - 1),
    [SETTING_FOX_EAR] = FLAG("fox_ear"),
    [SETTING_NET_EDIT] = FLAG("net_edit"),
    [SETTING_VOLUME_FINE] = NUM("volume_fine", 0, 1),
    [SETTING_VOLUME_RANGE] = NUM("volume_range", 0, VOLUME_RANGES - 1),
    [SETTING_VOLUME_LOW] = NUM("volume_low", 0, 1),
    [SETTING_MSG_MODES] = NUM("msg_modes", 0, 1),
    [SETTING_MSG_ROWS] = NUM("msg_rows", 0, 1),
    [SETTING_FILE_RETRY] = NUM("file_retry", 0, FILE_RETRY_NUM - 1),
    [SETTING_REC_YSF] = FLAG("rec_ysf"),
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
 * Where a setting is in settings_t: a member, or a bit field of one byte.
 * The place of a bit field is in settings_bits.h, which the build writes
 * from core/settings.h.
 */
struct settingField {
    uint16_t bit;       ///< First bit, counted from the lowest of byte 0.
    uint8_t width : 7,  ///< Bits of a number, 0 for a string or bytes.
        isSigned : 1;
} __attribute__((packed));

BUILD_ASSERT(sizeof(settings_t) == SETTINGS_BITS_SIZE, settingsBitsAreCurrent);
BUILD_ASSERT((sizeof(settings_t) * 8) <= UINT16_MAX, settingsBitsFit);

// clang-format off
#define MEMBER(m)    (((settings_t *)0)->m)
#define AT(m)        { .bit = offsetof(settings_t, m) * 8, \
                       .width = sizeof(MEMBER(m)) * 8, \
                       .isSigned = ((__typeof__(MEMBER(m)))-1 < 1) }
#define DATA(m)      { .bit = offsetof(settings_t, m) * 8 }
#define BITS(f)      { .bit = SETTINGS_BIT_##f, .width = SETTINGS_WIDTH_##f }
#define OOK_AT(p)                                                            \
    [SETTING_OOK##p##_NAME] = DATA(ook_profiles[p - 1].name),                \
    [SETTING_OOK##p##_CODE] = AT(ook_profiles[p - 1].code),                  \
    [SETTING_OOK##p##_PULSE_US] = AT(ook_profiles[p - 1].pulse_us),          \
    [SETTING_OOK##p##_REPEATS] = AT(ook_profiles[p - 1].repeats),            \
    [SETTING_OOK##p##_PROTOCOL] = AT(ook_profiles[p - 1].protocol),          \
    [SETTING_OOK##p##_ARGUMENT] = AT(ook_profiles[p - 1].argument),          \
    [SETTING_OOK##p##_EXTRA] = AT(ook_profiles[p - 1].extra),                \
    [SETTING_OOK##p##_CONFIGURED] = AT(ook_profiles[p - 1].configured)

/*
 * One line per setting, but for those that getSplit() puts together.
 */
static const struct settingField fields[SETTING_COUNT] = {
    [SETTING_BRIGHTNESS] = AT(brightness),
    [SETTING_CONTRAST] = AT(contrast),
    [SETTING_SQL_LEVEL] = AT(sqlLevel),
    [SETTING_VOX_LEVEL] = AT(voxLevel),
    [SETTING_UTC_TIMEZONE] = AT(utc_timezone),
    [SETTING_GPS_ENABLED] = AT(gps_enabled),
    [SETTING_CALLSIGN] = DATA(callsign),
    [SETTING_DISPLAY_TIMER] = BITS(display_timer),
    [SETTING_M17_CAN] = BITS(m17_can),
    [SETTING_VP_LEVEL] = BITS(vpLevel),
    [SETTING_VP_PHONETIC] = BITS(vpPhoneticSpell),
    [SETTING_MACRO_LATCH] = BITS(macroMenuLatch),
    [SETTING_M17_CAN_RX] = AT(m17_can_rx),
    [SETTING_M17_DEST] = DATA(m17_dest),
    [SETTING_BATTERY_ICON] = AT(showBatteryIcon),
    [SETTING_GPS_SET_TIME] = AT(gpsSetTime),
    [SETTING_M17_META_TEXT] = DATA(M17_meta_text),
    [SETTING_DMR_ID] = AT(dmr_id),
    [SETTING_DMR_TG_FILTER] = BITS(dmr_tgFilter),
    [SETTING_DMR_CC_ANY] = BITS(dmr_ccAny),
    [SETTING_RTTY_TEXT] = DATA(rtty_text),
    [SETTING_POCSAG_RIC] = AT(pocsag_ric),
    [SETTING_POCSAG_BAUD] = AT(pocsag_baud),
    [SETTING_POCSAG_TEXT] = DATA(pocsag_text),
    OOK_AT(1),
    OOK_AT(2),
    OOK_AT(3),
    OOK_AT(4),
    [SETTING_OOK_PROFILE] = AT(ook_selected_profile),
    [SETTING_RTTY_SMS] = AT(rtty_sms_enabled),
    [SETTING_RTTY_SMS_SOURCE] = AT(rtty_sms_source),
    [SETTING_RTTY_SMS_DESTINATION] = AT(rtty_sms_destination),
    [SETTING_RTTY_SMS_SEQUENCE] = AT(rtty_sms_sequence),
    [SETTING_CW_TEXT] = DATA(cw_text),
    [SETTING_CW_WPM] = AT(cw_wpm),
    [SETTING_POCSAG_OWN_RIC] = AT(pocsag_own_ric),
    [SETTING_CW_KEYING] = AT(cw_keying),
    [SETTING_APRS_TO] = DATA(aprs_message_to),
    [SETTING_APRS_TEXT] = DATA(aprs_message_text),
    [SETTING_TX_POWER_LEVEL] = AT(masterTxPowerLevel),
    [SETTING_TX_POWER_CUSTOM] = AT(masterTxPowerCustom),
    [SETTING_PULSE_PA_HOLD] = AT(pulse_pa_hold),
    [SETTING_PULSE_PA_LEAD_MS] = AT(pulse_pa_lead_ms),
    [SETTING_SQL_DBM] = AT(sqlDbm),
    [SETTING_RSSI_OFFSET_VHF] = AT(rssiOffsetVhf),
    [SETTING_RSSI_OFFSET_UHF] = AT(rssiOffsetUhf),
    [SETTING_TONE_TAIL] = BITS(toneTail),
    [SETTING_TONE_TAIL_MS] = AT(toneTailMs),
    [SETTING_SSTV_SPEAKER] = AT(sstv_rx_speaker),
    [SETTING_SCOPE_STEP] = BITS(scopeStep),
    [SETTING_SCOPE_BINS] = BITS(scopeBins),
    [SETTING_SCOPE_WATERFALL] = BITS(scopeWaterfall),
    [SETTING_FOX_BEEP] = BITS(foxBeep),
    [SETTING_FOX_PITCH] = BITS(foxPitch),
    [SETTING_SCOPE_WRAP] = BITS(scopeWrap),
    [SETTING_SCOPE_SETTLE] = BITS(scopeSettle),
    [SETTING_SCOPE_KEEP_FIRST] = BITS(scopeKeepFirst),
    [SETTING_SCOPE_DECAY] = BITS(scopeDecay),
    [SETTING_SCOPE_RANGE] = BITS(scopeRange),
    [SETTING_FOX_VOLUME] = BITS(foxVolume),
    [SETTING_FOX_TOP] = BITS(foxTop),
    [SETTING_FOX_PERIOD] = BITS(foxPeriod),
    [SETTING_M17_DEVIATION_HZ] = AT(m17_deviation_hz),
    [SETTING_YSF_DEVIATION_HZ] = AT(ysf_deviation_hz),
    [SETTING_DMR_DEVIATION_HZ] = AT(dmr_deviation_hz),
    [SETTING_CHIP_PATH] = BITS(chip_path),
    [SETTING_CHIP_RX_INV_VHF] = BITS(chip_rx_inv_vhf),
    [SETTING_CHIP_RX_INV_UHF] = BITS(chip_rx_inv_uhf),
    [SETTING_CHIP_TX_INVERT] = BITS(chip_tx_invert),
    [SETTING_CHIP_RX_GAIN] = BITS(chip_rx_gain),
    [SETTING_CHIP_IDLE] = BITS(chip_idle),
    [SETTING_CHIP_DIBITS] = BITS(chip_dibits),
    [SETTING_CHIP_TIMEOUT] = BITS(chip_timeout),
    [SETTING_SCAN_RESUME] = BITS(scanResume),
    [SETTING_SCAN_PTT] = BITS(scanPtt),
    [SETTING_SCAN_PRIORITY_ON_STOP] = BITS(scanPriorityOnStop),
    [SETTING_SCAN_HANG] = AT(scanHang),
    [SETTING_SCAN_DWELL] = AT(scanDwell),
    [SETTING_SCAN_LOWER] = AT(scanLower),
    [SETTING_SCAN_UPPER] = AT(scanUpper),
    [SETTING_SCAN_PRIORITY] = AT(scanPriority),
    [SETTING_SCAN_PRIORITY_TIME] = AT(scanPriorityTime),
    [SETTING_SCAN_SKIP] = DATA(scanSkip),
    [SETTING_SCAN_GUARD] = AT(scanGuard),
    [SETTING_SCAN_LISTEN_FM] = AT(scanListen[0]),
    [SETTING_SCAN_LISTEN_TONE] = AT(scanListen[1]),
    [SETTING_SCAN_LISTEN_DMR] = AT(scanListen[2]),
    [SETTING_SCAN_LISTEN_M17] = AT(scanListen[3]),
    [SETTING_SCAN_LISTEN_YSF] = AT(scanListen[4]),
    [SETTING_DUAL_WATCH] = BITS(dualWatch),
    [SETTING_DUAL_MODE] = BITS(dualMode),
    [SETTING_DUAL_QUIET] = AT(dualQuiet),
    [SETTING_DUAL_INTERVAL] = AT(dualInterval),
    [SETTING_DUAL_VFO_B] = DATA(dualVfoB),
    [SETTING_DUAL_HANG] = AT(dualHang),
    [SETTING_DUAL_GUARD] = AT(dualGuard),
    [SETTING_DUAL_ALERT] = BITS(dualAlert),
    [SETTING_DUAL_PTT] = BITS(dualPtt),
    [SETTING_LOG_FLUSH_RX] = AT(log_flush_rx),
    [SETTING_LOG_PERIOD] = BITS(log_period),
    [SETTING_LOG_LEVEL] = BITS(log_level),
    [SETTING_LOG_RING] = BITS(log_ring),
    [SETTING_FM_MIC_GAIN] = AT(fmMicGain),
    [SETTING_DMR_MIC_GAIN] = AT(dmrMicGain),
    [SETTING_DMR_TX_SHIFT] = AT(dmrTxShift),
    [SETTING_POCSAG_TX_SHIFT] = AT(pocsagTxShift),
    [SETTING_YSF_PREAMBLE] = AT(ysfPreamble),
    [SETTING_SQL_HYSTERESIS] = BITS(sqlHysteresis),
    [SETTING_TONE_TAIL_DCS] = BITS(toneTailDcs),
    [SETTING_SMETER_SCALE] = BITS(sMeterScale),
    [SETTING_LONG_PRESS] = BITS(longPress),
    [SETTING_USB_FILES_EXIT] = BITS(usbFilesExit),
    [SETTING_BANDPLAN_REGION] = BITS(bandplan_region),
    [SETTING_SHIFT_AUTO] = BITS(shift_auto),
    [SETTING_EVENT_LOG] = BITS(event_log),
    [SETTING_TX_STATUS] = BITS(tx_status),
    [SETTING_TX_TIMER] = BITS(tx_timer),
    [SETTING_M17_CMD_SEND] = BITS(m17CmdSend),
    [SETTING_M17_CMD_LENGTH] = BITS(m17CmdLength),
    [SETTING_M17_BUSY_WAIT] = BITS(m17BusyWait),
    [SETTING_SSTV_SAVE] = BITS(sstv_save),
    [SETTING_SSTV_KEEP] = BITS(sstv_keep),
    [SETTING_SCREENSHOT_KEY] = BITS(screenshotKey),
    [SETTING_CSV_MERGE] = BITS(csvMerge),
    [SETTING_MENU_MEMORY] = BITS(menuMemory),
    [SETTING_TEXT_SCROLL] = BITS(textScroll),
    [SETTING_SQL_STEP] = BITS(sqlStep),
    [SETTING_SQL_AUTO_MARGIN] = BITS(sqlAutoMargin),
    [SETTING_REC_AUTO] = BITS(recAuto),
    [SETTING_REC_FM] = BITS(recFm),
    [SETTING_REC_M17] = BITS(recM17),
    [SETTING_REC_DMR] = BITS(recDmr),
    [SETTING_REC_MANUAL_DIR] = BITS(recManualDir),
    [SETTING_REC_FM_FORMAT] = BITS(recFmFormat),
    [SETTING_REC_MEMO_FORMAT] = BITS(recMemoFormat),
    [SETTING_REC_FM_TX] = BITS(recFmTx),
    [SETTING_REC_RX_STOPS_PLAY] = BITS(recRxStopsPlay),
    [SETTING_REC_COMMIT] = BITS(recCommit),
    [SETTING_REC_HANG] = BITS(recHang),
    [SETTING_REC_MIN_FREE] = BITS(recMinFree),
    [SETTING_TX_LOW_TRIM] = AT(txLowTrim),
    [SETTING_GPS_FORMAT] = BITS(gpsFormat),
    [SETTING_GPS_TRIP_TO] = BITS(gpsTripTo),
    [SETTING_BATTERY_TRIM] = AT(vbatTrim),
    [SETTING_SCOPE_PEAKS_OFF] = BITS(scopePeaksOff),
    [SETTING_USB_SOUND] = BITS(usbSound),
    [SETTING_TOT_ALERT] = BITS(totAlert),
    [SETTING_TX_TIMER_END] = BITS(txTimerEnd),
    [SETTING_PTT_TOGGLE] = BITS(pttToggle),
    [SETTING_TONE_SEARCH_TX] = BITS(toneSearchTx),
    [SETTING_APRS_DIGI] = BITS(aprsDigi),
    [SETTING_SQL_MODE] = BITS(sqlMode),
    [SETTING_NOISE_SQL] = BITS(noiseSql),
    [SETTING_GPX_LOG] = BITS(gpxLog),
    [SETTING_USB_SOUND_TX] = BITS(usbSoundTx),
    [SETTING_THEME] = BITS(theme),
    [SETTING_THEME_BACKGROUND] = AT(themeCustom[0]),
    [SETTING_THEME_TEXT] = AT(themeCustom[1]),
    [SETTING_THEME_DIM] = AT(themeCustom[2]),
    [SETTING_THEME_ACCENT] = AT(themeCustom[3]),
    [SETTING_THEME_HIGHLIGHT] = AT(themeCustom[4]),
    [SETTING_THEME_WARNING] = AT(themeCustom[5]),
    [SETTING_THEME_BAR] = AT(themeCustom[6]),
    [SETTING_THEME_GOOD] = AT(themeCustom[7]),
    [SETTING_THEME_GRID] = AT(themeCustom[8]),
    [SETTING_POCSAG_RIC_FILTER] = BITS(pocsagRicFilter),
    [SETTING_KISS_TX] = BITS(kissTx),
    [SETTING_DMR_ALIAS_TX] = BITS(dmrAliasTx),
    [SETTING_DMR_RADIO_CHECK_REPLY] = BITS(dmrRadioCheckReply),
    [SETTING_DMR_CALL_ALERT_ACK] = BITS(dmrCallAlertAck),
    [SETTING_DMR_EMERGENCY] = BITS(dmrEmergency),
    [SETTING_DMR_CC_FINDER] = BITS(dmrCcFinder),
    [SETTING_MESH_RELAY] = BITS(meshRelay),
    [SETTING_MESH_ACK] = BITS(meshAck),
    [SETTING_MESH_TTL] = BITS(meshTtl),
    [SETTING_AUDIO_RATE] = BITS(audioRate),
    [SETTING_FILE_RX] = BITS(fileRx),
    [SETTING_PTT_TEXT] = BITS(pttText),
    [SETTING_REC_WAV_FORMAT] = BITS(recWavFormat),
    [SETTING_USB_SOUND_SPK] = BITS(usbSoundSpk),
    [SETTING_USB_SOUND_48K] = BITS(usbSound48k),
    [SETTING_POCSAG_SAVE] = BITS(pocsagSave),
    [SETTING_VOLUME_LOCK] = AT(volumeLock),
    [SETTING_ROGER_BEEP] = BITS(rogerBeep),
    [SETTING_SELCALL_STD] = BITS(selcallStd),
    [SETTING_SELCALL_WHEN] = BITS(selcallWhen),
    [SETTING_SELCALL_ID] = DATA(selcallId),
    [SETTING_TONE_SEARCH_KIND] = BITS(toneSearchKind),
    [SETTING_PIN] = DATA(pin),
    [SETTING_BLACKOUT] = BITS(blackout),
    [SETTING_USB_VOX_HANG] = AT(usbVoxHang),
    [SETTING_SCAN_DELETE] = BITS(scanDelete),
    [SETTING_SCOPE_CAPTURE] = BITS(scopeCapture),
    [SETTING_SCAN_LIST_OFF] = BITS(scanListOff),
    [SETTING_GPS_SURVEY] = BITS(gpsSurvey),
    [SETTING_DMR_DATA_ACK] = BITS(dmrDataAck),
    [SETTING_USB_NET_TX] = BITS(usbNetTx),
    [SETTING_DMR_UDP_COMPRESS] = BITS(dmrUdpCompress),
    [SETTING_SELCALL_RX] = BITS(selcallRx),
    [SETTING_FM_DATA_ID] = BITS(fmDataId),
    [SETTING_MDC_TX] = BITS(mdcTx),
    [SETTING_MDC_ID] = DATA(mdcId),
    [SETTING_MDC_DELAY] = BITS(mdcDelay),
    [SETTING_KISS_SERIAL] = BITS(kissSerial),
    [SETTING_HOME_SCREEN] = BITS(homeScreen),
    [SETTING_GAMES_RADIO] = BITS(gamesRadio),
    [SETTING_DMR_PING_REPLY] = BITS(dmrPingReply),
    [SETTING_M17_SPEED] = BITS(m17Speed),
    [SETTING_M17_PREAMBLE] = BITS(m17Preamble),
    [SETTING_SHARE_SPARE] = BITS(shareSpare),
    [SETTING_AUTO_LOCK] = BITS(autoLock),
    [SETTING_LOCK_PTT] = BITS(lockPtt),
    [SETTING_VOX_HANG] = BITS(voxHang),
    [SETTING_DMR_REPLY] = BITS(dmrReply),
    [SETTING_DMR_ADMIT] = BITS(dmrAdmit),
    [SETTING_DMR_TONES] = BITS(dmrTones),
    [SETTING_FM_ADMIT] = BITS(fmAdmit),
    [SETTING_BATTERY_WARN] = BITS(batteryWarn),
    [SETTING_STANDBY] = BITS(standby),
    [SETTING_STANDBY_TIME] = BITS(standbyTime),
    [SETTING_STANDBY_TX] = BITS(standbyTx),
    [SETTING_SCRIPT_TX] = BITS(scriptTx),
    [SETTING_SCRIPT_BOOT] = BITS(scriptBoot),
    [SETTING_SCRIPT_TX_TIME] = BITS(scriptTxTime),
    [SETTING_SCRIPT_TX_SHARE] = BITS(scriptTxShare),
    [SETTING_SCRIPT_TX_LOW] = AT(scriptTxLow),
    [SETTING_SCRIPT_TX_HIGH] = AT(scriptTxHigh),
    [SETTING_RX_SAVE] = BITS(rxSave),
    [SETTING_RX_SAVE_SLEEP] = BITS(rxSaveSleep),
    [SETTING_NET_SERVICES] = BITS(netServices),
    [SETTING_NET_CHANGE] = BITS(netChange),
    [SETTING_NET_PASSWORD] = DATA(netPassword),
    [SETTING_NET_AIR] = BITS(netAir),
    [SETTING_NET_AIR_CHANGE] = BITS(netAirChange),
    [SETTING_NET_AIR_HOSTLINK] = BITS(netAirHostlink),
    [SETTING_NET_AIR_ERRORS] = BITS(netAirErrors),
    [SETTING_NET_AIR_KNOWN] = BITS(netAirKnown),
    [SETTING_NET_AIR_TIME] = BITS(netAirTime),
    [SETTING_NET_AIR_SHARE] = BITS(netAirShare),
    [SETTING_NET_ADDRESS] = BITS(netAddress),
    [SETTING_NET_IP] = DATA(netIp),
    [SETTING_APRS_FEC] = BITS(aprsFec),
    [SETTING_SAME_RX] = BITS(sameRx),
    [SETTING_SAT_DOPPLER] = BITS(satDoppler),
    [SETTING_SAT_MIN_ELEVATION] = BITS(satMinElevation),
    [SETTING_RADAR_COURSE_UP] = BITS(radarCourseUp),
    [SETTING_GPS_FIXED] = BITS(gpsFixed),
    [SETTING_GPS_FIXED_LAT] = AT(gpsFixedLat),
    [SETTING_GPS_FIXED_LON] = AT(gpsFixedLon),
    [SETTING_REC_MISSED] = BITS(recMissed),
    [SETTING_CW_TRAIN_SPEED] = BITS(cwTrainSpeed),
    [SETTING_CW_TRAIN_LESSON] = AT(cwTrainLesson),
    [SETTING_DMR_PREAMBLE] = BITS(dmrPreamble),
    [SETTING_DTMF_KEYS] = BITS(dtmfKeys),
    [SETTING_FREQ_TRIM] = AT(freqTrim),
    [SETTING_STANDBY_START] = BITS(standbyStart),
    [SETTING_STANDBY_PIN] = BITS(standbyPin),
    [SETTING_APRS_BEACON] = BITS(aprsBeacon),
    [SETTING_APRS_MOVE] = BITS(aprsMove),
    [SETTING_APRS_ACK] = BITS(aprsAck),
    [SETTING_APRS_PATH] = BITS(aprsPath),
    [SETTING_MSG_REPEAT] = BITS(msgRepeat),
    [SETTING_DMR_ROAM] = BITS(dmrRoam),
    [SETTING_DMR_ROAM_WAKE] = BITS(dmrRoamWake),
    [SETTING_DMR_POSITION_TX] = BITS(dmrPositionTx),
    [SETTING_DMR_VOICE_LEVEL] = BITS(dmrVoiceLevel),
    [SETTING_YSF_DGID_TX] = AT(ysfDgIdTx),
    [SETTING_YSF_DGID_RX] = AT(ysfDgIdRx),
    [SETTING_OOK_RX] = BITS(ookRx),
    [SETTING_OOK_RX_LEVEL] = BITS(ookRxLevel),
    [SETTING_CONVERTER_ON] = BITS(converterOn),
    [SETTING_CONVERTER_OFFSET] = AT(converterOffset),
    [SETTING_CONVERTER_TX] = BITS(converterTx),
    [SETTING_RX_BASS] = AT(rxBass),
    [SETTING_RX_MID] = AT(rxMid),
    [SETTING_RX_TREBLE] = AT(rxTreble),
    [SETTING_RX_NOTCH] = BITS(rxNotch),
    [SETTING_RX_NOTCH_HZ] = AT(rxNotchHz),
    [SETTING_PARROT] = BITS(parrot),
    [SETTING_PARROT_PAUSE] = BITS(parrotPause),
    [SETTING_PARROT_ID] = BITS(parrotId),
    [SETTING_RELAY_TIME] = BITS(relayTime),
    [SETTING_RELAY_SHARE] = BITS(relayShare),
    [SETTING_GATEWAY] = BITS(gateway),
    [SETTING_GATEWAY_CHANNEL] = AT(gatewayChannel),
    [SETTING_REMOTE_STATUS] = BITS(remoteStatus),
    [SETTING_MSG_ENCRYPT] = BITS(msgEncrypt),
    [SETTING_NET_DNS] = DATA(netDns),
    [SETTING_NET_WAY] = BITS(netWay),
    [SETTING_NET_SHELL] = BITS(netShell),
    [SETTING_NET_CHAT] = BITS(netChat),
    [SETTING_SCHEDULE_ALERT] = BITS(scheduleAlert),
    [SETTING_SCHEDULE_TUNE] = BITS(scheduleTune),
    [SETTING_NET_AIR_USB] = AT(netAirUsb),
    [SETTING_NET_AIR_ID] = AT(netAirId),
    [SETTING_TX_IN_MENUS] = BITS(txInMenus),
    [SETTING_TX_OWN] = BITS(txOwn),
    [SETTING_DTMF_RX] = BITS(dtmfRx),
    [SETTING_CODE_SQL] = BITS(codeSql),
    [SETTING_CODE_SQL_HOLD] = BITS(codeSqlHold),
    [SETTING_CODE_SQL_BEEP] = BITS(codeSqlBeep),
    [SETTING_DTMF_CODE] = DATA(dtmfCode),
    [SETTING_APRS_SMART] = BITS(aprsSmart),
    [SETTING_APRS_SLOW] = BITS(aprsSlow),
    [SETTING_APRS_FAST] = BITS(aprsFast),
    [SETTING_APRS_DECAY] = BITS(aprsDecay),
    [SETTING_APRS_SYMBOL] = DATA(aprsSymbol),
    [SETTING_APRS_COMMENT] = DATA(aprsComment),
    [SETTING_APRS_DATA] = BITS(aprsData),
    [SETTING_APRS_SSID] = AT(aprsSsid),
    [SETTING_APRS_FREQUENCY] = AT(aprsFrequency),
    [SETTING_APRS_POWER] = AT(aprsPower),
    [SETTING_APRS_WIDE] = BITS(aprsWide),
    [SETTING_CHANNEL_DIGITS] = BITS(channelDigits),
    [SETTING_NET_WRITE] = BITS(netWrite),
    [SETTING_NET_AIR_WRITE] = BITS(netAirWrite),
    [SETTING_GPS_FIXED_SEND] = BITS(gpsFixedSend),
    [SETTING_NXDN_RATE] = BITS(nxdnRate),
    [SETTING_NXDN_RX_RAN] = BITS(nxdnRxRan),
    [SETTING_NXDN_TX_RAN] = BITS(nxdnTxRan),
    [SETTING_NXDN_ID] = AT(nxdnId),
    [SETTING_NXDN_DEST] = AT(nxdnDest),
    [SETTING_NXDN_PRIVATE] = BITS(nxdnPrivate),
    [SETTING_DSTAR_TX] = BITS(dstarTx),
    [SETTING_DSTAR_SUFFIX] = DATA(dstarSuffix),
    [SETTING_DSTAR_UR] = DATA(dstarUr),
    [SETTING_DSTAR_RPT1] = DATA(dstarRpt1),
    [SETTING_DSTAR_RPT2] = DATA(dstarRpt2),
    [SETTING_DSTAR_TEXT] = DATA(dstarText),
    [SETTING_MARINE_RX] = BITS(marineRx),
    [SETTING_PAGER_RX] = BITS(pagerRx),
    [SETTING_OVER_REPORT] = BITS(overReport),
    [SETTING_ROLL_QUIET] = BITS(rollQuiet),
    [SETTING_DUAL_LIST] = AT(dualList),
    [SETTING_DUAL_ROUND] = BITS(dualRound),
    [SETTING_SHORTCUTS] = BITS(shortcuts),
    [SETTING_ZONE_AUTO] = BITS(zoneAuto),
    [SETTING_BATTERY_LOG] = BITS(batteryLog),
    [SETTING_NIGHT_MODE] = BITS(nightMode),
    [SETTING_NIGHT_THEME] = BITS(nightTheme),
    [SETTING_NIGHT_FROM] = AT(nightFrom),
    [SETTING_NIGHT_TO] = AT(nightTo),
    [SETTING_SAFE_START] = BITS(safeStart),
    [SETTING_SAFE_START_TIME] = BITS(safeStartTime),
    [SETTING_SAFE_START_VOLUME] = BITS(safeStartVolume),
    [SETTING_IDLE_OFF] = BITS(idleOff),
    [SETTING_IDLE_OFF_RX] = BITS(idleOffRx),
    [SETTING_FOX_HISTORY] = BITS(foxHistory),
    [SETTING_FOX_LOG] = BITS(foxLog),
    [SETTING_BOOT_TIME] = BITS(bootTime),
    [SETTING_QR_CONTENT] = BITS(qrContent),
    [SETTING_SPECTRUM_PEAKS] = BITS(spectrumPeaks),
    [SETTING_SAME_SOUND] = BITS(sameSound),
    [SETTING_LONE_ALARM] = BITS(loneAlarm),
    [SETTING_LONE_ANSWER] = BITS(loneAnswer),
    [SETTING_LONE_TIME] = BITS(loneTime),
    [SETTING_MIC_COMP] = BITS(micComp),
    [SETTING_NET_READ_PASSWORD] = DATA(netReadPassword),
    [SETTING_SAME_PLACES] = DATA(samePlaces),
    [SETTING_MSG_NOTICE] = BITS(msgNotice),
    [SETTING_MSG_SOUND] = BITS(msgSound),
    [SETTING_RX_ALL] = BITS(rxAll),
    [SETTING_RX_ALL_HOLD] = BITS(rxAllHold),
    [SETTING_RX_ALL_FM] = BITS(rxAllFm),
    [SETTING_HOTSPOT_TX] = BITS(hotspotTx),
    [SETTING_TX_LOCK] = BITS(txLock),
    [SETTING_AUTO_TX_MINUTE] = BITS(autoTxMinute),
    [SETTING_AUTO_TX_HOUR] = BITS(autoTxHour),
    [SETTING_POCSAG_COPIES] = BITS(pocsagCopies),
    [SETTING_APRS_4800] = BITS(aprs4800),
    [SETTING_SAT_PICTURE] = BITS(satPicture),
    [SETTING_FOX_EAR] = BITS(foxEar),
    [SETTING_NET_EDIT] = BITS(netEdit),
    [SETTING_VOLUME_FINE] = BITS(volumeFine),
    [SETTING_VOLUME_RANGE] = BITS(volumeRange),
    [SETTING_VOLUME_LOW] = BITS(volumeLow),
    [SETTING_MSG_MODES] = BITS(msgAllModes),
    [SETTING_MSG_ROWS] = BITS(msgOneLine),
    [SETTING_FILE_RETRY] = BITS(fileRetry),
    [SETTING_REC_YSF] = BITS(recYsf),
};
// clang-format on

/*
 * Settings that are in no field of their own: those with a bit added later in
 * another byte, and the network pages, one bit each.
 */
static bool getSplit(const settings_t *s, const uint16_t id, int64_t *value)
{
#ifdef CONFIG_NET_SERVICES
    if ((id >= SETTING_NET_PAGE_FIRST) && (id <= SETTING_NET_PAGE_LAST)) {
        *value = settings_netPage(s, id - SETTING_NET_PAGE_FIRST);
        return true;
    }
    if ((id >= SETTING_NET_MORE_FIRST) && (id <= SETTING_NET_MORE_LAST)) {
        *value = settings_netPage(s, id - SETTING_NET_MORE_FIRST
                                         + NET_PAGE_APRS);
        return true;
    }
#endif

    switch (id) {
        case SETTING_KEY_F1:
        case SETTING_KEY_F1_LONG:
            *value = settings_keyAction(s, id == SETTING_KEY_F1_LONG);
            return true;
        case SETTING_SSTV_TX_MODE:
            *value = settings_sstvTxMode(s);
            return true;
        case SETTING_BOOT_SCREEN:
            *value = settings_bootScreen(s);
            return true;
        default:
            return false;
    }
}

static bool setSplit(settings_t *s, const uint16_t id, const int64_t value)
{
#ifdef CONFIG_NET_SERVICES
    if ((id >= SETTING_NET_PAGE_FIRST) && (id <= SETTING_NET_PAGE_LAST)) {
        settings_setNetPage(s, id - SETTING_NET_PAGE_FIRST, value != 0);
        return true;
    }
    if ((id >= SETTING_NET_MORE_FIRST) && (id <= SETTING_NET_MORE_LAST)) {
        settings_setNetPage(s, id - SETTING_NET_MORE_FIRST + NET_PAGE_APRS,
                            value != 0);
        return true;
    }
#endif

    switch (id) {
        case SETTING_KEY_F1:
        case SETTING_KEY_F1_LONG:
            settings_setKeyAction(s, id == SETTING_KEY_F1_LONG, value);
            return true;
        case SETTING_SSTV_TX_MODE:
            settings_setSstvTxMode(s, value);
            return true;
        case SETTING_BOOT_SCREEN:
            settings_setBootScreen(s, value);
            return true;
        default:
            return false;
    }
}

/*
 * A number of 16 or 32 bits is read and written in one access, as the
 * compiler does for the member itself: other threads read the settings.
 */
union __attribute__((packed)) fieldAccess {
    uint8_t byte;
    uint16_t half;
    uint32_t word;
};

static int64_t getField(const settings_t *s, const uint16_t id)
{
    const struct settingField *f = &fields[id];
    const union fieldAccess *at =
        (const union fieldAccess *)((const uint8_t *)s + (f->bit / 8));
    int64_t value;

    if (getSplit(s, id, &value))
        return value;

    if (f->width == 32)
        value = at->word;
    else if (f->width == 16)
        value = at->half;
    else
        value = (at->byte >> (f->bit % 8)) & ((1U << f->width) - 1U);

    // The highest bit is the sign: take two times its weight away
    if (f->isSigned && ((value >> (f->width - 1)) != 0))
        value -= (int64_t)1 << f->width;

    return value;
}

/*
 * Store a value already checked against the table.
 */
static void setField(settings_t *s, const uint16_t id, const int64_t value)
{
    const struct settingField *f = &fields[id];
    union fieldAccess *at =
        (union fieldAccess *)((uint8_t *)s + (f->bit / 8));

    if (setSplit(s, id, value))
        return;

    if (f->width == 32) {
        at->word = (uint32_t)value;
    } else if (f->width == 16) {
        at->half = (uint16_t)value;
    } else {
        const unsigned int shift = f->bit % 8;
        const unsigned int mask = ((1U << f->width) - 1U) << shift;
        const unsigned int bits = ((unsigned int)value << shift) & mask;
        at->byte = (uint8_t)((at->byte & ~mask) | bits);
    }
}

static const uint8_t *fieldData(const settings_t *s, const uint16_t id)
{
    return (const uint8_t *)s + (fields[id].bit / 8);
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
    if ((id == SETTING_TX_LOCK) && (value == 0) && (s->txLock != 0))
        return -EPERM;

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
    { "night_", SECTION_UI },      { "qr_", SECTION_UI },
    { "spectrum_", SECTION_UI },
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
