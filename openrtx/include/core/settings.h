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
#include "core/scope.h"
#include "core/foxhunt.h"
#include "interfaces/chip_modem.h"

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
    bool sstv_rx_speaker;                // SSTV: received audio on the speaker
    uint8_t scopeStep       : 3,         // Band scope bin step, core/scope.h
            scopeBins       : 2,         // Band scope bin count index
            scopeWaterfall  : 1,         // Band scope waterfall rows shown
            _reserved4      : 2;
    uint8_t foxBeep         : 1,         // Fox hunt beep on
            foxPitch        : 2,         // Fox hunt pitch range, foxhunt.h
            _reserved5      : 5;
    uint8_t scopeWrap       : 1,         // Band scope wraps to the other band
            scopeSettle     : 2,         // Band scope settle index, scope.h
            scopeKeepFirst  : 1,         // Keep the 1st RSSI after a retune
            scopeDecay      : 2,         // Band scope peak decay index
            scopeRange      : 2;         // Band scope bar top index
    uint8_t foxVolume       : 3,         // Fox hunt beep volume, foxhunt.h
            foxTop          : 2,         // Fox hunt top level index
            foxPeriod       : 2,         // Fox hunt beep period index
            _reserved6      : 1;
    uint16_t m17_deviation_hz;           // M17 outer symbol deviation, Hz
    uint16_t ysf_deviation_hz;           // YSF outer symbol deviation, Hz
    uint16_t dmr_deviation_hz;           // DMR outer symbol deviation, Hz
    uint8_t  chip_path       : 1,        // M17/YSF through the radio's modem
             chip_rx_inv_vhf : 1,        // Invert the modem's RX on VHF
             chip_rx_inv_uhf : 1,        // Invert the modem's RX on UHF
             chip_tx_invert  : 1,        // Invert the symbols to the modem
             chip_rx_gain    : 3,        // Gain of the modem's RX, 1 - 7
             _reserved7      : 1;
    uint8_t  chip_idle       : 2,        // Modem idle symbols, enum chipIdle
             chip_dibits     : 2,        // Modem symbol bits, enum chipDibits
             chip_timeout    : 2,        // Modem stall time, enum chipTimeout
             _reserved8      : 2;
}
__attribute__((packed)) settings_t;

/**
 * Outer symbol deviations: defaults and the range accepted from the menu,
 * the host link and NVM. The DMR default is the deviation the radio's
 * calibration is made for (docs/hardware-facts.md section 4).
 */
enum deviationHz
{
    DEVIATION_M17_HZ = 2400,
    DEVIATION_YSF_HZ = 2700,
    DEVIATION_DMR_HZ = 1944,
    DEVIATION_MIN_HZ = 1000,
    DEVIATION_MAX_HZ = 4000,
};

/// Default gain of the radio modem's 8 kHz receive baseband.
#define CHIP_RX_GAIN_DEFAULT 3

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
    false,                        // SSTV: decode without the speaker
    SCOPE_STEP_DEFAULT,           // Band scope step 12.5 kHz
    SCOPE_BINS_DEFAULT,           // Band scope 64 bins
    1,                            // Band scope waterfall shown
    0,                            // not used
    1,                            // Fox hunt beep on
    FOXHUNT_PITCH_DEFAULT,        // Fox hunt pitch 400-1600 Hz
    0,                            // not used
    0,                            // Band scope stops at the band edges
    SCOPE_SETTLE_DEFAULT,         // Band scope settle 500 us
    0,                            // Band scope drops the 1st RSSI reading
    SCOPE_DECAY_DEFAULT,          // Band scope peaks fall 1 dB a sweep
    SCOPE_RANGE_DEFAULT,          // Band scope bars up to -47 dBm
    FOXHUNT_VOLUME_DEFAULT,       // Fox hunt beep at the speaker volume
    FOXHUNT_TOP_DEFAULT,          // Fox hunt top pitch at -40 dBm
    FOXHUNT_PERIOD_DEFAULT,       // Fox hunt beep every 600 ms
    0,                            // not used
    DEVIATION_M17_HZ,             // M17 deviation
    DEVIATION_YSF_HZ,             // YSF deviation
    DEVIATION_DMR_HZ,             // DMR deviation
    0,                            // M17/YSF through the MCU where it can
    0,                            // Modem RX not inverted on VHF
    0,                            // Modem RX not inverted on UHF
    0,                            // Modem TX not inverted
    CHIP_RX_GAIN_DEFAULT,         // Modem RX gain
    0,                            // not used
    CHIP_IDLE_ALTERNATE,          // Modem idle symbols
    CHIP_DIBITS_ETSI,             // Modem symbol bits
    CHIP_TIMEOUT_200MS,           // Modem stall time
    0,                            // not used
};

#endif /* SETTINGS_H */
