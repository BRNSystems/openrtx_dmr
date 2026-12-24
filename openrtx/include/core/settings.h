/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_H
#define SETTINGS_H

#include "hwconfig.h"
#include <stdbool.h>
#include "protocols/data/cw.h"
#include "protocols/data/ook.h"
#include "core/tx_power.h"
#include "core/cps.h"

typedef enum
{
    TIMER_OFF =  0,
    TIMER_5S  =  1,
    TIMER_10S =  2,
    TIMER_15S =  3,
    TIMER_20S =  4,
    TIMER_25S =  5,
    TIMER_30S =  6,
    TIMER_1M  =  7,
    TIMER_2M  =  8,
    TIMER_3M  =  9,
    TIMER_4M  = 10,
    TIMER_5M  = 11,
    TIMER_15M = 12,
    TIMER_30M = 13,
    TIMER_45M = 14,
    TIMER_1H  = 15
}
display_timer_t;

/**
 * Tail of an FM transmission with a TX tone (docs/specs/tone-tail.md).
 */
enum toneTailMode {
    TONE_TAIL_OFF = 0, ///< Carrier off at PTT release.
    TONE_TAIL_ON  = 1, ///< DCS turn-off code or no CTCSS tone, then off.
};

/**
 * Tail length limits and step, in ms.
 */
enum toneTailTime {
    TONE_TAIL_MIN_MS     = 50,
    TONE_TAIL_MAX_MS     = 1000,
    TONE_TAIL_STEP_MS    = 50,
    TONE_TAIL_DEFAULT_MS = 200,
};

/**
 * Channels the scan can mark to skip while the settings hold them
 * (core/scan_skip.h).
 */
#define SCAN_SKIP_SLOTS 32

/**
 * Listening times of the scan in the settings, one per enum scanListenKind
 * (core/scan.h).
 */
#define SCAN_LISTEN_SLOTS 5

typedef struct
{
    uint8_t brightness;           // Display brightness
    uint8_t contrast;             // Display contrast
    uint8_t sqlLevel;             // Squelch level
    uint8_t voxLevel;             // Vox level
    int8_t  utc_timezone;         // Timezone, in units of half hours
    bool    gps_enabled;          // GPS active
    char    callsign[10];         // Plaintext callsign
    uint8_t display_timer   : 4,  // Standby timer
            m17_can         : 4;  // M17 CAN
    uint8_t vpLevel         : 3,  // Voice prompt level
            vpPhoneticSpell : 1,  // Phonetic spell enabled
            macroMenuLatch  : 1,  // Automatic latch of macro menu
            _reserved       : 3;
    bool    m17_can_rx;           // Check M17 CAN on RX
    char    m17_dest[10];         // M17 destination
    bool    showBatteryIcon;      // Battery display true: icon, false: percentage
    bool    gpsSetTime;           // Use GPS to ajust RTC time
    char    M17_meta_text[53];    // M17 Meta Text to send
    uint32_t dmr_id;              // Own DMR ID, 0 when not set
    uint8_t dmr_tgFilter    : 2,  // DMR talkgroup filter, enum dmrTgFilter
            dmr_ccAny       : 1,  // DMR: receive any colour code
            _reserved2      : 5;
    char rtty_text[53];           // Direct RTTY message text
    uint32_t pocsag_ric;          // POCSAG destination capcode
    uint16_t pocsag_baud;             // POCSAG baud rate
    char pocsag_text[41];             // POCSAG text, 40 chars plus NUL
    struct ook_remote_profile ook_profiles[OOK_REMOTE_PROFILE_COUNT];
    uint8_t ook_selected_profile;     // Selected OOK remote profile
    bool rtty_sms_enabled;            // Wrap RTTY text in SMS envelope
    uint32_t rtty_sms_source;         // 24-bit sender ID
    uint32_t rtty_sms_destination;    // 24-bit destination ID
    uint8_t rtty_sms_sequence;        // SMS packet sequence number
    char cw_text[53];                 // CW message, 52 characters plus NUL
    uint8_t cw_wpm;                   // CW sending speed in words per minute
    uint32_t pocsag_own_ric;           // POCSAG receive RIC; zero accepts all
    uint8_t cw_keying;                 // enum cw_keying_mode
    char aprs_message_to[10];           // APRS message addressee
    char aprs_message_text[68];         // APRS text, 67 characters plus NUL
    uint8_t masterTxPowerLevel;          // enum tx_power_level
    uint16_t masterTxPowerCustom;        // 12-bit DAC APC value for +W-
    bool pulse_pa_hold;                  // OOK/CW: keep PA on, key APC only
    uint16_t pulse_pa_lead_ms;           // OOK/CW: TX start to first pulse
    int8_t  sqlDbm;                      // Squelch in dBm, core/rssi.h
    int8_t  rssiOffsetVhf;               // RSSI correction below 300 MHz, dB
    int8_t  rssiOffsetUhf;               // RSSI correction from 300 MHz, dB
    uint8_t toneTail        : 2,         // enum toneTailMode
            _reserved3      : 6;
    uint16_t toneTailMs;                 // Tail length, ms
    uint8_t scanResume      : 2,         // enum scanResume, core/scan.h
            scanPtt         : 1,         // enum scanPtt, core/scan.h
            scanPriorityOnStop : 1,      // Priority looks on a stop too
            _reserved4      : 4;
    uint8_t scanHang;                    // Scan hang time, 100 ms units
    uint8_t scanDwell;                   // Scan dwell time, 100 ms units
    uint32_t scanLower;                  // VFO scan lower edge, Hz
    uint32_t scanUpper;                  // VFO scan upper edge, Hz
    uint16_t scanPriority;               // Priority channel + 1, 0: none
    uint8_t scanPriorityTime;            // Priority look interval, s
    uint16_t scanSkip[SCAN_SKIP_SLOTS];  // Skipped channels + 1, 0: free
    uint8_t scanGuard;                   // Ignore activity after a retune, 10 ms
    uint8_t scanListen[SCAN_LISTEN_SLOTS]; // enum scanListenKind, 10 ms
    uint8_t dualWatch       : 1,         // Dual watch on
            dualMode        : 1,         // enum dualMode, core/dualwatch.h
            _reserved5      : 6;
    uint8_t dualQuiet;                   // Home quiet before peeks, 100 ms
    uint8_t dualInterval;                // Time between peeks, 100 ms
    channel_t dualVfoB;                  // VFO of side B
    uint8_t dualHang;                    // Hold after the signal, 100 ms
    uint8_t dualGuard;                   // Settling after a retune, 10 ms
    uint8_t dualAlert       : 2,         // enum dualAlert, core/dualwatch.h
            dualPtt         : 1,         // enum dualPtt, core/dualwatch.h
            _reserved6      : 5;
}
__attribute__((packed)) settings_t;


static const settings_t default_settings =
{
    100,                          // Brightness
#ifdef CONFIG_SCREEN_CONTRAST
    CONFIG_DEFAULT_CONTRAST,      // Contrast
#else
    255,                          // Contrast
#endif
    4,                            // Squelch level, 4 = S3
    0,                            // Vox level
    0,                            // UTC Timezone
    false,                        // GPS enabled
    "N0CALL",                     // Default callsign
    TIMER_30S,                    // 30 seconds
    0,                            // M17 CAN
    0,                            // Voice prompts off
    0,                            // Phonetic spell off
    1,                            // Automatic latch of macro menu enabled
    0,                            // not used
    false,                        // Check M17 CAN on RX
    "",                           // Empty M17 destination
    false,                        // Display battery icon
    false,                        // Update RTC with GPS
    "OpenRTX",                    // Default M17 meta text
    0,                            // DMR ID not set
    1,                            // DMR filter: channel talkgroup and RX group
    0,                            // DMR: channel colour code only
    0,                            // not used
    "",                           // Empty RTTY text
    0,                            // POCSAG destination capcode
    1200,                         // POCSAG baud rate
    "",                           // Empty POCSAG message text
    {
        {"Remote 1", 0U, 350U, 5U, OOK_PROTOCOL_EV1527, 0U, 0U, false},
        {"Remote 2", 0U, 350U, 5U, OOK_PROTOCOL_EV1527, 0U, 0U, false},
        {"Remote 3", 0U, 350U, 5U, OOK_PROTOCOL_EV1527, 0U, 0U, false},
        {"Remote 4", 0U, 350U, 5U, OOK_PROTOCOL_EV1527, 0U, 0U, false},
    },
    0U,
    false,
    0U,
    0U,
    0U,
    "TEST",
    20U,
    0U,
    CW_KEYING_CARRIER,
    "",
    "",
    TX_POWER_1_W,
    4100U,
    false,                        // OOK/CW: key PA and APC together
    0U,                           // OOK/CW: no delay before first pulse
    -110,                         // Squelch -110 dBm, the old level 4
    0,                            // No RSSI correction on VHF
    0,                            // No RSSI correction on UHF
    TONE_TAIL_OFF,                // No tone tail
    0,                            // not used
    TONE_TAIL_DEFAULT_MS,         // Tone tail length
    0,                            // Scan resumes when the carrier drops
    0,                            // PTT while seeking: back to the start
    1,                            // Priority looks on a stop too
    0,                            // not used
    20,                           // Scan hang time 2 s
    50,                           // Scan dwell time 5 s
    0,                            // VFO scan edges not set: the VFO's band
    0,
    0,                            // No priority channel
    2,                            // Priority look every 2 s
    { 0 },                        // No skipped channel
    9,                            // Scan guard 90 ms
    { 6, 25, 36, 16, 20 },        // Listen FM, tone, DMR, M17, YSF (10 ms)
    0,                            // Dual watch off
    0,                            // Dual watch switches to a signal on B
    0,                            // not used
    30,                           // Dual watch quiet time 3 s
    15,                           // Dual watch peek interval 1.5 s
    {                             // Side B VFO: set from the hardware bands
        0, 0, 0, 0, 0, 0, 0, 0, 0, "", "",
        { 0, 0, 0, 0, 0 },
        { { 0, 0, 0, 0, 0, 0, 0 } },
    },
    20,                           // Dual watch holds 2 s after the signal
    9,                            // Dual watch settling time 90 ms
    0,                            // Dual watch alerts once per signal
    0,                            // PTT while holding: TX on the side shown
    0,                            // not used
};

#endif /* SETTINGS_H */
