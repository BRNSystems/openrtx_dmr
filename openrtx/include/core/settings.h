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
#include "core/cps.h"
#include "core/rssi.h"
#include "core/noise_squelch.h"
#include "core/theme.h"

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
    TONE_TAIL_120 = 2, ///< As TONE_TAIL_ON, a CTCSS tone moved by 120 degrees.
    TONE_TAIL_180 = 3, ///< The same by 180 degrees: turned around.
    TONE_TAILS,        ///< Number of choices, not a choice.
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

/**
 * Digits of a power-on PIN (docs/specs/pin-lock.md); none is no PIN.
 */
#define SETTINGS_PIN_MIN 4
#define SETTINGS_PIN_MAX 8
#define SETTINGS_SAME_PLACES_MAX 30 ///< Characters of samePlaces.
#define SETTINGS_DTMF_CODE_MAX 8 ///< Digits of dtmfCode, DTMF_CODE_MAX.

/**
 * Characters of the network password (docs/specs/net-services.md); none is
 * no password, and then the network reads the status only.
 */
#define SETTINGS_NET_PASSWORD_MIN 6
#define SETTINGS_NET_PASSWORD_MAX 20
#define SETTINGS_NET_IP_MIN 7  ///< "1.2.3.4"
#define SETTINGS_NET_IP_MAX 18 ///< "255.255.255.255/24"
#define SETTINGS_NET_DNS_MAX 15 ///< "255.255.255.255"

/**
 * Tuning settings: limits, and defaults that keep today's behaviour
 * (docs/specs/settings-candidates.md). The microphone gains are those of the
 * MD-UV3x0 driver.
 */
enum tuningLimits {
    FM_MIC_GAIN_MIN      = -12, ///< FM microphone gain, dB.
    FM_MIC_GAIN_MAX      = 12,
    FM_MIC_GAIN_STEP     = 3,
    FM_MIC_GAIN_DEFAULT  = -3,  ///< As the TYT firmware.
    DMR_MIC_GAIN_MAX     = 15,  ///< DMR microphone gain step, 3 dB each.
    DMR_MIC_GAIN_DEFAULT = 5,   ///< +3 dB.
    DMR_MIC_GAIN_DB_MIN  = -12, ///< Gain of step 0, dB.
    DMR_MIC_GAIN_DB_STEP = 3,
    TX_SHIFT_UNIT_HZ     = 100, ///< Unit of the TX shift settings.
    DMR_TX_SHIFT_MAX     = 50,  ///< DMR TX shift limit either way, units.
    POCSAG_TX_SHIFT_MAX  = 99,  ///< POCSAG TX shift limit either way, units.
    YSF_PREAMBLE_MIN     = 1,   ///< YSF preamble, frames.
    YSF_PREAMBLE_MAX     = 8,
    YSF_PREAMBLE_DEFAULT = 2,   ///< As MMDVM's default TX delay.
    YSF_DGID_MAX         = 99,  ///< Two digits, as shown on the radios.
    NXDN_RAN_MAX         = 63,  ///< Radio access number, 0 for none.
    NXDN_ID_MAX          = 65519, ///< Units and groups, NXDN TS 1-A 6.5.
    NXDN_ID_ALL          = 65535, ///< Everyone.
};

/**
 * DCS tone tail signal.
 */
enum toneTailDcs {
    TONE_TAIL_DCS_TURN_OFF = 0, ///< 134.4 Hz turn-off tone.
    TONE_TAIL_DCS_NO_CODE  = 1, ///< Sub-audio off, carrier kept.
};

/**
 * Long press time, index of input_longPressMs()'s table.
 */
enum longPress {
    LONG_PRESS_500  = 0,
    LONG_PRESS_700  = 1,
    LONG_PRESS_1000 = 2,
    LONG_PRESS_1500 = 3,
};

/*
 * TX frequency shifts of the target, in Hz (MD-UV3x0 hwconfig.h).
 */
#ifndef CONFIG_DMR_TX_SHIFT_HZ
#define CONFIG_DMR_TX_SHIFT_HZ 0
#endif

#ifndef CONFIG_POCSAG_TX_SHIFT_HZ
#define CONFIG_POCSAG_TX_SHIFT_HZ 0
#endif

typedef struct
{
    uint8_t brightness;           // Display brightness
    uint8_t contrast;             // Display contrast
    uint8_t sqlLevel;             // Squelch level
    uint8_t voxLevel;             // VOX on the microphone, 0: off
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
    // Unused since 2026-12-25: the presets are in /ook/presets.csv, made
    // from these once (core/ook_presets.h)
    struct ook_remote_profile ook_profiles[OOK_REMOTE_PROFILE_COUNT];
    uint8_t ook_selected_profile;     // OOK preset PTT sends, file line order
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
    uint8_t scanResume      : 2,         // enum scanResume, core/scan.h
            scanPtt         : 1,         // enum scanPtt, core/scan.h
            scanPriorityOnStop : 1,      // Priority looks on a stop too
            scanDelete      : 1,         // enum scanDelete, core/scan.h
            scanListOff     : 1,         // Scan the zone, not the scan list
            _reserved9      : 2;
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
            _reserved10     : 6;
    uint8_t dualQuiet;                   // Home quiet before peeks, 100 ms
    uint8_t dualInterval;                // Time between peeks, 100 ms
    channel_t dualVfoB;                  // VFO of side B
    uint8_t dualHang;                    // Hold after the signal, 100 ms
    uint8_t dualGuard;                   // Settling after a retune, 10 ms
    uint8_t dualAlert       : 2,         // enum dualAlert, core/dualwatch.h
            dualPtt         : 1,         // enum dualPtt, core/dualwatch.h
            _reserved11     : 5;
    uint8_t log_flush_rx;                // enum logFlushRx
    uint8_t log_period     : 2,          // Log flush period, log_periodMs()
            log_level      : 2,          // enum logLevel, the least kept
            log_ring       : 2,          // Log ring, log_ringSize(), at boot
            _reserved12    : 2;
    int8_t  fmMicGain;                   // FM microphone gain, dB
    uint8_t dmrMicGain;                  // DMR microphone gain step
    int8_t  dmrTxShift;                  // DMR TX shift, 100 Hz units
    int8_t  pocsagTxShift;               // POCSAG TX shift, 100 Hz
    uint8_t ysfPreamble;                 // YSF preamble, frames
    uint8_t sqlHysteresis   : 2,         // Squelch hysteresis, dB - 1
            toneTailDcs     : 1,         // enum toneTailDcs
            sMeterScale     : 1,         // enum sMeterScale
            longPress       : 2,         // enum longPress
            dtmfKeys        : 2;         // enum dtmfKeys, core/dtmf_keys.h
    uint8_t usbFilesExit    : 1,         // USB Files ends at the PC's close
            usbNetTx        : 2,         // enum netbridgeTx, netbridge.h
            dmrUdpCompress  : 2,         // enum dmrUdpCompress, dmr_udp.h
            m17Preamble     : 2,         // M17 packet preamble, enum m17Preamble
            _reservedMtp1   : 1;
    uint8_t bandplan_region : 2,         // enum bandplanRegion, bandplan.h
            shift_auto      : 1,         // VFO TX shift from the band plan
            event_log       : 1,         // Event log on, core/eventlog.h
            tx_status       : 1,         // TX status line on
            tx_timer        : 3;         // TX timer, txstatus_timerS()
    uint8_t m17CmdSend     : 1,          // enum m17CmdSend
            m17CmdLength   : 2,          // enum m17CmdLength
            m17BusyWait    : 2,          // enum m17BusyWait
            m17Speed       : 3;          // enum m17Speed, core/m17_speed.h
    uint8_t sstv_save      : 2,          // enum sstvSaveMode, core/sstv_save.h
            sstv_keep      : 3,          // Pictures kept, sstvSave_keepCount()
            _reservedSv1   : 3;
    uint8_t screenshotKey  : 2,          // enum screenshotKey
            csvMerge       : 1,          // CSV import: 0 mirror, 1 merge
            _reservedFb1   : 5;
    uint8_t menuMemory     : 1,          // Menus keep each level's entry
            textScroll     : 2,          // enum textScroll, Files viewer
            sqlStep        : 2,          // enum sqlStep, MONI+Up/Down
            sqlAutoMargin  : 2,          // enum sqlAutoMargin
            _reservedUt1   : 1;
    uint8_t recAuto        : 2,          // enum recDir, auto record
            recFm          : 1,          // Auto record FM overs
            recM17         : 1,          // Auto record M17 overs
            recDmr         : 1,          // Auto record DMR and DMR2 overs
            recManualDir   : 2,          // enum recDir, manual recording
            recYsf         : 1;          // Auto record System Fusion overs
    uint8_t recFmFormat    : 2,          // enum recFormatChoice, FM
            recMemoFormat  : 2,          // enum recFormatChoice, mic memos
            recFmTx        : 1,          // FM TX through the MCU, recordable
            recRxStopsPlay : 1,          // A signal ends playback
            recCommit      : 2;          // enum recCommit
    uint8_t recHang        : 2,          // enum recHang
            recMinFree     : 2,          // enum recMinFree
            _reservedRc3   : 4;
    int8_t  txLowTrim;                   // APC units added below 50 mW
    uint8_t keyF1Short     : 4,          // Short F1, settings_keyAction()
            keyF1Long      : 4;          // Long F1, the same
    uint8_t gpsFormat      : 2,          // enum gpsFormat, GPS screen
            gpsTripTo      : 1,          // Trip bearing 0: from start, 1: to
            _reservedGp1   : 5;
    int8_t  vbatTrim;                    // Battery reading trim, 10 mV steps
    uint8_t scopePeaksOff  : 1,          // Band scope peak hold not shown
            scopeCapture   : 2,          // Auto listen margin index, scope.h
            _reservedSc1   : 5;
    uint8_t usbSound       : 2,          // enum usbSound, USB sound card
            usbSoundTx     : 2,          // enum usbSoundTx, PC's audio TX
            usbSoundSpk    : 1,          // PC's audio to the speaker in RX
            usbSound48k    : 1,          // Card at 48 kHz, not the audio's
            _reservedUs1   : 2;
    uint8_t totAlert       : 2,          // enum totAlert, TX timer beep
            txTimerEnd     : 1,          // The TX timer ends an FM over
            pttToggle      : 1,          // FM: a short PTT press latches TX
            toneSearchTx   : 1,          // Tone search sets the TX tone too
            rogerBeep      : 3;          // enum rogerBeep, core/roger_beep.h
    uint8_t aprsDigi       : 2,          // enum aprsDigi, APRS digipeater
            batteryWarn    : 1,          // Beep when the battery runs low
            aprsFec        : 2,          // enum aprsFec, APRS TX
            sameRx         : 2,          // enum sameRx, weather alerts
            keyF1ShortHigh : 1;          // Fifth bit of keyF1Short
    uint8_t sqlMode        : 2,          // enum sqlMode, what opens the squelch
            noiseSql       : 5,          // Noise squelch level, 1 to 21
            _reservedNs1   : 1;
    uint8_t gpxLog         : 2,          // enum gpxLog, GPX track log period
            pocsagRicFilter : 1,         // enum pocsagRicFilter, POCSAG RX
            fileRx         : 1,          // Accept files from other radios
            pocsagSave     : 1,          // Received pages to a file
            gpsSurvey      : 2,          // enum gpsSurvey, coverage survey period
            _reservedGx1   : 1;
    uint8_t theme          : 3,          // enum themeId, UI colours
            homeScreen     : 2,          // enum homeScreen, main screen
            bootScreen     : 1,          // settings_bootScreen()
            voxHang        : 2;          // enum voxHang, VOX on the microphone
    uint8_t themeCustom[THEME_ROLES];    // enum themePalette, by role
    uint8_t kissTx         : 1,          // APRS: transmit the PC's KISS frames
            kissSerial     : 1,          // KISS on the USB serial port itself
            gamesRadio     : 1,          // Games between radios transmit
            dmrReply       : 3,          // enum dmrReplyTime, core/dmr_call.h
            dmrAdmit       : 2;          // enum dmrAdmit
    uint8_t dmrAliasTx       : 1,        // Send the callsign as talker alias
            dmrRadioCheckReply : 1,      // Answer a radio check
            dmrCallAlertAck  : 1,        // Acknowledge a call alert
            dmrEmergency     : 2,        // enum dmrEmergency
            dmrCcFinder      : 1,        // Find the colour code of a signal
            dmrDataAck       : 1,        // Answer confirmed data
            dmrPingReply     : 1;        // Answer pings, core/dmr_net.h
    uint8_t meshRelay      : 1,          // Mesh: relay frames of others
            meshAck        : 1,          // Mesh: answer ACK requests
            meshTtl        : 3,          // Mesh: hop limit of own messages
            shareSpare     : 2,          // enum shareSpare, files for many
            _reservedMe1   : 1;
    uint8_t audioRate      : 1,          // enum audioRate, WAV and USB sound
            pttText        : 1,          // enum pttText, text modes' PTT
            sstvTxModeLow  : 2,          // settings_sstvTxMode()
            recWavFormat   : 2,          // enum recWavFormat, WAV encoding
            sstvTxModeHigh : 2;          // Third and fourth bit of the mode
    uint8_t volumeLock;                  // 0 the knob, else a fixed volume
    char    selcallId[6];                // 5-tone ID, SELCALL_DIGITS + NUL
    uint8_t selcallStd     : 2,          // enum selcallStd, core/selcall.h
            selcallWhen    : 2,          // enum selcallWhen
            toneSearchKind : 2,          // enum toneSearchKind, tone_search.h
            selcallRx      : 1,          // Show the 5-tone ID of callers
            _reservedSe1   : 1;
    char    pin[SETTINGS_PIN_MAX + 1];   // Power-on PIN, empty when off
    uint8_t blackout       : 2,          // enum blackout
            fmDataId       : 2,          // enum fmDataId, core/fm_rxid.h
            autoLock       : 3,          // enum autoLock, keys lock by themselves
            lockPtt        : 1;          // The key lock blocks TX too
    uint8_t usbVoxHang;                  // USB TX Auto lets go after, 0.1 s
    char    mdcId[5];                    // MDC1200 ID, MDC_ID_DIGITS + NUL
    uint8_t mdcTx          : 2,          // enum mdcTxWhen, core/mdc_tx.h
            mdcDelay       : 2,          // enum mdcDelay
            dmrTones       : 2,          // enum dmrTones, core/dmr_call.h
            fmAdmit        : 2;          // enum fmAdmit
    uint8_t standby        : 2,          // enum standbyMode, knob at off
            standbyTime    : 2,          // enum standbyTime
            standbyTx      : 2,          // enum standbyTx
            standbyStart   : 2;          // enum standbyStart
#ifdef CONFIG_SCRIPT
    uint8_t scriptTx       : 1,          // Scripts may transmit
            scriptBoot     : 1,          // Scripts start at power-on
            scriptTxTime   : 3,          // Longest TX, enum scriptTxTime
            scriptTxShare  : 3;          // Share of time, enum scriptTxShare
    uint32_t scriptTxLow;                // Lowest TX frequency of scripts, Hz
    uint32_t scriptTxHigh;               // Highest
#endif
    uint8_t rxSave         : 2,          // enum rxSave, low power watch
            rxSaveSleep    : 2,          // enum rxSaveSleep
            dmrPreamble    : 3,          // Preamble of data, dmr_signal.h
            standbyPin     : 1;          // The PIN is asked after standby
#ifdef CONFIG_NET_SERVICES
    uint8_t netServices    : 2,          // enum netServices, on USB Network
            netChange      : 1,          // The web page may change things
            netAir         : 1,          // Also answers by radio
            netAirChange   : 1,          // As netChange, for the radio
            netAirHostlink : 1,          // Host link by radio
            netAirErrors   : 1,          // Refusals by radio
            netAirKnown    : 1;          // Answers contacts only
    char    netPassword[SETTINGS_NET_PASSWORD_MAX + 1]; // Empty: status only
    uint16_t netPages;                   // Bit per enum netPage: may be read
    uint8_t netAirTime     : 3,          // Longest TX, enum scriptTxTime
            netAirShare    : 3,          // Share of time, enum scriptTxShare
            netAddress     : 2;          // enum netAddressing, USB Network
    char    netIp[SETTINGS_NET_IP_MAX + 1]; // Own address, "44.1.2.3/24"
#endif
    uint8_t satDoppler     : 2,          // enum satDoppler
            satMinElevation : 4,         // Lowest pass listed, 5 degrees
            radarCourseUp  : 1,          // Radar of APRS stations: course up
            gpsFixed       : 1;          // Fixed position without a GPS fix
    int32_t gpsFixedLat;                 // Millionths of a degree, + north
    int32_t gpsFixedLon;                 // + east
    uint8_t recMissed      : 2,          // enum missedMode
            cwTrainSpeed   : 2,          // enum morseSpeed
            aprsBeacon     : 3,          // enum aprsBeacon, core/aprs_auto.h
            _reservedMc1   : 1;
    uint8_t cwTrainLesson;               // Of the Morse trainer, 1 to 35
    int8_t  freqTrim;                    // Oscillator trim, core/freq_trim.h
    uint8_t aprsMove       : 3,          // enum aprsMove, core/aprs_auto.h
            aprsPath       : 2,          // enum aprsPath
            aprsAck        : 1,          // APRS: acknowledge messages
            keyF1LongHigh  : 1,          // Fifth bit of keyF1Long
            _reservedAp2   : 1;
    uint8_t msgRepeat      : 2,          // enum msgRepeat, core/msg_delivery.h
            dmrRoam        : 3,          // enum dmrRoamTime, core/dmr_roam.h
            dmrRoamWake    : 1,          // DMR: wake repeaters while roaming
            dmrPositionTx  : 1,          // DMR: own position in voice calls
            _reservedGm1   : 1;
    uint8_t dmrVoiceLevel  : 3,          // enum voiceLevelMode, core/voice_level.h
            _reservedGm2   : 5;
    uint8_t ysfDgIdTx;                   // YSF: DG-ID sent, 0 to 99
    uint8_t ysfDgIdRx;                   // YSF: DG-ID received, 0 for any
    uint8_t ookRx          : 1,          // OOK mode receives
            ookRxLevel     : 4,          // OokReader sensitivity, 0 to 9
            _reservedOr1   : 3;
    int32_t converterOffset;             // 100 Hz, core/converter.h
    uint8_t converterOn    : 1,          // Frequencies shown with the offset
            converterTx    : 1,          // Transmit nevertheless
            _reservedCv1   : 6;
    uint16_t rxNotchHz;                  // Manual notch, core/rx_filter.h
    int8_t  rxBass;                      // Received audio, 3 dB steps
    int8_t  rxMid;
    int8_t  rxTreble;
    uint8_t rxNotch        : 2,          // enum rxNotch
            _reservedRf1   : 6;
    uint8_t parrot         : 2,          // enum relayMode, parrot repeater
            parrotPause    : 2,          // enum parrotPause
            parrotId       : 1,          // Callsign in Morse, FM
            gateway        : 2,          // enum relayMode, text gateway
            _reservedPt1   : 1;
    uint8_t relayTime      : 3,          // Longest TX, enum scriptTxTime
            relayShare     : 3,          // Share of time, enum scriptTxShare
            _reservedRl1   : 2;
    uint16_t gatewayChannel;             // Memory it sends on, 0: same frequency
    uint8_t remoteStatus   : 2,          // enum remoteStatusMode
            msgEncrypt     : 1,          // Texts to contacts with a key
            _reservedRs2   : 5;
#ifdef CONFIG_NET_SERVICES
    char    netDns[SETTINGS_NET_DNS_MAX + 1]; // DNS server; empty: the PC
    uint8_t netWay         : 1,          // enum netWay, of the network tools
            netShell       : 2,          // enum netShell, command line
            netChat        : 1,          // Chat room
            _reservedNc1   : 4;
#endif
    uint8_t scheduleAlert  : 2,          // enum scheduleAlert
            scheduleTune   : 1,          // Tune to the channel of a schedule
            _reservedSd1   : 5;
#ifdef CONFIG_NET_SERVICES
    uint8_t netAirUsb;                   // enum netAirUsb
    uint32_t netAirId;                   // Second DMR ID for IP, 0: none
#endif
    uint8_t txInMenus      : 1,          // The PTT works off the main screens
            txOwn          : 2,          // enum txOwn, what needs no PTT
            channelDigits  : 3,          // enum channelDigitsMode
            _reservedTx1   : 2;
    uint8_t codeSql        : 2,          // enum codeSqlMode, code_squelch.h
            codeSqlHold    : 2,          // enum codeSqlHold
            codeSqlBeep    : 1,          // Beep when the code opens it
            dtmfRx         : 1,          // FM: show DTMF digits received
            _reservedCs1   : 2;
    char    dtmfCode[SETTINGS_DTMF_CODE_MAX + 1]; // Opens the squelch
    uint8_t aprsSmart      : 3,          // enum aprsSmart, core/aprs_beacon.h
            aprsSlow       : 3,          // enum aprsSlow
            aprsDecay      : 1,          // Longer intervals standing still
            aprsWide       : 1;          // 25 kHz on aprsFrequency
    uint8_t aprsFast       : 3,          // enum aprsFast
            aprsData       : 2,          // enum aprsData, sent with a position
            gpsFixedSend   : 1,          // The fixed position may be sent
            _reservedAb1   : 2;
    uint8_t aprsSsid;                    // SSID + 1, 0: that of the callsign
    uint8_t aprsPower;                   // enum tx_power_level + 1, 0: as set
    char    aprsSymbol[3];               // Table and code of the own symbol
    char    aprsComment[28];             // Of the own position
    uint32_t aprsFrequency;              // Beacons from other modes, Hz, 0: off
#ifdef CONFIG_NET_SERVICES
    uint16_t netPagesMore;               // As netPages, from NET_PAGE_APRS on
    uint8_t netWrite       : 2,          // enum netWrite, chat and board
            netAirWrite    : 2,          // enum netWrite, by radio
            _reservedNw1   : 4;
#endif
    uint16_t nxdnId;                     // NXDN: own unit ID, 0: none
    uint16_t nxdnDest;                   // NXDN: ID to call without a contact
    uint8_t nxdnTxRan      : 6,          // NXDN: RAN sent
            nxdnRate       : 1,          // NXDN: 9600 rather than 4800 bit/s
            nxdnPrivate    : 1;          // NXDN: nxdnDest is a unit
    uint8_t nxdnRxRan      : 6,          // NXDN: RAN received, 0 for any
            dstarTx        : 1,          // D-STAR: the PTT transmits
            _reservedNx1   : 1;
    char dstarSuffix[5];                 // D-STAR: letters after the callsign
    char dstarUr[9];                     // D-STAR: station called
    char dstarRpt1[9];                   // D-STAR: repeater, "": none
    char dstarRpt2[9];                   // D-STAR: repeater or gateway to go to
    char dstarText[21];                  // D-STAR: message sent along
    uint8_t marineRx       : 2,          // enum marineRx, protocols/data/dsc.h
            pagerRx        : 2,          // enum pagerRx, protocols/data/flex.h
            pocsagCopies   : 3,          // enum pocsagCopies, pocsag_rx.h
            _reservedMr1   : 1;
    uint8_t overReport     : 2,          // enum overReport, over_report.h
            rollQuiet      : 3,          // enum rollQuiet, roll_call.h
            dualRound      : 1,          // enum dualRound, dualwatch.h
            shortcuts      : 2;          // enum shortcutUse
    uint8_t dualList;                    // Scan list also watched, 0: none
    uint8_t zoneAuto       : 2,          // enum zoneAuto
            _reservedZa1   : 6;
    uint8_t batteryLog     : 1,          // /log/battery.csv, battery_log.h
            _reservedBl1   : 7;
    uint8_t nightMode      : 2,          // enum nightMode, theme_auto.h
            nightTheme     : 4,          // enum themeId
            _reservedNt1   : 2;
    uint8_t nightFrom;                   // Local hour, 0 - 23
    uint8_t nightTo;                     // Local hour, 0 - 23
    uint8_t safeStart       : 2,         // enum safeStart, safe_start.h
            safeStartTime   : 3,         // enum safeStartTime
            safeStartVolume : 2,         // enum safeStartVolume
            _reservedSs1    : 1;
    uint8_t idleOff        : 3,          // enum idleOffTime, idle_off.h
            idleOffRx      : 1,          // A signal received is use
            _reservedIo1   : 4;
    uint8_t foxHistory     : 2,          // enum foxHistorySpan
            foxLog         : 1,          // /log/foxhunt.csv, fox_history.h
            _reservedFh1   : 5;
    uint8_t bootScreenHigh : 1,          // Bit 1 of enum bootScreen
            bootTime       : 2,          // enum bootTime
            _reservedBt1   : 5;
    uint8_t qrContent      : 3,          // enum qrContent, ui_qr.c
            _reservedQr1   : 5;
    uint8_t spectrumPeaks  : 1,          // Of the audio, ui_spectrum.c
            _reservedAs1   : 7;
    uint8_t micComp        : 2,          // enum micCompMode, core/mic_comp.h
            loneTime       : 3,          // enum loneTime, core/lone_worker.h
            loneAnswer     : 2,          // enum loneAnswer
            _reservedLf1   : 1;
    uint8_t loneAlarm      : 2,          // enum loneAlarm
            sameSound      : 2,          // enum sameSound, same.h
            msgNotice      : 2,          // enum msgNotice
            msgSound       : 1,          // A tone for each message received
            _reservedLf2   : 1;
    char    samePlaces[SETTINGS_SAME_PLACES_MAX + 1]; // Counties of alerts
    char    netReadPassword[SETTINGS_NET_PASSWORD_MAX + 1]; // Empty: none
    uint8_t rxAll          : 1,          // Receive any mode on a channel
            rxAllHold      : 2,          // enum rxAllHold, core/rx_all.h
            rxAllFm        : 2,          // enum rxAllFm
            hotspotTx      : 1,          // Transmit what a hotspot program sends
            _reservedRa1   : 2;
    uint8_t txLock         : 1,          // Receive only until lifted by hand
            autoTxMinute   : 3,          // enum autoTxMinute, core/auto_tx.h
            autoTxHour     : 3,          // enum autoTxHour
            aprs4800       : 1;          // Packet at 4800 baud, IL2P
    uint8_t satPicture     : 2,          // enum satPicture, sat_track.h
            foxEar         : 1,          // Fox hunt: a tone to turn by
            netEdit        : 1,          // The web page edits text files
            _reservedSp1   : 4;
    uint8_t volumeFine     : 1,          // Steps of 0.5 rather than 1.5 dB
            volumeRange    : 2,          // enum volumeRange
            volumeLow      : 1,          // Low half of the gains reversed
            msgAllModes    : 1,          // New Message lists every mode
            msgOneLine     : 1,          // Inbox rows of one line
            fileRetry      : 2;          // enum fileRetry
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

/**
 * How an M17 reflector command is sent, docs/specs/m17-extras.md.
 */
/**
 * What the main screen shows large. Screens of less than 128 lines have no
 * room for it.
 */
enum homeScreen
{
    HOME_SCREEN_NORMAL = 0, // Nothing
    HOME_SCREEN_FREQUENCY,  // The frequency
    HOME_SCREEN_CHANNEL,    // The channel name, on a VFO the frequency
    HOME_SCREENS,
};

/**
 * What the screen shows at power-on.
 */
enum bootScreen
{
    BOOT_SCREEN_LOGO = 0, // The logo, the callsign small
    BOOT_SCREEN_CALLSIGN, // The callsign large, when one is set
    BOOT_SCREEN_PICTURE,  // /config/boot.bmp, when there is one
    BOOT_SCREENS,
};

/**
 * How the Files text viewer moves on Up and Down.
 */
enum textScroll
{
    TEXT_SCROLL_PAGE = 0, // A page at a time
    TEXT_SCROLL_LINE,     // A line at a time
    TEXT_SCROLL_SMOOTH,   // Pixels, gliding while the key is held
    TEXT_SCROLLS,
};

/**
 * Step of the squelch with MONI and Up or Down.
 */
enum sqlStep
{
    SQL_STEP_1DB = 0,
    SQL_STEP_3DB,
    SQL_STEP_6DB,
    SQL_STEPS,
};

/**
 * How far above the measured noise Auto squelch puts the squelch.
 */
enum sqlAutoMargin
{
    SQL_MARGIN_3DB = 0,
    SQL_MARGIN_6DB,
    SQL_MARGIN_10DB,
    SQL_MARGINS,
};

/**
 * Voice recorder directions: auto record and manual recordings.
 */
enum recDir
{
    REC_DIR_OFF = 0, // Auto record off; not a manual direction
    REC_DIR_RX,      // Received overs
    REC_DIR_TX,      // Own overs
    REC_DIR_BOTH,    // Both
    REC_DIRS,
};

/**
 * Format of a raw source of the voice recorder (FM, microphone). A WAV is
 * stored in the encoding of settings_t.recWavFormat. The old mu-law choice
 * remains available to preserve saved settings.
 */
enum recFormatChoice
{
    REC_CHOICE_CODEC2 = 0, // Codec2 3200
    REC_CHOICE_AMBE,       // AMBE+2
    REC_CHOICE_WAV,        // WAV, settings_t.recWavFormat
    REC_CHOICE_ULAW,       // Legacy WAV mu-law
    REC_CHOICES,
};

/**
 * Sample encoding of WAV recordings, settings_t.recWavFormat,
 * docs/specs/audio-formats.md.
 */
enum recWavFormat
{
    REC_WAV_PCM = 0, ///< 16-bit PCM.
    REC_WAV_ADPCM,   ///< 4-bit IMA ADPCM.
    REC_WAV_ULAW,    ///< 8-bit G.711 mu-law.
    REC_WAV_FORMATS, ///< Number of choices, not a choice.
};

/**
 * How often an open recording is committed to flash.
 */
enum recCommit
{
    REC_COMMIT_END = 0, // At the end only
    REC_COMMIT_10S,
    REC_COMMIT_30S,
    REC_COMMIT_60S,
    REC_COMMITS,
};

/**
 * Silence that ends an auto recorded over.
 */
enum recHang
{
    REC_HANG_1S = 0,
    REC_HANG_2S,
    REC_HANG_5S,
    REC_HANG_10S,
    REC_HANGS,
};

/**
 * Free space below which recording stops.
 */
enum recMinFree
{
    REC_MIN_FREE_64K = 0,
    REC_MIN_FREE_256K,
    REC_MIN_FREE_1M,
    REC_MIN_FREE_4M,
    REC_MIN_FREES,
};

/**
 * Action of the side button F1 on the main screens, short or long press.
 * An action the target is built without does nothing.
 */
enum keyAction
{
    KEY_ACTION_DEFAULT = 0, ///< Messages, or with voice its replay.
    KEY_ACTION_NONE,        ///< Nothing.
    KEY_ACTION_SCAN,        ///< Start or stop a scan, as '*'.
    KEY_ACTION_AB,          ///< Swap the A and B sides, as MONI+'*'.
    KEY_ACTION_DUAL,        ///< Dual watch on or off, as MONI+'#'.
    KEY_ACTION_SCOPE,       ///< Open the band scope.
    KEY_ACTION_RECORDER,    ///< Open the voice recorder.
    KEY_ACTION_POWER,       ///< Next TX power, as MONI+6.
    KEY_ACTION_MODE,        ///< Next radio mode, as MONI+5.
    KEY_ACTION_BANDWIDTH,   ///< FM bandwidth, as MONI+4.
    KEY_ACTION_LOCK,        ///< Keypad lock, as MONI+9.
    KEY_ACTION_MACRO,       ///< Open the Macro Menu latched.
    KEY_ACTION_VOICE,       ///< Replay the last voice prompt.
    KEY_ACTION_DMR_ALERT,   ///< DMR: call alert to the channel's contact.
    KEY_ACTION_DMR_CHECK,   ///< DMR: radio check of the channel's contact.
    KEY_ACTION_DMR_EMERGENCY, ///< DMR: send or end the emergency.
    KEY_ACTION_SUMMARY,     ///< Speak the channel summary.
    KEY_ACTION_SQL_UP,      ///< Squelch one step up, as MONI+Up.
    KEY_ACTION_SQL_DOWN,    ///< Squelch one step down, as MONI+Down.
    KEY_ACTION_STEP,        ///< Next tuning step.
    KEY_ACTION_APRS_SOS,    ///< APRS: start or end the SOS beacon.
    KEY_ACTION_DMR_MONITOR, ///< DMR: every call, long press while held.
    KEY_ACTIONS,            ///< Number of actions, at most 32.
};

/**
 * When PTT may start an FM over, setting fm_admit.
 */
enum fmAdmit
{
    FM_ADMIT_ALWAYS = 0, ///< Always.
    FM_ADMIT_FREE,       ///< Not while the squelch is open.
    FM_ADMIT_TONE,       ///< Nor then, unless the signal has the RX tone.
    FM_ADMIT_NUM,        ///< Number of choices, not a choice.
};

/**
 * The key that, with MONI, saves a screenshot.
 */
enum screenshotKey
{
    SCREENSHOT_KEY_OFF = 0, ///< No screenshots.
    SCREENSHOT_KEY_F1,      ///< MONI and the side button F1.
    SCREENSHOT_KEYS,        ///< Number of choices.
};

enum m17CmdSend
{
    M17_CMD_SEND_PTT = 0, ///< As the destination of the next transmission.
    M17_CMD_SEND_NOW,     ///< At once, a short transmission.
};

/**
 * Stream frames of an M17 command sent at once.
 */
enum m17CmdLength
{
    M17_CMD_LENGTH_6 = 0, ///< 6 frames, 240 ms.
    M17_CMD_LENGTH_12,    ///< 12 frames, 480 ms.
    M17_CMD_LENGTH_25,    ///< 25 frames, 1 s.
};

/**
 * Longest wait for a free channel before an M17 text message.
 */
enum m17BusyWait
{
    M17_BUSY_WAIT_OFF = 0, ///< Send at once.
    M17_BUSY_WAIT_2S,      ///< Up to 2 s.
    M17_BUSY_WAIT_5S,      ///< Up to 5 s.
    M17_BUSY_WAIT_10S,     ///< Up to 10 s.
};

/**
 * How the GPS screen shows the position.
 */
/**
 * USB sound card next to the serial port, and what it records. The PC sees
 * a change at the next USB connection.
 */
enum usbSound
{
    USB_SOUND_OFF = 0, ///< Serial port only.
    USB_SOUND_RADIO,   ///< Records the received audio.
    USB_SOUND_MIC,     ///< Records the microphone.
    USB_SOUND_MODES,   ///< Number of choices, not a choice.
};

/**
 * Sample rate of the WAV recordings and of the USB sound card's recording
 * stream, settings_t.audioRate. Codec2 and everything transmitted stay at
 * 8 kHz.
 */
enum audioRate
{
    AUDIO_RATE_8K = 0, ///< 8 kHz.
    AUDIO_RATE_16K,    ///< 16 kHz.
    AUDIO_RATES,       ///< Number of choices, not a choice.
};

/*
 * Highest rate the speaker plays: the HR_C6000 DAC of some targets plays
 * 8 kHz whatever the stream asks. Those record and capture at 8 kHz only,
 * files that match what the radio plays.
 */
#ifndef CONFIG_SPEAKER_RATE_MAX
#define CONFIG_SPEAKER_RATE_MAX 16000
#endif

/// Choices of settings_t.audioRate this target offers.
#define AUDIO_RATES_OFFERED \
    ((CONFIG_SPEAKER_RATE_MAX >= 16000) ? AUDIO_RATES : 1)

/**
 * What PTT does in the text modes, RTTY, POCSAG and CW, whose messages
 * come from the messenger, settings_t.pttText.
 */
enum pttText
{
    PTT_TEXT_COMPOSE = 0, ///< Open the messenger's compose screen.
    PTT_TEXT_SEND_LAST,   ///< Send again the last message sent in the mode.
    PTT_TEXT_MODES,       ///< Number of choices, not a choice.
};

/**
 * TX of the audio the PC plays on the USB sound card, in FM,
 * settings_t.usbSoundTx.
 */
enum usbSoundTx
{
    USB_TX_OFF = 0, ///< The PTT sends the microphone.
    USB_TX_PTT,     ///< The PTT sends the PC's audio while it plays.
    USB_TX_AUTO,    ///< And the PC's audio keys the transmitter, VOX.
    USB_TX_MODES,   ///< Number of choices, not a choice.
};

/**
 * Beep before the TX timer runs out, settings_t.totAlert.
 */
enum totAlert
{
    TOT_ALERT_OFF = 0, ///< No beep.
    TOT_ALERT_10S,     ///< 10 s before the end.
    TOT_ALERT_30S,     ///< 30 s before the end.
    TOT_ALERTS,        ///< Number of choices, not a choice.
};

/**
 * APRS digipeater, settings_t.aprsDigi.
 */
enum aprsDigi
{
    APRS_DIGI_OFF = 0, ///< Received frames are not repeated.
    APRS_DIGI_FILL_IN, ///< Repeat WIDE1-1 and the own call only.
    APRS_DIGI_WIDE,    ///< Also repeat WIDEn-N, n up to APRS_DIGI_MAX_N.
    APRS_DIGI_MODES,   ///< Number of choices, not a choice.
};

/**
 * Error correction of the APRS frames sent, settings_t.aprsFec. All are
 * received at any time (docs/specs/aprs-fec.md).
 */
enum aprsFec {
    APRS_FEC_OFF = 0, ///< Plain AX.25.
    APRS_FEC_FX25,    ///< FX.25, which plain receivers read too.
    APRS_FEC_IL2P,    ///< IL2P, which only IL2P receivers read.
    APRS_FEC_NUM,     ///< Number of choices, not a choice.
};

/**
 * Time between two APRS position beacons.
 */
enum aprsBeacon {
    APRS_BEACON_OFF = 0,
    APRS_BEACON_1M,  ///< A minute.
    APRS_BEACON_2M,  ///< Two minutes.
    APRS_BEACON_5M,  ///< Five minutes.
    APRS_BEACON_10M, ///< Ten minutes.
    APRS_BEACON_15M, ///< Fifteen minutes.
    APRS_BEACON_30M, ///< Half an hour.
    APRS_BEACON_60M, ///< An hour.
    APRS_BEACON_NUM, ///< Number of choices, not a choice.
};

/**
 * Way from the last beacon that causes the next.
 */
enum aprsMove {
    APRS_MOVE_OFF = 0,
    APRS_MOVE_100M, ///< 100 m.
    APRS_MOVE_200M, ///< 200 m.
    APRS_MOVE_300M, ///< 300 m.
    APRS_MOVE_500M, ///< 500 m.
    APRS_MOVE_1KM,  ///< 1 km.
    APRS_MOVE_2KM,  ///< 2 km.
    APRS_MOVE_3KM,  ///< 3 km.
    APRS_MOVE_NUM,  ///< Number of choices, not a choice.
};

/**
 * How the speed sets the time between two APRS beacons.
 */
enum aprsSmart {
    APRS_SMART_OFF = 0, ///< It does not, enum aprsBeacon does.
    APRS_SMART_FOOT,    ///< Speeds and turns of somebody on foot.
    APRS_SMART_BICYCLE, ///< Of a bicycle.
    APRS_SMART_CAR,     ///< Of a car.
    APRS_SMART_NUM,     ///< Number of choices, not a choice.
};

/**
 * Time between two APRS beacons at a low speed, with enum aprsSmart.
 */
enum aprsSlow {
    APRS_SLOW_5M = 0, ///< Five minutes.
    APRS_SLOW_10M,    ///< Ten minutes.
    APRS_SLOW_15M,    ///< Fifteen minutes.
    APRS_SLOW_20M,    ///< Twenty minutes.
    APRS_SLOW_30M,    ///< Half an hour.
    APRS_SLOW_60M,    ///< An hour.
    APRS_SLOW_NUM,    ///< Number of choices, not a choice.
};

/**
 * The same at a high speed.
 */
enum aprsFast {
    APRS_FAST_30S = 0, ///< Half a minute.
    APRS_FAST_1M,      ///< A minute.
    APRS_FAST_2M,      ///< Two minutes.
    APRS_FAST_3M,      ///< Three minutes.
    APRS_FAST_5M,      ///< Five minutes.
    APRS_FAST_NUM,     ///< Number of choices, not a choice.
};

/**
 * What goes with the own APRS position. The values are bits.
 */
enum aprsData {
    APRS_DATA_NONE = 0,     ///< The position alone.
    APRS_DATA_COURSE = 1,   ///< Course and speed.
    APRS_DATA_ALTITUDE = 2, ///< Altitude.
    APRS_DATA_BOTH = 3,     ///< All of them.
    APRS_DATA_NUM,          ///< Number of choices, not a choice.
};

/**
 * Digipeater path of beacons and acknowledgements.
 */
enum aprsPath {
    APRS_PATH_NONE = 0, ///< Direct.
    APRS_PATH_WIDE1,    ///< WIDE1-1.
    APRS_PATH_WIDE2,    ///< WIDE1-1,WIDE2-1.
    APRS_PATH_NUM,      ///< Number of choices, not a choice.
};

/**
 * What the emergency key action sends, settings_t.dmrEmergency,
 * docs/specs/dmr-extras.md 5.
 */
enum dmrEmergency
{
    DMR_EMERGENCY_OFF = 0,    ///< The key action does nothing.
    DMR_EMERGENCY_ALARM,      ///< The alarm CSBK to the channel's target.
    DMR_EMERGENCY_ALARM_CALL, ///< The alarm, then calls carry the emergency bit.
    DMR_EMERGENCY_MODES,      ///< Number of choices, not a choice.
};

enum gpsFormat
{
    GPS_FORMAT_DD = 0, ///< Decimal degrees.
    GPS_FORMAT_DMS,    ///< Degrees, minutes and seconds.
    GPS_FORMAT_UTM,    ///< UTM zone, band, easting and northing.
    GPS_FORMAT_MGRS,   ///< MGRS to the metre.
    GPS_FORMATS,       ///< Number of formats.
};

/**
 * GPX track log period, core/gpx_log.h.
 */
enum gpxLog
{
    GPX_LOG_OFF = 0, ///< No track log.
    GPX_LOG_10S,     ///< A point every 10 s.
    GPX_LOG_30S,     ///< A point every 30 s.
    GPX_LOG_60S,     ///< A point every 60 s.
    GPX_LOG_MODES,   ///< Number of choices, not a choice.
};

/**
 * Coverage survey period, core/gps_survey.h.
 */
enum gpsSurvey
{
    GPS_SURVEY_OFF = 0, ///< No survey.
    GPS_SURVEY_2S,      ///< A line every 2 s.
    GPS_SURVEY_5S,      ///< A line every 5 s.
    GPS_SURVEY_15S,     ///< A line every 15 s.
    GPS_SURVEY_MODES,   ///< Number of choices, not a choice.
};

/**
 * How long the box of a received message stays, docs/specs/message-notice.md.
 */
enum msgNotice
{
    MSG_NOTICE_OFF = 0, ///< No box.
    MSG_NOTICE_SHORT,   ///< Ten seconds.
    MSG_NOTICE_KEY,     ///< Until a key is pressed.
    MSG_NOTICE_NUM,     ///< Number of choices, not a choice.
};

/**
 * Blackout: what stays dark while the radio receives or transmits.
 */
enum blackout
{
    BLACKOUT_OFF = 0,  ///< LEDs and backlight as usual.
    BLACKOUT_LEDS,     ///< The TX/RX LEDs stay dark.
    BLACKOUT_SCREEN,   ///< Dark LEDs, and RX/TX do not wake the backlight.
    BLACKOUT_ALL,      ///< Dark and silent, as in standby, core/standby.h.
    BLACKOUT_MODES,    ///< Number of choices, not a choice.
};

/**
 * What the knob at off does, docs/specs/standby.md.
 */
enum standbyMode {
    STANDBY_MODE_OFF = 0, ///< The radio powers down.
    STANDBY_MODE_ON,      ///< It stays on, dark and silent.
    STANDBY_MODE_NUM,     ///< Number of choices, not a choice.
};

/**
 * What standby may transmit.
 */
enum standbyTx {
    STANDBY_TX_OFF = 0, ///< Nothing.
    STANDBY_TX_ALL,     ///< Everything.
    STANDBY_TX_REPLIES, ///< Answers to what it receives, nothing else.
    STANDBY_TX_NUM,     ///< Number of choices, not a choice.
};

/**
 * Where the radio may send what no PTT started, docs/specs/tx-everywhere.md.
 */
enum txOwn {
    TX_OWN_MAIN = 0, ///< With a main screen shown.
    TX_OWN_SCREENS,  ///< On any screen, locked keys included.
    TX_OWN_DARK,     ///< And in standby, whatever standbyTx says.
    TX_OWN_NUM,      ///< Number of choices, not a choice.
};

/**
 * What entering standby starts. Leaving it ends that again.
 */
enum standbyStart {
    STANDBY_START_NOTHING = 0, ///< What ran goes on.
    STANDBY_START_SCAN,        ///< Scan, from a main screen.
    STANDBY_START_DUAL,        ///< Dual watch, from a main screen.
    STANDBY_START_SCRIPT,      ///< The script "dark".
    STANDBY_START_NUM,         ///< Number of choices, not a choice.
};

/**
 * When the receiver sleeps between looks at a quiet channel, core/rx_watch.h.
 */
enum rxSave {
    RX_SAVE_OFF = 0, ///< Never.
    RX_SAVE_STANDBY, ///< In standby: with the knob off, or dark.
    RX_SAVE_ALWAYS,  ///< With the knob on too.
    RX_SAVE_NUM,     ///< Number of choices, not a choice.
};

/**
 * How long it sleeps between two looks.
 */
enum rxSaveSleep {
    RX_SAVE_200MS = 0, ///< 0.2 s.
    RX_SAVE_500MS,     ///< 0.5 s.
    RX_SAVE_1S,        ///< 1 s.
    RX_SAVE_2S,        ///< 2 s.
    RX_SAVE_SLEEP_NUM, ///< Number of choices, not a choice.
};

/**
 * The longest standby: the battery is not measured during it.
 */
enum standbyTime {
    STANDBY_1H = 0,   ///< An hour.
    STANDBY_4H,       ///< Four hours.
    STANDBY_12H,      ///< Twelve hours.
    STANDBY_24H,      ///< A day.
    STANDBY_TIME_NUM, ///< Number of choices, not a choice.
};

/**
 * Preamble of the packets sent in M17.
 */
enum m17Preamble
{
    M17_PREAMBLE_160 = 0, ///< 160 ms, as voice.
    M17_PREAMBLE_80,      ///< 80 ms.
    M17_PREAMBLE_40,      ///< 40 ms, the least the specification allows.
    M17_PREAMBLE_NUM,     ///< Number of choices, not a choice.
};

/**
 * Silence after which the VOX on the microphone ends an over.
 */
enum voxHang {
    VOX_HANG_500MS = 0, ///< Half a second.
    VOX_HANG_1S,        ///< A second.
    VOX_HANG_2S,        ///< Two seconds.
    VOX_HANG_3S,        ///< Three seconds.
    VOX_HANG_NUM,       ///< Number of choices, not a choice.
};

/**
 * When the keys lock by themselves, after the last key or PTT.
 */
enum autoLock {
    AUTO_LOCK_OFF = 0, ///< Never.
    AUTO_LOCK_10S,     ///< 10 seconds.
    AUTO_LOCK_30S,     ///< 30 seconds.
    AUTO_LOCK_1M,      ///< A minute.
    AUTO_LOCK_5M,      ///< Five minutes.
    AUTO_LOCK_NUM,     ///< Number of choices, not a choice.
};

/**
 * Spare pieces of a file sent to many radios.
 */
enum shareSpare {
    SHARE_SPARE_25 = 0, ///< A quarter more to send.
    SHARE_SPARE_50,     ///< Half more.
    SHARE_SPARE_100,    ///< Twice as much, half of it may be lost.
    SHARE_SPARE_NUM,    ///< Number of choices, not a choice.
};

/**
 * Longest transmission a script may make, settings_t.scriptTxTime.
 */
enum scriptTxTime {
    SCRIPT_TX_5S = 0, ///< 5 seconds.
    SCRIPT_TX_10S,    ///< 10 seconds.
    SCRIPT_TX_30S,    ///< 30 seconds.
    SCRIPT_TX_60S,    ///< A minute.
    SCRIPT_TX_120S,   ///< 2 minutes.
    SCRIPT_TX_180S,   ///< 3 minutes, an SSTV picture.
    SCRIPT_TX_TIMES,  ///< Number of choices, not a choice.
};

/**
 * Share of time scripts may be on the air, settings_t.scriptTxShare.
 */
enum scriptTxShare {
    SCRIPT_TX_1_PERCENT = 0, ///< 1 %.
    SCRIPT_TX_5_PERCENT,     ///< 5 %.
    SCRIPT_TX_10_PERCENT,    ///< 10 %.
    SCRIPT_TX_25_PERCENT,    ///< 25 %.
    SCRIPT_TX_50_PERCENT,    ///< 50 %.
    SCRIPT_TX_SHARES,        ///< Number of choices, not a choice.
};

/**
 * Services of the radio on the USB network, settings_t.netServices.
 */
enum netServices {
    NET_SERVICES_OFF = 0, ///< None.
    NET_SERVICES_WEB,     ///< The web pages.
    NET_SERVICES_TEST,    ///< And echo, discard, chargen and the time.
    NET_SERVICES_NUM,     ///< Number of choices, not a choice.
};

/**
 * IP addresses on USB Network, settings_t.netAddress.
 */
enum netAddressing {
    NET_ADDRESS_PRIVATE = 0, ///< 10.184 and the lower 16 bits of the ID.
    NET_ADDRESS_ID,      ///< Radio N is 12.N: hides real Internet addresses.
    NET_ADDRESS_OWN,     ///< settings_t.netIp, and the user's list.
    NET_ADDRESS_NUM,     ///< Number of choices, not a choice.
};

/**
 * Who answers other stations while USB Network is open, settings_t.netAirUsb.
 */
enum netAirUsb {
    NET_AIR_USB_PC = 0,   ///< The PC, which has the own ID.
    NET_AIR_USB_SERVICES, ///< The radio on the ports of its services.
    NET_AIR_USB_SECOND,   ///< The radio at settings_t.netAirId, always.
    NET_AIR_USB_NUM,      ///< Number of choices, not a choice.
};

/**
 * How the browser and the other clients of the radio reach the network,
 * settings_t.netWay.
 */
enum netWay {
    NET_WAY_AIR = 0, ///< Other stations, over DMR and M17 data.
    NET_WAY_USB,     ///< Through the PC, on USB Network.
    NET_WAY_NUM,     ///< Number of choices, not a choice.
};

/**
 * Command line over telnet, settings_t.netShell.
 */
enum netShell {
    NET_SHELL_OFF = 0,
    NET_SHELL_CHALLENGE, ///< The password is proven, not sent.
    NET_SHELL_PLAIN,     ///< It may also be typed: others can read it.
    NET_SHELL_NUM,       ///< Number of choices, not a choice.
};

/**
 * Who may write in the chat room and on the board of the web page,
 * settings_t.netWrite and netAirWrite.
 */
enum netWrite {
    NET_WRITE_OFF = 0,  ///< Nobody.
    NET_WRITE_PASSWORD, ///< Who knows the password.
    NET_WRITE_EVERYONE, ///< Everyone; the two pages are open to all.
    NET_WRITE_NUM,      ///< Number of choices, not a choice.
};

/**
 * What the web pages show, bits of settings_t.netPages and, from
 * NET_PAGE_APRS on, of netPagesMore. All off: the bare status only.
 */
enum netPage {
    NET_PAGE_POSITION = 0,   ///< Position of the GPS.
    NET_PAGE_MESSAGES,       ///< Message history.
    NET_PAGE_CALLS,          ///< Stations heard and call history.
    NET_PAGE_LOG,            ///< Event log.
    NET_PAGE_CONTACTS,       ///< Contacts.
    NET_PAGE_CHANNELS,       ///< Channels of the memory.
    NET_PAGE_RECORDINGS,     ///< Voice recordings.
    NET_PAGE_PICTURES,       ///< SSTV pictures.
    NET_PAGE_DETAILS,        ///< Battery and heap on the status page.
    NET_PAGE_SCRIPTS,        ///< Scripts, their state and log.
    NET_PAGE_WWW,            ///< Files of the folder /www.
    NET_PAGE_BOARD,          ///< Message board.
    NET_PAGE_CONFIG,         ///< Form for the radio and the settings.
    NET_PAGE_RUN,            ///< Scripts in /www that write a page.
    NET_PAGE_FILES,          ///< Every file but the secret ones.
    NET_PAGE_APRS,           ///< APRS stations.
    NET_PAGE_POCSAG,         ///< Pages of the pager mode.
    NET_PAGE_SENSORS,        ///< Sensors and remotes heard in the mode OOK.
    NET_PAGE_SONDE,          ///< Weather balloons.
    NET_PAGE_WARNINGS,       ///< Weather warnings.
    NET_PAGE_SIGNAL,         ///< Signal strength and band scope as graphs.
    NET_PAGE_SATELLITES,     ///< Next passes.
    NET_PAGE_CHAT,           ///< Chat room.
    NET_PAGE_GAMES,          ///< Games.
    NET_PAGE_ABOUT,          ///< The radio, the firmware, number of visits.
    NET_PAGE_NUM,            ///< Number of them, not one.
};

/**
 * Frequencies corrected for the Doppler shift, core/sat_track.h.
 */
enum satDoppler {
    SAT_DOPPLER_OFF = 0, ///< None.
    SAT_DOPPLER_RX,      ///< The receiver's.
    SAT_DOPPLER_BOTH,    ///< The transmitter's too.
    SAT_DOPPLER_NUM,     ///< Number of choices, not a choice.
};

/**
 * How long the report of an over is shown, core/over_report.h.
 */
enum overReport {
    OVER_REPORT_OFF = 0,
    OVER_REPORT_5S,
    OVER_REPORT_10S,
    OVER_REPORT_NEXT, ///< Until the next over ends.
    OVER_REPORT_NUM,  ///< Number of choices, not a choice.
};

/**
 * What the radio does in the area of a zone, core/zone_place.h.
 */
enum zoneAuto {
    ZONE_AUTO_OFF = 0,
    ZONE_AUTO_ASK,    ///< Offer the zone.
    ZONE_AUTO_SWITCH, ///< Go to it.
    ZONE_AUTO_NUM,    ///< Number of choices, not a choice.
};

/**
 * Where the digits run their shortcuts, core/shortcut.h.
 */
enum shortcutUse {
    SHORTCUT_USE_OFF = 0,
    SHORTCUT_USE_MENU, ///< In the main menu.
    SHORTCUT_USE_HELD, ///< There, and held on the main screens.
    SHORTCUT_USE_NUM,  ///< Number of choices, not a choice.
};

/**
 * When a station of a net counts as quiet, core/roll_call.h.
 */
enum rollQuiet {
    ROLL_QUIET_OFF = 0,
    ROLL_QUIET_5M,
    ROLL_QUIET_10M,
    ROLL_QUIET_15M,
    ROLL_QUIET_30M,
    ROLL_QUIET_60M,
    ROLL_QUIET_NUM, ///< Number of choices, not a choice.
};

/**
 * How a time of /config/schedule.txt is announced, core/schedule.h.
 */
enum scheduleAlert {
    SCHEDULE_ALERT_OFF = 0, ///< Not at all.
    SCHEDULE_ALERT_SCREEN,  ///< On the screen.
    SCHEDULE_ALERT_BEEP,    ///< And with a beep.
    SCHEDULE_ALERT_NUM,     ///< Number of choices, not a choice.
};

/**
 * Calls to this radio that nobody answers, core/missed_calls.h.
 */
enum missedMode {
    MISSED_OFF = 0, ///< Not looked for.
    MISSED_LIST,    ///< Listed, with the recording if there is one.
    MISSED_RECORD,  ///< Every call to this radio is also recorded.
    MISSED_NUM,     ///< Number of choices, not a choice.
};

/**
 * Tone notch in received voice, core/rx_filter.h.
 */
enum rxNotch {
    RX_NOTCH_OFF = 0, ///< None.
    RX_NOTCH_MANUAL,  ///< At rx_notch_hz.
    RX_NOTCH_AUTO,    ///< Follows the strongest steady tone.
    RX_NOTCH_NUM,     ///< Number of choices, not a choice.
};

/**
 * What another radio is told that asks how this one is
 * (docs/specs/remote-status.md).
 */
enum remoteStatusMode {
    REMOTE_STATUS_OFF = 0, ///< Nothing.
    REMOTE_STATUS_PLAIN,   ///< The mode and the time since power-on.
    REMOTE_STATUS_ALL,     ///< With the password also battery and position.
    REMOTE_STATUS_NUM,     ///< Number of choices, not a choice.
};

/**
 * What relays by itself: the parrot repeater, core/parrot.h, and the text
 * gateway.
 */
enum relayMode {
    RELAY_OFF = 0, ///< Does nothing.
    RELAY_ONCE,    ///< Until the radio is switched off.
    RELAY_ALWAYS,  ///< Also after the next power-on.
    RELAY_MODES,   ///< Number of choices, not a choice.
};

/**
 * From an over to its repetition by the parrot.
 */
enum parrotPause {
    PARROT_PAUSE_500MS = 0, ///< Half a second.
    PARROT_PAUSE_1S,        ///< 1 second.
    PARROT_PAUSE_2S,        ///< 2 seconds.
    PARROT_PAUSE_5S,        ///< 5 seconds.
    PARROT_PAUSES,          ///< Number of choices, not a choice.
};

/// Default range scripts may transmit in, Hz: the 433 MHz ISM band.
#define SCRIPT_TX_LOW_DEFAULT 433050000
#define SCRIPT_TX_HIGH_DEFAULT 434790000

/// Default gain of the radio modem's 8 kHz receive baseband.
#define CHIP_RX_GAIN_DEFAULT 3

/**
 * When the theme of the night replaces the other one, core/theme_auto.h.
 */
enum nightMode
{
    NIGHT_OFF = 0, // Never
    NIGHT_CLOCK,   // Between two hours
    NIGHT_SUN,     // From sunset to sunrise
    NIGHT_MODES,
};

/**
 * What is held back after power-on, core/safe_start.h.
 */
enum safeStart
{
    SAFE_START_OFF = 0, // Nothing
    SAFE_START_NO_TX,   // All that transmits without the PTT key
    SAFE_START_QUIET,   // A loud volume
    SAFE_START_BOTH,
    SAFE_START_MODES,
};

/**
 * For how long.
 */
enum safeStartTime
{
    SAFE_START_10S = 0,
    SAFE_START_30S,
    SAFE_START_1M,
    SAFE_START_2M,
    SAFE_START_5M,
    SAFE_START_TIMES,
};

/**
 * Highest volume meanwhile, percent.
 */
enum safeStartVolume
{
    SAFE_START_10 = 0,
    SAFE_START_25,
    SAFE_START_50,
    SAFE_START_VOLUMES,
};

/**
 * Power off after this long without use, core/idle_off.h.
 */
enum idleOffTime
{
    IDLE_OFF_NEVER = 0,
    IDLE_OFF_10M,
    IDLE_OFF_30M,
    IDLE_OFF_1H,
    IDLE_OFF_2H,
    IDLE_OFF_4H,
    IDLE_OFF_8H,
    IDLE_OFF_TIMES,
};

/**
 * Time the history of the fox hunt shows, core/fox_history.h.
 */
enum foxHistorySpan
{
    FOX_HISTORY_1M = 0,
    FOX_HISTORY_5M,
    FOX_HISTORY_15M,
    FOX_HISTORY_60M,
    FOX_HISTORY_SPANS,
};

/**
 * How long a file is offered again when the other radio is not heard.
 */
enum fileRetry {
    FILE_RETRY_OFF = 0, ///< The transfer ends, as it always did.
    FILE_RETRY_5M,
    FILE_RETRY_15M,
    FILE_RETRY_60M,
    FILE_RETRY_NUM,
};

/**
 * From the loudest to the quietest volume, docs/specs/volume.md.
 */
enum volumeRange {
    VOLUME_RANGE_FULL = 0, ///< All the gains of the chip, 91 dB.
    VOLUME_RANGE_60,
    VOLUME_RANGE_45,
    VOLUME_RANGE_30,
    VOLUME_RANGES,
};

/**
 * How long the boot screen stays.
 */
enum bootTime
{
    BOOT_TIME_1S = 0,
    BOOT_TIME_2S,
    BOOT_TIME_3S,
    BOOT_TIME_5S,
    BOOT_TIMES,
};

/**
 * What the screen shows at power-on.
 *
 * @param s: the settings.
 * @return enum bootScreen.
 */
static inline uint8_t settings_bootScreen(const settings_t *s)
{
    return (uint8_t)(s->bootScreen | (s->bootScreenHigh << 1));
}

/**
 * Set what the screen shows at power-on.
 *
 * @param s: the settings.
 * @param screen: enum bootScreen.
 */
static inline void settings_setBootScreen(settings_t *s, const uint8_t screen)
{
    s->bootScreen = screen & 1;
    s->bootScreenHigh = (screen >> 1) & 1;
}

/**
 * What the QR code on the screen tells.
 */
enum qrContent
{
    QR_POSITION = 0, // geo: with the position
    QR_MAP,          // A link to a map with it
    QR_CALLSIGN,
    QR_DMR_ID,
    QR_CHANNEL,      // Name, frequencies and mode
    QR_CONTENTS,
};

/**
 * Settings of a radio without saved ones (core/settings_default.c).
 */
extern const settings_t default_settings;

/**
 * Action of the F1 key on the main screens.
 *
 * @param s: the settings.
 * @param longPress: of the long press, else of the short one.
 * @return enum keyAction.
 */
static inline uint8_t settings_keyAction(const settings_t *s,
                                         const bool longPress)
{
    if (longPress)
        return (uint8_t)(s->keyF1Long | (s->keyF1LongHigh << 4));

    return (uint8_t)(s->keyF1Short | (s->keyF1ShortHigh << 4));
}

/**
 * Set the action of the F1 key on the main screens.
 *
 * @param s: the settings.
 * @param longPress: of the long press, else of the short one.
 * @param action: enum keyAction.
 */
static inline void settings_setKeyAction(settings_t *s, const bool longPress,
                                         const uint8_t action)
{
    if (longPress) {
        s->keyF1Long = action & 0x0F;
        s->keyF1LongHigh = (action >> 4) & 1;
    } else {
        s->keyF1Short = action & 0x0F;
        s->keyF1ShortHigh = (action >> 4) & 1;
    }
}

#ifdef CONFIG_NET_SERVICES
/**
 * Whether the web page may show something.
 *
 * @param s: the settings.
 * @param page: enum netPage.
 * @return true if it is on.
 */
static inline bool settings_netPage(const settings_t *s, const uint8_t page)
{
    const uint32_t pages = s->netPages
                         | ((uint32_t)s->netPagesMore << NET_PAGE_APRS);

    return ((pages >> page) & 1) != 0;
}

/**
 * Let the web page show something or not.
 *
 * @param s: the settings.
 * @param page: enum netPage.
 * @param on: true to show it.
 */
static inline void settings_setNetPage(settings_t *s, const uint8_t page,
                                       const bool on)
{
    const uint8_t bit = (page < NET_PAGE_APRS) ? page : (page - NET_PAGE_APRS);
    const uint16_t mask = 1U << bit;
    const uint16_t old = (page < NET_PAGE_APRS) ? s->netPages : s->netPagesMore;
    const uint16_t pages = on ? (old | mask) : (old & ~mask);

    if (page < NET_PAGE_APRS)
        s->netPages = pages;
    else
        s->netPagesMore = pages;
}
#endif

/**
 * Mode SSTV pictures are sent in.
 *
 * @param s: the settings.
 * @return enum sstv_mode, protocols/data/sstv.h; up to 15 when damaged.
 */
static inline uint8_t settings_sstvTxMode(const settings_t *s)
{
    return (uint8_t)(s->sstvTxModeLow | (s->sstvTxModeHigh << 2));
}

/**
 * Set the mode SSTV pictures are sent in.
 *
 * @param s: the settings.
 * @param mode: enum sstv_mode.
 */
static inline void settings_setSstvTxMode(settings_t *s, const uint8_t mode)
{
    s->sstvTxModeLow = mode & 0x03;
    s->sstvTxModeHigh = (mode >> 2) & 0x03;
}

#endif /* SETTINGS_H */
