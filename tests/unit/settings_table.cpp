/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>

#include "core/foxhunt.h"
#include "core/scan.h"
#include "core/scope.h"
#include "core/settings_help.h"
#include "core/settings_table.h"
#include "settings_bits.h"
#include "core/utils.h"
#include "protocols/data/sstv.h"
#include "ui/ui_default.h"

/*
 * The setting ids are a protocol: this list pins every name to its id.
 * Append new settings at the end, never edit or reorder the list.
 */
static const char *const NAMES[] = {
    "brightness",
    "contrast",
    "sql_level",
    "vox_level",
    "utc_offset_30min",
    "gps_enabled",
    "callsign",
    "display_timer",
    "m17_can",
    "vp_level",
    "vp_phonetic",
    "macro_latch",
    "m17_can_rx",
    "m17_dest",
    "battery_icon",
    "gps_set_time",
    "m17_meta_text",
    "dmr_id",
    "dmr_tg_filter",
    "dmr_cc_any",
    "rtty_text",
    "pocsag_ric",
    "pocsag_baud",
    "pocsag_text",
    "ook1_name",
    "ook1_code",
    "ook1_pulse_us",
    "ook1_repeats",
    "ook1_protocol",
    "ook1_argument",
    "ook1_extra",
    "ook1_configured",
    "ook2_name",
    "ook2_code",
    "ook2_pulse_us",
    "ook2_repeats",
    "ook2_protocol",
    "ook2_argument",
    "ook2_extra",
    "ook2_configured",
    "ook3_name",
    "ook3_code",
    "ook3_pulse_us",
    "ook3_repeats",
    "ook3_protocol",
    "ook3_argument",
    "ook3_extra",
    "ook3_configured",
    "ook4_name",
    "ook4_code",
    "ook4_pulse_us",
    "ook4_repeats",
    "ook4_protocol",
    "ook4_argument",
    "ook4_extra",
    "ook4_configured",
    "ook_profile",
    "rtty_sms",
    "rtty_sms_source",
    "rtty_sms_destination",
    "rtty_sms_sequence",
    "cw_text",
    "cw_wpm",
    "pocsag_own_ric",
    "cw_keying",
    "aprs_to",
    "aprs_text",
    "tx_power_level",
    "tx_power_custom",
    "pulse_pa_hold",
    "pulse_pa_lead_ms",
    "sql_dbm",
    "rssi_offset_vhf",
    "rssi_offset_uhf",
    "tone_tail",
    "tone_tail_ms",
    "sstv_speaker",
    "scope_step",
    "scope_bins",
    "scope_waterfall",
    "fox_beep",
    "fox_pitch",
    "scope_wrap",
    "scope_settle",
    "scope_keep_first",
    "scope_decay",
    "scope_range",
    "fox_volume",
    "fox_top",
    "fox_period",
    "m17_deviation_hz",
    "ysf_deviation_hz",
    "dmr_deviation_hz",
    "chip_path",
    "chip_rx_invert_vhf",
    "chip_rx_invert_uhf",
    "chip_tx_invert",
    "chip_rx_gain",
    "chip_idle",
    "chip_dibits",
    "chip_timeout",
    "scan_resume",
    "scan_ptt",
    "scan_priority_on_stop",
    "scan_hang_100ms",
    "scan_dwell_100ms",
    "scan_lower_hz",
    "scan_upper_hz",
    "scan_priority",
    "scan_priority_time_s",
    "scan_skip",
    "scan_guard_10ms",
    "scan_listen_fm_10ms",
    "scan_listen_tone_10ms",
    "scan_listen_dmr_10ms",
    "scan_listen_m17_10ms",
    "scan_listen_ysf_10ms",
    "dual_watch",
    "dual_mode",
    "dual_quiet_100ms",
    "dual_interval_100ms",
    "dual_vfo_b",
    "dual_hang_100ms",
    "dual_guard_10ms",
    "dual_alert",
    "dual_ptt",
    "log_flush_rx",
    "log_period",
    "log_level",
    "log_ring",
    "fm_mic_gain_db",
    "dmr_mic_gain",
    "dmr_tx_shift_100hz",
    "pocsag_tx_shift_100hz",
    "ysf_preamble",
    "sql_hysteresis",
    "tone_tail_dcs",
    "smeter_scale",
    "long_press",
    "usb_files_exit",
    "bandplan_region",
    "shift_auto",
    "event_log",
    "tx_status",
    "tx_timer",
    "m17_cmd_send",
    "m17_cmd_length",
    "m17_busy_wait",
    "sstv_save",
    "sstv_keep",
    "screenshot_key",
    "csv_merge",
    "menu_memory",
    "text_scroll",
    "sql_step",
    "sql_auto_margin",
    "rec_auto",
    "rec_fm",
    "rec_m17",
    "rec_dmr",
    "rec_manual_dir",
    "rec_fm_format",
    "rec_memo_format",
    "rec_fm_tx",
    "rec_rx_stops_play",
    "rec_commit",
    "rec_hang",
    "rec_min_free",
    "tx_low_trim",
    "key_f1",
    "key_f1_long",
    "gps_format",
    "gps_trip_to",
    "battery_trim",
    "scope_peaks_off",
    "usb_sound",
    "tot_alert",
    "tx_timer_end",
    "ptt_toggle",
    "tone_search_tx",
    "aprs_digi",
    "sql_mode",
    "noise_sql",
    "gpx_log",
    "usb_sound_tx",
    "theme",
    "theme_background",
    "theme_text",
    "theme_dim",
    "theme_accent",
    "theme_highlight",
    "theme_warning",
    "theme_bar",
    "theme_good",
    "theme_grid",
    "pocsag_ric_filter",
    "kiss_tx",
    "dmr_alias_tx",
    "dmr_radio_check_reply",
    "dmr_call_alert_ack",
    "dmr_emergency",
    "dmr_cc_finder",
    "mesh_relay",
    "mesh_ack",
    "mesh_ttl",
    "audio_rate",
    "file_rx",
    "ptt_text",
    "sstv_tx_mode",
    "rec_wav_format",
    "usb_sound_spk",
    "usb_sound_48k",
    "pocsag_save",
    "volume_lock",
    "roger_beep",
    "selcall_std",
    "selcall_when",
    "selcall_id",
    "tone_search_kind",
    "pin",
    "blackout",
    "usb_vox_hang",
    "scan_delete",
    "scope_capture",
    "scan_list_off",
    "gps_survey",
    "dmr_data_ack",
    "usb_net_tx",
    "dmr_udp_compress",
    "selcall_rx",
    "fm_data_id",
    "mdc_tx",
    "mdc_id",
    "mdc_delay",
    "kiss_serial",
    "home_screen",
    "boot_screen",
    "games_radio",
    "dmr_ping_reply",
    "m17_speed",
    "m17_preamble",
    "share_spare",
    "auto_lock",
    "lock_ptt",
    "vox_hang",
    "dmr_reply",
    "dmr_admit",
    "dmr_tones",
    "fm_admit",
    "battery_warn",
    "standby",
    "standby_time",
    "standby_tx",
    "script_tx",
    "script_boot",
    "script_tx_time",
    "script_tx_share",
    "script_tx_low_hz",
    "script_tx_high_hz",
    "rx_save",
    "rx_save_sleep",
    "net_services",
    "net_change",
    "net_password",
    "net_page_position",
    "net_page_messages",
    "net_page_calls",
    "net_page_log",
    "net_page_contacts",
    "net_page_channels",
    "net_page_recordings",
    "net_page_pictures",
    "net_page_details",
    "net_page_scripts",
    "net_page_www",
    "net_page_board",
    "net_page_config",
    "net_page_run",
    "net_page_files",
    "net_air",
    "net_air_change",
    "net_air_hostlink",
    "net_air_errors",
    "net_air_contacts",
    "net_air_time",
    "net_air_share",
    "net_address",
    "net_ip",
    "aprs_fec",
    "same_rx",
    "sat_doppler",
    "sat_min_elevation",
    "radar_course_up",
    "gps_fixed",
    "gps_fixed_lat",
    "gps_fixed_lon",
    "rec_missed",
    "cw_train_speed",
    "cw_train_lesson",
    "dmr_preamble",
    "dtmf_keys",
    "freq_trim",
    "standby_start",
    "standby_pin",
    "aprs_beacon",
    "aprs_move",
    "aprs_ack",
    "aprs_path",
    "msg_repeat",
    "dmr_roam",
    "dmr_roam_wake",
    "dmr_position_tx",
    "dmr_voice_level",
    "ysf_dgid_tx",
    "ysf_dgid_rx",
    "ook_rx",
    "ook_rx_level",
    "converter_on",
    "converter_offset",
    "converter_tx",
    "rx_bass",
    "rx_mid",
    "rx_treble",
    "rx_notch",
    "rx_notch_hz",
    "parrot",
    "parrot_pause",
    "parrot_id",
    "relay_time",
    "relay_share",
    "gateway",
    "gateway_channel",
    "remote_status",
    "msg_encrypt",
    "net_dns",
    "net_way",
    "net_shell",
    "net_chat",
    "schedule_alert",
    "schedule_tune",
    "net_air_usb",
    "net_air_id",
    "tx_in_menus",
    "tx_own",
    "dtmf_rx",
    "code_sql",
    "code_sql_hold",
    "code_sql_beep",
    "dtmf_code",
    "aprs_smart",
    "aprs_slow",
    "aprs_fast",
    "aprs_decay",
    "aprs_symbol",
    "aprs_comment",
    "aprs_data",
    "aprs_ssid",
    "aprs_frequency",
    "aprs_power",
    "aprs_wide",
    "channel_digits",
    "net_page_aprs",
    "net_page_pocsag",
    "net_page_sensors",
    "net_page_sonde",
    "net_page_warnings",
    "net_page_signal",
    "net_page_satellites",
    "net_page_chat",
    "net_page_games",
    "net_page_about",
    "net_write",
    "net_air_write",
    "gps_fixed_send",
    "nxdn_rate",
    "nxdn_rx_ran",
    "nxdn_tx_ran",
    "nxdn_id",
    "nxdn_dest",
    "nxdn_private",
    "dstar_tx",
    "dstar_suffix",
    "dstar_ur",
    "dstar_rpt1",
    "dstar_rpt2",
    "dstar_text",
    "marine_rx",
    "pager_rx",
    "over_report",
    "roll_quiet",
    "dual_list",
    "dual_round",
    "shortcuts",
    "zone_auto",
    "battery_log",
    "night_mode",
    "night_theme",
    "night_from",
    "night_to",
    "safe_start",
    "safe_start_time",
    "safe_start_volume",
    "idle_off",
    "idle_off_rx",
    "fox_history",
    "fox_log",
    "boot_time",
    "qr_content",
    "spectrum_peaks",
    "mic_comp",
    "lone_time",
    "lone_answer",
    "lone_alarm",
    "same_places",
    "same_sound",
    "net_read_password",
    "msg_notice",
    "msg_sound",
    "rx_all",
    "rx_all_hold",
    "rx_all_fm",
    "hotspot_tx",
    "tx_lock",
    "auto_tx_minute",
    "auto_tx_hour",
    "pocsag_copies",
    "aprs_4800",
    "sat_picture",
    "fox_ear",
    "net_edit",
    "volume_fine",
    "volume_range",
    "volume_low",
    "msg_modes",
    "msg_rows",
    "file_retry",
    "rec_ysf",
};

static bool isNumber(const struct settingInfo *info)
{
    return (info->type == SETTING_INT) || (info->type == SETTING_UINT);
}

static int64_t minOf(const struct settingInfo *info)
{
    if (info->type == SETTING_UINT)
        return (uint32_t)info->min;
    return info->min;
}

static int64_t maxOf(const struct settingInfo *info)
{
    if (info->type == SETTING_UINT)
        return (uint32_t)info->max;
    return info->max;
}

/*
 * Settings with a check beyond the range: left out of the range sweeps.
 */
static bool special(const uint16_t id)
{
    return (id == SETTING_POCSAG_BAUD) || (id == SETTING_SCAN_LOWER)
        || (id == SETTING_SCAN_UPPER) || (id == SETTING_APRS_FREQUENCY);
}

TEST_CASE("Settings table ids and names", "[settings]")
{
    REQUIRE(ARRAY_SIZE(NAMES) == SETTING_COUNT);
    REQUIRE(settings_info(SETTING_COUNT) == nullptr);

    std::set<std::string> seen;
    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        const struct settingInfo *info = settings_info(id);
        REQUIRE(info != nullptr);
        REQUIRE(info->name != nullptr);
        INFO("id " << id);
        REQUIRE(strcmp(info->name, NAMES[id]) == 0);
        REQUIRE(strlen(info->name) < 32);
        REQUIRE(seen.insert(info->name).second);
        REQUIRE(info->type <= SETTING_BYTES);
        if (isNumber(info)) {
            REQUIRE(info->step >= 1);
            REQUIRE(minOf(info) <= maxOf(info));
        } else {
            REQUIRE(info->max > 0);
        }
    }
}

TEST_CASE("Settings table ranges match the feature tables", "[settings]")
{
    REQUIRE(settings_info(SETTING_SCOPE_STEP)->max == scope_stepCount() - 1);
    REQUIRE(settings_info(SETTING_SCOPE_BINS)->max
            == scope_binCountCount() - 1);
    REQUIRE(settings_info(SETTING_SCOPE_SETTLE)->max
            == scope_settleCount() - 1);
    REQUIRE(settings_info(SETTING_SCOPE_DECAY)->max == scope_decayCount() - 1);
    REQUIRE(settings_info(SETTING_SCOPE_RANGE)->max == scope_rangeCount() - 1);
    REQUIRE(settings_info(SETTING_FOX_PITCH)->max
            == foxhunt_pitchRangeCount() - 1);
    REQUIRE(settings_info(SETTING_FOX_VOLUME)->max
            == foxhunt_volumeCount() - 1);
    REQUIRE(settings_info(SETTING_FOX_TOP)->max == foxhunt_topCount() - 1);
    REQUIRE(settings_info(SETTING_FOX_PERIOD)->max
            == foxhunt_periodCount() - 1);
    REQUIRE(settings_info(SETTING_TX_TIMER)->max == TX_TIMER_CHOICES - 1);
    REQUIRE(settings_info(SETTING_M17_CMD_LENGTH)->max == M17_CMD_LENGTH_25);
    REQUIRE(settings_info(SETTING_M17_BUSY_WAIT)->max == M17_BUSY_WAIT_10S);
}

TEST_CASE("Settings table defaults are in range", "[settings]")
{
    settings_t s = default_settings;

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        const struct settingInfo *info = settings_info(id);
        int64_t value;
        if (isNumber(info) == false)
            continue;
        INFO(info->name);
        REQUIRE(settings_getNumber(&s, id, &value) == 0);
        // Default 4100, above the 12-bit DAC: the driver clamps it
        if (id == SETTING_TX_POWER_CUSTOM)
            continue;
        REQUIRE(settings_setNumber(&s, id, value) == 0);
    }
}

TEST_CASE("Settings help names every value of a choice", "[settings]")
{
    // The settings screens and settings.ini show these names by value
    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        const struct settingInfo *info = settings_info(id);
        char choices[HELP_SIZE];
        if ((isNumber(info) == false)
            || (settings_help(id, HELP_CHOICES, choices, sizeof(choices)) == 0))
            continue;
        INFO(info->name);
        int64_t names = 1;
        for (const char *c = choices; *c != '\0'; c++)
            names += (*c == '|') ? 1 : 0;
        REQUIRE(names == ((maxOf(info) - minOf(info)) / info->step) + 1);
    }
}

TEST_CASE("Settings table numbers hold their whole range", "[settings]")
{
    settings_t s = default_settings;

    // Every field at its limit, then read back: a field too narrow for its
    // range, or two ids on one field, show up here
    for (int limit = 0; limit < 2; limit++) {
        for (uint16_t id = 0; id < SETTING_COUNT; id++) {
            const struct settingInfo *info = settings_info(id);
            if ((isNumber(info) == false) || special(id))
                continue;
            int64_t value = limit ? maxOf(info) : minOf(info);
            value -= (value - minOf(info)) % info->step;
            INFO(info->name << " = " << value);
            REQUIRE(settings_setNumber(&s, id, value) == 0);
        }
        for (uint16_t id = 0; id < SETTING_COUNT; id++) {
            const struct settingInfo *info = settings_info(id);
            if ((isNumber(info) == false) || special(id))
                continue;
            int64_t want = limit ? maxOf(info) : minOf(info);
            want -= (want - minOf(info)) % info->step;
            int64_t value;
            INFO(info->name);
            REQUIRE(settings_getNumber(&s, id, &value) == 0);
            REQUIRE(value == want);
        }
    }
}

TEST_CASE("Settings table sets one field at a time", "[settings]")
{
    // Each number on its own, from the defaults: every other number keeps
    // its value, so a setter that falls through to the next case shows up
    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        const struct settingInfo *info = settings_info(id);
        if ((isNumber(info) == false) || special(id))
            continue;

        // Several values, as a stray write may truncate to the default
        const int64_t tries[] = {
            minOf(info),
            minOf(info) + info->step,
            maxOf(info),
        };
        for (int64_t value : tries) {
            if (value > maxOf(info))
                continue;
            value -= (value - minOf(info)) % info->step;
            settings_t s = default_settings;
            INFO(info->name << " = " << value);
            REQUIRE(settings_setNumber(&s, id, value) == 0);

            for (uint16_t other = 0; other < SETTING_COUNT; other++) {
                const struct settingInfo *o = settings_info(other);
                if ((other == id) || (isNumber(o) == false) || special(other))
                    continue;
                int64_t want, got;
                settings_t d = default_settings;
                INFO("then " << o->name);
                REQUIRE(settings_getNumber(&d, other, &want) == 0);
                REQUIRE(settings_getNumber(&s, other, &got) == 0);
                REQUIRE(got == want);
            }
        }
    }
}

TEST_CASE("Settings table refuses values out of range", "[settings]")
{
    settings_t s = default_settings;

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        const struct settingInfo *info = settings_info(id);
        if ((isNumber(info) == false) || special(id))
            continue;
        INFO(info->name);
        REQUIRE(settings_setNumber(&s, id, minOf(info) - 1) == -ERANGE);
        REQUIRE(settings_setNumber(&s, id, maxOf(info) + 1) == -ERANGE);
        if (info->step > 1)
            REQUIRE(settings_setNumber(&s, id, minOf(info) + 1) == -ERANGE);
    }

    REQUIRE(memcmp(&s, &default_settings, sizeof(s)) == 0);
}

TEST_CASE("Settings table special checks", "[settings]")
{
    settings_t s = default_settings;
    int64_t value;

    REQUIRE(settings_setNumber(&s, SETTING_POCSAG_BAUD, 1000) == -ERANGE);
    REQUIRE(settings_setNumber(&s, SETTING_POCSAG_BAUD, 512) == 0);
    REQUIRE(s.pocsag_baud == 512);

    REQUIRE(settings_setNumber(&s, SETTING_SCAN_LOWER, 100) == -ERANGE);
    REQUIRE(settings_setNumber(&s, SETTING_SCAN_LOWER, 300000000) == -ERANGE);
    REQUIRE(settings_setNumber(&s, SETTING_SCAN_LOWER, 144000000) == 0);
    REQUIRE(settings_setNumber(&s, SETTING_SCAN_UPPER, 146000000) == 0);
    REQUIRE(settings_setNumber(&s, SETTING_SCAN_UPPER, 0) == 0);
    REQUIRE(s.scanLower == 144000000);
    REQUIRE(s.scanUpper == 0);

    REQUIRE(settings_setNumber(&s, SETTING_OOK3_CODE, UINT32_MAX) == 0);
    REQUIRE(s.ook_profiles[2].code == UINT32_MAX);
    REQUIRE(settings_setNumber(&s, SETTING_SCAN_LISTEN_DMR, 40) == 0);
    REQUIRE(s.scanListen[SCAN_LISTEN_KIND_DMR] == 40);
    REQUIRE(settings_setNumber(&s, SETTING_FM_MIC_GAIN, 6) == 0);
    REQUIRE(s.fmMicGain == 6);

    REQUIRE(settings_getNumber(&s, SETTING_CALLSIGN, &value) == -EINVAL);
    REQUIRE(settings_setNumber(&s, SETTING_CALLSIGN, 1) == -EINVAL);
    REQUIRE(settings_getNumber(&s, SETTING_COUNT, &value) == -ENOENT);
    REQUIRE(settings_setNumber(&s, SETTING_COUNT, 0) == -ENOENT);
}

TEST_CASE("Settings table strings and bytes", "[settings]")
{
    settings_t s = default_settings;
    const uint8_t call[] = "AB1CDE";

    REQUIRE(settings_setData(&s, SETTING_CALLSIGN, call, 6) == 0);
    REQUIRE(strcmp(s.callsign, "AB1CDE") == 0);
    REQUIRE(settings_getData(&s, SETTING_CALLSIGN)
            == (const uint8_t *)s.callsign);

    // Nine characters fit a ten byte field, ten do not
    const uint8_t longCall[] = "ABCDEFGHIJ";
    REQUIRE(settings_setData(&s, SETTING_CALLSIGN, longCall, 9) == 0);
    REQUIRE(strcmp(s.callsign, "ABCDEFGHI") == 0);
    REQUIRE(settings_setData(&s, SETTING_CALLSIGN, longCall, 10) == -EINVAL);

    const uint8_t control[] = { 'A', 0x01 };
    REQUIRE(settings_setData(&s, SETTING_CALLSIGN, control, 2) == -EINVAL);
    REQUIRE(settings_setData(&s, SETTING_CALLSIGN, call, 0) == 0);
    REQUIRE(s.callsign[0] == '\0');

    // A digits-only string takes digits and nothing else
    REQUIRE(strcmp(s.selcallId, "00000") == 0);
    const uint8_t id[] = "12345";
    REQUIRE(settings_setData(&s, SETTING_SELCALL_ID, id, 5) == 0);
    REQUIRE(strcmp(s.selcallId, "12345") == 0);
    const uint8_t badId[] = "12a45";
    REQUIRE(settings_setData(&s, SETTING_SELCALL_ID, badId, 5) == -EINVAL);
    REQUIRE(settings_setData(&s, SETTING_SELCALL_ID, id, 6) == -EINVAL);
    REQUIRE(strcmp(s.selcallId, "12345") == 0);

    // A PIN is empty, or 4 to 8 digits
    REQUIRE(s.pin[0] == '\0');
    const uint8_t pin[] = "123456789";
    REQUIRE(settings_setData(&s, SETTING_PIN, pin, 3) == -EINVAL);
    REQUIRE(settings_setData(&s, SETTING_PIN, pin, 4) == 0);
    REQUIRE(strcmp(s.pin, "1234") == 0);
    REQUIRE(settings_setData(&s, SETTING_PIN, pin, 8) == 0);
    REQUIRE(settings_setData(&s, SETTING_PIN, pin, 9) == -EINVAL);
    REQUIRE(settings_setData(&s, SETTING_PIN, pin, 0) == 0);
    REQUIRE(s.pin[0] == '\0');

    // A network password is empty, or 6 to 20 characters
    const uint8_t password[] = "correct horse battery";
    REQUIRE(s.netPassword[0] == '\0');
    REQUIRE(settings_setData(&s, SETTING_NET_PASSWORD, password, 5) == -EINVAL);
    REQUIRE(settings_setData(&s, SETTING_NET_PASSWORD, password, 20) == 0);
    REQUIRE(settings_setData(&s, SETTING_NET_PASSWORD, password, 21)
            == -EINVAL);
    REQUIRE(strcmp(s.netPassword, "correct horse batter") == 0);

    const uint8_t ip[] = "44.128.100.200/24";
    REQUIRE(settings_setData(&s, SETTING_NET_IP, ip, sizeof(ip) - 1) == 0);
    REQUIRE(strcmp(s.netIp, "44.128.100.200/24") == 0);
    REQUIRE(settings_setData(&s, SETTING_NET_IP, ip, 0) == 0);

    const uint8_t name[] = "Gate";
    REQUIRE(settings_setData(&s, SETTING_OOK2_NAME, name, 4) == 0);
    REQUIRE(strcmp(s.ook_profiles[1].name, "Gate") == 0);

    uint8_t skip[sizeof(s.scanSkip)] = { 0 };
    skip[0] = 5;
    REQUIRE(settings_setData(&s, SETTING_SCAN_SKIP, skip, sizeof(skip)) == 0);
    REQUIRE(s.scanSkip[0] == 5);
    REQUIRE(settings_setData(&s, SETTING_SCAN_SKIP, skip, 2) == -EINVAL);

    uint8_t vfo[sizeof(channel_t)] = { 0 };
    REQUIRE(settings_setData(&s, SETTING_DUAL_VFO_B, vfo, sizeof(vfo))
            == -EPERM);
    REQUIRE(settings_getData(&s, SETTING_DUAL_VFO_B)
            == (const uint8_t *)&s.dualVfoB);

    REQUIRE(settings_getData(&s, SETTING_BRIGHTNESS) == nullptr);
    REQUIRE(settings_setData(&s, SETTING_BRIGHTNESS, call, 1) == -EINVAL);
    REQUIRE(settings_setData(&s, SETTING_COUNT, call, 1) == -ENOENT);
}

TEST_CASE("WAV format uses reserved settings bits", "[settings][recorder]")
{
    settings_t s = {};
    s.audioRate = 1;
    s.pttText = 1;
    settings_setSstvTxMode(&s, 2);
    const settings_t before = s;

    s.recWavFormat = REC_WAV_ULAW;
    const auto *oldBytes = reinterpret_cast<const uint8_t *>(&before);
    const auto *newBytes = reinterpret_cast<const uint8_t *>(&s);
    // The audio byte is the one before volumeLock
    const size_t audio = offsetof(settings_t, volumeLock) - 1;
    REQUIRE(memcmp(oldBytes, newBytes, audio) == 0);
    REQUIRE(memcmp(oldBytes + audio + 1, newBytes + audio + 1,
                   sizeof(s) - audio - 1) == 0);
    REQUIRE((oldBytes[audio] ^ newBytes[audio]) == 0x20);
    REQUIRE(s.audioRate == 1);
    REQUIRE(s.pttText == 1);
    REQUIRE(settings_sstvTxMode(&s) == 2);
}

TEST_CASE("SSTV TX modes past the third use reserved settings bits",
          "[settings][sstv]")
{
    // The audio byte is the one before volumeLock, the first modes bits 2-3
    const size_t audio = offsetof(settings_t, volumeLock) - 1;

    for (uint8_t mode = 0; mode < SSTV_MODES; mode++) {
        CAPTURE(mode);
        settings_t s = {};
        s.recWavFormat = 3;
        REQUIRE(settings_setNumber(&s, SETTING_SSTV_TX_MODE, mode) == 0);

        int64_t value = -1;
        REQUIRE(settings_getNumber(&s, SETTING_SSTV_TX_MODE, &value) == 0);
        REQUIRE(value == mode);
        REQUIRE(s.recWavFormat == 3);
        if (mode < 4) {
            const auto *bytes = reinterpret_cast<const uint8_t *>(&s);
            REQUIRE(bytes[audio] == ((mode << 2) | 0x30));
        }
    }

    settings_t s = {};
    REQUIRE(settings_setNumber(&s, SETTING_SSTV_TX_MODE, SSTV_MODES) < 0);
}

/*
 * Set the bits of the field and no other, which has the place that
 * scripts/settings_bits.py worked out.
 */
#define CHECK_BIT_FIELD(name)                                           \
    {                                                                   \
        settings_t s;                                                   \
        uint8_t want[sizeof(s)] = {};                                   \
        memset(&s, 0, sizeof(s));                                       \
        s.name = (1U << SETTINGS_WIDTH_##name) - 1U;                    \
        for (size_t i = 0; i < SETTINGS_WIDTH_##name; i++) {            \
            const size_t bit = SETTINGS_BIT_##name + i;                 \
            want[bit / 8] |= 1U << (bit % 8);                           \
        }                                                               \
        INFO(#name);                                                    \
        CHECK(memcmp(&s, want, sizeof(s)) == 0);                        \
    }

TEST_CASE("Every bit field of the settings is where the table has it",
          "[settings]")
{
    REQUIRE(SETTINGS_BITS_SIZE == sizeof(settings_t));
    SETTINGS_BIT_FIELDS(CHECK_BIT_FIELD)
}

TEST_CASE("The first and the last bit of a setting", "[settings]")
{
    settings_t s;
    int64_t value;

    // Numbers with a sign, at the ends of their type
    memset(&s, 0, sizeof(s));
    s.utc_timezone = -24;
    s.gpsFixedLat = INT32_MIN;
    s.gpsFixedLon = -1;
    s.dmr_id = UINT32_MAX;
    s.pocsag_baud = UINT16_MAX;
    s.dmrVoiceLevel = 7;
    REQUIRE(settings_getNumber(&s, SETTING_UTC_TIMEZONE, &value) == 0);
    CHECK(value == -24);
    REQUIRE(settings_getNumber(&s, SETTING_GPS_FIXED_LAT, &value) == 0);
    CHECK(value == INT32_MIN);
    REQUIRE(settings_getNumber(&s, SETTING_GPS_FIXED_LON, &value) == 0);
    CHECK(value == -1);
    REQUIRE(settings_getNumber(&s, SETTING_DMR_ID, &value) == 0);
    CHECK(value == UINT32_MAX);
    REQUIRE(settings_getNumber(&s, SETTING_POCSAG_BAUD, &value) == 0);
    CHECK(value == UINT16_MAX);
    REQUIRE(settings_getNumber(&s, SETTING_DMR_VOICE_LEVEL, &value) == 0);
    CHECK(value == 7);
}
