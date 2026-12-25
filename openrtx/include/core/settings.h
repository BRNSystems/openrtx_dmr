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
            _reserved9      : 4;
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
    int8_t  pocsagTxShift;               // POCSAG UHF TX shift, 100 Hz
    uint8_t ysfPreamble;                 // YSF preamble, frames
    uint8_t sqlHysteresis   : 2,         // Squelch hysteresis, dB - 1
            toneTailDcs     : 1,         // enum toneTailDcs
            sMeterScale     : 1,         // enum sMeterScale
            longPress       : 2,         // enum longPress
            _reserved13     : 2;
    uint8_t usbFilesExit    : 1,         // USB Files ends at the PC's close
            _reservedMtp1   : 7;
    uint8_t bandplan_region : 2,         // enum bandplanRegion, bandplan.h
            shift_auto      : 1,         // VFO TX shift from the band plan
            event_log       : 1,         // Event log on, core/eventlog.h
            tx_status       : 1,         // TX status line on
            tx_timer        : 3;         // TX timer, txstatus_timerS()
    uint8_t m17CmdSend     : 1,          // enum m17CmdSend
            m17CmdLength   : 2,          // enum m17CmdLength
            m17BusyWait    : 2,          // enum m17BusyWait
            _reservedM13a  : 3;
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
            _reservedRc1   : 1;
    uint8_t recFmFormat    : 2,          // enum recFormatChoice, FM
            recMemoFormat  : 2,          // enum recFormatChoice, mic memos
            recFmTx        : 1,          // FM TX through the MCU, recordable
            recRxStopsPlay : 1,          // A signal ends playback
            recCommit      : 2;          // enum recCommit
    uint8_t recHang        : 2,          // enum recHang
            recMinFree     : 2,          // enum recMinFree
            _reservedRc3   : 4;
    int8_t  txLowTrim;                   // APC units added below 50 mW
    uint8_t keyF1Short     : 4,          // enum keyAction, short F1
            keyF1Long      : 4;          // enum keyAction, long F1
    uint8_t gpsFormat      : 2,          // enum gpsFormat, GPS screen
            gpsTripTo      : 1,          // Trip bearing 0: from start, 1: to
            _reservedGp1   : 5;
    int8_t  vbatTrim;                    // Battery reading trim, 10 mV steps
    uint8_t scopePeaksOff  : 1,          // Band scope peak hold not shown
            _reservedSc1   : 7;
    uint8_t usbSound       : 2,          // enum usbSound, USB sound card
            usbSoundTx     : 2,          // enum usbSoundTx, PC's audio TX
            _reservedUs1   : 4;
    uint8_t totAlert       : 2,          // enum totAlert, TX timer beep
            txTimerEnd     : 1,          // The TX timer ends an FM over
            pttToggle      : 1,          // FM: a short PTT press latches TX
            toneSearchTx   : 1,          // Tone search sets the TX tone too
            _reservedFs1   : 3;
    uint8_t aprsDigi       : 2,          // enum aprsDigi, APRS digipeater
            _reservedAp1   : 6;
    uint8_t sqlMode        : 2,          // enum sqlMode, what opens the squelch
            noiseSql       : 5,          // Noise squelch level, 1 to 21
            _reservedNs1   : 1;
    uint8_t gpxLog         : 2,          // enum gpxLog, GPX track log period
            pocsagRicFilter : 1,         // enum pocsagRicFilter, POCSAG RX
            _reservedGx1   : 5;
    uint8_t theme          : 3,          // enum themeId, UI colours
            _reservedTh1   : 5;
    uint8_t themeCustom[THEME_ROLES];    // enum themePalette, by role
    uint8_t kissTx         : 1,          // APRS: transmit the PC's KISS frames
            _reservedKs1   : 7;
    uint8_t dmrAliasTx       : 1,        // Send the callsign as talker alias
            dmrRadioCheckReply : 1,      // Answer a radio check
            dmrCallAlertAck  : 1,        // Acknowledge a call alert
            dmrEmergency     : 2,        // enum dmrEmergency
            dmrCcFinder      : 1,        // Find the colour code of a signal
            _reservedDx1     : 2;
    uint8_t meshRelay      : 1,          // Mesh: relay frames of others
            meshAck        : 1,          // Mesh: answer ACK requests
            meshTtl        : 3,          // Mesh: hop limit of own messages
            _reservedMe1   : 3;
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
 * Format of a raw source of the voice recorder (FM, microphone): the
 * REC_FORMAT_ of core/rec_file.h less one.
 */
enum recFormatChoice
{
    REC_CHOICE_CODEC2 = 0, // Codec2 3200
    REC_CHOICE_AMBE,       // AMBE+2
    REC_CHOICE_PCM,        // WAV, 16-bit PCM
    REC_CHOICE_ULAW,       // WAV, mu-law
    REC_CHOICES,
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
    KEY_ACTION_DEFAULT = 0, ///< Voice prompt replay, summary or messages.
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
    KEY_ACTIONS,            ///< Number of actions.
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
    4095U,                        // Custom APC: the 12-bit DAC maximum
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
    0,                            // Log written only with the squelch closed
    1,                            // Log flushed every 5 s
    3,                            // Every log line kept (LOG_LEVEL_DEBUG)
    1,                            // 2 KB log ring
    0,                            // not used
    FM_MIC_GAIN_DEFAULT,          // FM microphone gain -3 dB
    DMR_MIC_GAIN_DEFAULT,         // DMR microphone gain +3 dB
    CONFIG_DMR_TX_SHIFT_HZ / TX_SHIFT_UNIT_HZ,    // DMR TX shift
    CONFIG_POCSAG_TX_SHIFT_HZ / TX_SHIFT_UNIT_HZ, // POCSAG UHF TX shift
    YSF_PREAMBLE_DEFAULT,         // YSF preamble 2 frames
    0,                            // Squelch hysteresis 1 dB
    TONE_TAIL_DCS_TURN_OFF,       // DCS tail: turn-off tone
    SMETER_S9_73,                 // S9 at -73 dBm
    LONG_PRESS_700,               // Long press 700 ms
    0,                            // not used
    0,                            // USB Files ends only with Back
    0,                            // not used
    0,                            // Band plan of IARU Region 1
    0,                            // TX shift set by hand only
    1,                            // Event log on
    1,                            // TX status line on
    0,                            // No TX timer
    M17_CMD_SEND_PTT,             // M17 reflector commands on the next PTT
    M17_CMD_LENGTH_12,            // M17 command sent at once: 12 frames
    M17_BUSY_WAIT_5S,             // M17 messages wait up to 5 s for the channel
    0,                            // not used
    0,                            // SSTV pictures not saved (SSTV_SAVE_OFF)
    2,                            // 20 SSTV pictures kept
    0,                            // not used
    SCREENSHOT_KEY_F1,            // Screenshot with MONI and F1
    0,                            // CSV import mirrors the files
    0,                            // not used
    1,                            // Menus keep the entry of each level
    TEXT_SCROLL_PAGE,             // Files viewer scrolls by page
    SQL_STEP_1DB,                 // MONI+Up/Down moves the squelch 1 dB
    SQL_MARGIN_6DB,               // Auto squelch 6 dB above the noise
    0,                            // not used
    REC_DIR_OFF,                  // No auto record
    1,                            // Auto record FM
    1,                            // Auto record M17
    1,                            // Auto record DMR
    REC_DIR_BOTH,                 // Manual recording takes RX and TX
    0,                            // not used
    REC_CHOICE_CODEC2,            // FM recorded as Codec2
    REC_CHOICE_PCM,               // Memos recorded as WAV PCM
    0,                            // FM TX straight from the microphone
    1,                            // A signal ends playback
    REC_COMMIT_30S,               // Recording committed every 30 s
    REC_HANG_2S,                  // An over ends after 2 s of silence
    REC_MIN_FREE_256K,            // Recording stops below 256 KB free
    0,                            // not used
    0,                            // Levels below 50 mW as estimated
    KEY_ACTION_DEFAULT,           // Short F1 as before
    KEY_ACTION_DEFAULT,           // Long F1 as before
    GPS_FORMAT_DD,                // GPS position in decimal degrees
    0,                            // Trip bearing from the start point
    0,                            // not used
    0,                            // Battery reading not trimmed
    0,                            // Band scope peak hold shown
    0,                            // not used
    USB_SOUND_RADIO,              // USB sound card records the radio
    0,                            // PTT sends the microphone
    0,                            // not used
    TOT_ALERT_OFF,                // No beep before the TX timer runs out
    0,                            // TX timer only shown
    0,                            // PTT held to transmit
    0,                            // Tone search sets the RX tone only
    0,                            // not used
    APRS_DIGI_OFF,                // APRS digipeater off
    0,                            // not used
    SQL_MODE_RSSI,                // Squelch on signal strength
    NOISE_SQL_LEVEL_DEFAULT,      // Noise squelch level
    0,                            // not used
    GPX_LOG_OFF,                  // No GPX track log
    0,                            // POCSAG RX: own RIC, else every RIC
    0,                            // not used
    THEME_DEFAULT,                // Original colours
    0,                            // not used
    {                             // Custom theme starts as the default one
        PALETTE_BLACK, PALETTE_WHITE, PALETTE_GREY, PALETTE_AMBER,
        PALETTE_WHITE, PALETTE_RED, PALETTE_GREEN, PALETTE_LIME,
        PALETTE_CHARCOAL,
    },
    0,                            // KISS frames from the PC not sent
    0,                            // not used
    0,                            // No talker alias sent
    0,                            // A radio check is not answered
    0,                            // A call alert is not acknowledged
    DMR_EMERGENCY_OFF,            // The emergency key action does nothing
    0,                            // No colour code finder
    0,                            // not used
    0,                            // Mesh: no relay
    0,                            // Mesh: no ACK
    3,                            // Mesh: 3 hops, MESH_TTL_DEFAULT
    0,                            // not used
};

#endif /* SETTINGS_H */
