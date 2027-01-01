/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/auto_tx.h"
#include "core/morse_trainer.h"
#include "core/channel_digits.h"
#include "core/dmr_roam.h"
#include "core/voice_level.h"
#include "core/mic_comp.h"
#include "core/lone_worker.h"
#include "core/msg_delivery.h"
#include "core/dmr_call.h"
#include "core/pocsag_rx.h"
#include "core/sat_track.h"
#include "core/usb_sound.h"
#include "core/code_squelch.h"
#include "core/settings.h"
#include "core/rx_all.h"
#include "core/rx_filter.h"
#include "hwconfig.h"
#include "protocols/data/sstv.h"
#include "protocols/data/same.h"

const settings_t default_settings =
{
    .brightness = 100,                  // Brightness
#ifdef CONFIG_SCREEN_CONTRAST
    .contrast = CONFIG_DEFAULT_CONTRAST, // Contrast
#else
    .contrast = 255,                    // Contrast
#endif
    .sqlLevel = 4,                      // Squelch level, 4 = S3
    .voxLevel = 0,                      // No VOX on the microphone
    .utc_timezone = 0,                  // UTC Timezone
    .gps_enabled = false,               // GPS enabled
    .callsign = "N0CALL",               // Default callsign
    .display_timer = TIMER_30S,         // 30 seconds
    .m17_can = 0,                       // M17 CAN
    .vpLevel = 0,                       // Voice prompts off
    .vpPhoneticSpell = 0,               // Phonetic spell off
    .macroMenuLatch = 1,                // Automatic latch of macro menu enabled
    .m17_can_rx = false,                // Check M17 CAN on RX
    .m17_dest = "",                     // Empty M17 destination
    .showBatteryIcon = false,           // Display battery icon
    .gpsSetTime = false,                // Update RTC with GPS
    .M17_meta_text = "OpenRTX",         // Default M17 meta text
    .dmr_id = 0,                        // DMR ID not set
    // DMR filter: channel talkgroup and RX group
    .dmr_tgFilter = 1,
    .dmr_ccAny = 0,                     // DMR: channel colour code only
    .rtty_text = "",                    // Empty RTTY text
    .pocsag_ric = 0,                    // POCSAG destination capcode
    .pocsag_baud = 1200,                // POCSAG baud rate
    .pocsag_text = "",                  // Empty POCSAG message text
    .ook_profiles = {
        {"Remote 1", 0U, 350U, 5U, OOK_PROTOCOL_EV1527, 0U, 0U, false},
        {"Remote 2", 0U, 350U, 5U, OOK_PROTOCOL_EV1527, 0U, 0U, false},
        {"Remote 3", 0U, 350U, 5U, OOK_PROTOCOL_EV1527, 0U, 0U, false},
        {"Remote 4", 0U, 350U, 5U, OOK_PROTOCOL_EV1527, 0U, 0U, false},
    },
    .ook_selected_profile = 0U,
    .rtty_sms_enabled = false,
    .rtty_sms_source = 0U,
    .rtty_sms_destination = 0U,
    .rtty_sms_sequence = 0U,
    .cw_text = "",                      // Unused, messages are the messenger's
    .cw_wpm = 20U,
    .pocsag_own_ric = 0U,
    .cw_keying = CW_KEYING_CARRIER,
    .aprs_message_to = "",
    .aprs_message_text = "",
    .masterTxPowerLevel = TX_POWER_1_W,
    .masterTxPowerCustom = 4095U,       // Custom APC: the 12-bit DAC maximum
    .pulse_pa_hold = false,             // OOK/CW: key PA and APC together
    .pulse_pa_lead_ms = 0U,             // OOK/CW: no delay before first pulse
    .sqlDbm = -110,                     // Squelch -110 dBm, the old level 4
    .rssiOffsetVhf = 0,                 // No RSSI correction on VHF
    .rssiOffsetUhf = 0,                 // No RSSI correction on UHF
    .toneTail = TONE_TAIL_OFF,          // No tone tail
    .toneTailMs = TONE_TAIL_DEFAULT_MS, // Tone tail length
    .sstv_rx_speaker = false,           // SSTV: decode without the speaker
    .scopeStep = SCOPE_STEP_DEFAULT,    // Band scope step 12.5 kHz
    .scopeBins = SCOPE_BINS_DEFAULT,    // Band scope 64 bins
    .scopeWaterfall = 1,                // Band scope waterfall shown
    .foxBeep = 1,                       // Fox hunt beep on
    .foxPitch = FOXHUNT_PITCH_DEFAULT,  // Fox hunt pitch 400-1600 Hz
    .scopeWrap = 0,                     // Band scope stops at the band edges
    .scopeSettle = SCOPE_SETTLE_DEFAULT, // Band scope settle 500 us
    .scopeKeepFirst = 0,                // Band scope drops the 1st RSSI reading
    .scopeDecay = SCOPE_DECAY_DEFAULT,  // Band scope peaks fall 1 dB a sweep
    .scopeRange = SCOPE_RANGE_DEFAULT,  // Band scope bars up to -47 dBm
    .foxVolume = FOXHUNT_VOLUME_DEFAULT, // Fox hunt beep at the speaker volume
    .foxTop = FOXHUNT_TOP_DEFAULT,      // Fox hunt top pitch at -40 dBm
    .foxPeriod = FOXHUNT_PERIOD_DEFAULT, // Fox hunt beep every 600 ms
    .m17_deviation_hz = DEVIATION_M17_HZ, // M17 deviation
    .ysf_deviation_hz = DEVIATION_YSF_HZ, // YSF deviation
    .dmr_deviation_hz = DEVIATION_DMR_HZ, // DMR deviation
    .chip_path = 0,                     // M17/YSF through the MCU where it can
    .chip_rx_inv_vhf = 0,               // Modem RX not inverted on VHF
    .chip_rx_inv_uhf = 0,               // Modem RX not inverted on UHF
    .chip_tx_invert = 0,                // Modem TX not inverted
    .chip_rx_gain = CHIP_RX_GAIN_DEFAULT, // Modem RX gain
    .chip_idle = CHIP_IDLE_ALTERNATE,   // Modem idle symbols
    .chip_dibits = CHIP_DIBITS_ETSI,    // Modem symbol bits
    .chip_timeout = CHIP_TIMEOUT_200MS, // Modem stall time
    .scanResume = 0,                    // Scan resumes when the carrier drops
    .scanPtt = 0,                       // PTT while seeking: back to the start
    .scanPriorityOnStop = 1,            // Priority looks on a stop too
    .scanDelete = 0,                    // Deleted for this scan only
    .scanListOff = 0,                   // Scan the channel's scan list
    .scanHang = 20,                     // Scan hang time 2 s
    .scanDwell = 50,                    // Scan dwell time 5 s
    // VFO scan edges not set: the VFO's band
    .scanLower = 0,
    .scanUpper = 0,
    .scanPriority = 0,                  // No priority channel
    .scanPriorityTime = 2,              // Priority look every 2 s
    .scanSkip = { 0 },                  // No skipped channel
    .scanGuard = 9,                     // Scan guard 90 ms
    // Listen FM, tone, DMR, M17, YSF (10 ms)
    .scanListen = { 6, 25, 36, 16, 20 },
    .dualWatch = 0,                     // Dual watch off
    .dualMode = 0,                      // Dual watch switches to a signal on B
    .dualQuiet = 30,                    // Dual watch quiet time 3 s
    .dualInterval = 15,                 // Dual watch peek interval 1.5 s
    // Side B VFO: set from the hardware bands
    .dualVfoB = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, "", "",
        { 0, 0, 0, 0, 0 },
        { { 0, 0, 0, 0, 0, 0, 0 } },
    },
    .dualHang = 20,                     // Dual watch holds 2 s after the signal
    .dualGuard = 9,                     // Dual watch settling time 90 ms
    .dualAlert = 0,                     // Dual watch alerts once per signal
    // PTT while holding: TX on the side shown
    .dualPtt = 0,
    // Log written only with the squelch closed
    .log_flush_rx = 0,
    .log_period = 1,                    // Log flushed every 5 s
    .log_level = 3,                     // Every log line kept (LOG_LEVEL_DEBUG)
    .log_ring = 1,                      // 2 KB log ring
    .fmMicGain = FM_MIC_GAIN_DEFAULT,   // FM microphone gain -3 dB
    .dmrMicGain = DMR_MIC_GAIN_DEFAULT, // DMR microphone gain +3 dB
    .dmrTxShift = CONFIG_DMR_TX_SHIFT_HZ / TX_SHIFT_UNIT_HZ, // DMR TX shift
    // POCSAG UHF TX shift
    .pocsagTxShift = CONFIG_POCSAG_TX_SHIFT_HZ / TX_SHIFT_UNIT_HZ,
    .ysfPreamble = YSF_PREAMBLE_DEFAULT, // YSF preamble 2 frames
    .sqlHysteresis = 0,                 // Squelch hysteresis 1 dB
    .toneTailDcs = TONE_TAIL_DCS_TURN_OFF, // DCS tail: turn-off tone
    .sMeterScale = SMETER_S9_73,        // S9 at -73 dBm
    .longPress = LONG_PRESS_700,        // Long press 700 ms
    .usbFilesExit = 0,                  // USB Files ends only with Back
    .bandplan_region = 0,               // Band plan of IARU Region 1
    .shift_auto = 0,                    // TX shift set by hand only
    .event_log = 1,                     // Event log on
    .tx_status = 1,                     // TX status line on
    .tx_timer = 0,                      // No TX timer
    // M17 reflector commands on the next PTT
    .m17CmdSend = M17_CMD_SEND_PTT,
    .m17CmdLength = M17_CMD_LENGTH_12,  // M17 command sent at once: 12 frames
    // M17 messages wait up to 5 s for the channel
    .m17BusyWait = M17_BUSY_WAIT_5S,
    // SSTV pictures not saved (SSTV_SAVE_OFF)
    .sstv_save = 0,
    .sstv_keep = 2,                     // 20 SSTV pictures kept
    .screenshotKey = SCREENSHOT_KEY_F1, // Screenshot with MONI and F1
    .csvMerge = 0,                      // CSV import mirrors the files
    .homeScreen = 0,                    // As before (HOME_SCREEN_NORMAL)
    .bootScreen = 0,                    // The logo (BOOT_SCREEN_LOGO)
    .menuMemory = 1,                    // Menus keep the entry of each level
    .textScroll = TEXT_SCROLL_PAGE,     // Files viewer scrolls by page
    .sqlStep = SQL_STEP_1DB,            // MONI+Up/Down moves the squelch 1 dB
    .sqlAutoMargin = SQL_MARGIN_6DB,    // Auto squelch 6 dB above the noise
    .recAuto = REC_DIR_OFF,             // No auto record
    .recFm = 1,                         // Auto record FM
    .recM17 = 1,                        // Auto record M17
    .recDmr = 1,                        // Auto record DMR
    .recYsf = 1,                        // Auto record System Fusion
    .recManualDir = REC_DIR_BOTH,       // Manual recording takes RX and TX
    .recFmFormat = REC_CHOICE_CODEC2,   // FM recorded as Codec2
    .recMemoFormat = REC_CHOICE_WAV,    // Memos recorded as WAV
    .recFmTx = 0,                       // FM TX straight from the microphone
    .recRxStopsPlay = 1,                // A signal ends playback
    .recCommit = REC_COMMIT_30S,        // Recording committed every 30 s
    .recHang = REC_HANG_2S,             // An over ends after 2 s of silence
    .recMinFree = REC_MIN_FREE_256K,    // Recording stops below 256 KB free
    .txLowTrim = 0,                     // Levels below 50 mW as estimated
    .keyF1Short = KEY_ACTION_DEFAULT,   // Short F1 as before
    .keyF1Long = KEY_ACTION_DEFAULT,    // Long F1 as before
    .keyF1ShortHigh = 0,
    .keyF1LongHigh = 0,
    .gpsFormat = GPS_FORMAT_DD,         // GPS position in decimal degrees
    .gpsTripTo = 0,                     // Trip bearing from the start point
    .vbatTrim = 0,                      // Battery reading not trimmed
    .scopePeaksOff = 0,                 // Band scope peak hold shown
    .scopeCapture = 0,                  // Band scope listens on a key only
    .usbSound = USB_SOUND_RADIO,        // USB sound card records the radio
    .usbSoundTx = 0,                    // PTT sends the microphone
    .usbSoundSpk = 0,                   // The PC's audio is not heard
    .usbSound48k = 0,                   // The card runs at the audio's rate
    .totAlert = TOT_ALERT_OFF,          // No beep before the TX timer runs out
    .txTimerEnd = 0,                    // TX timer only shown
    .pttToggle = 0,                     // PTT held to transmit
    .toneSearchTx = 0,                  // Tone search sets the RX tone only
    .rogerBeep = 0,                     // No roger beep (ROGER_BEEP_OFF)
    .aprsDigi = APRS_DIGI_OFF,          // APRS digipeater off
    .aprsFec = APRS_FEC_OFF,            // APRS sent as plain AX.25
    .sameRx = 0,                        // No weather alerts
    .sqlMode = SQL_MODE_RSSI,           // Squelch on signal strength
    .noiseSql = NOISE_SQL_LEVEL_DEFAULT, // Noise squelch level
    .gpxLog = GPX_LOG_OFF,              // No GPX track log
    .gpsSurvey = GPS_SURVEY_OFF,        // No coverage survey
    .pocsagRicFilter = 0,               // POCSAG RX: own RIC, else every RIC
    .pocsagSave = 1,                    // Received pages to a file
    .theme = THEME_DEFAULT,             // Original colours
    // Custom theme starts as the default one
    .themeCustom = {
        PALETTE_BLACK, PALETTE_WHITE, PALETTE_GREY, PALETTE_AMBER,
        PALETTE_WHITE, PALETTE_RED, PALETTE_GREEN, PALETTE_LIME,
        PALETTE_CHARCOAL,
    },
    .kissTx = 0,                        // KISS frames from the PC not sent
    .gamesRadio = 0,                    // No games over radio
    .kissSerial = 0,                    // KISS through rtxctl.py kiss only
    .dmrAliasTx = 0,                    // No talker alias sent
    .dmrRadioCheckReply = 0,            // A radio check is not answered
    .dmrUdpCompress = 0,                // Full UDP headers
    .usbNetTx = 0,                      // USB Network only receives
    .dmrDataAck = 0,                    // Confirmed data is not answered
    .dmrPingReply = 0,                  // Pings are not answered
    .dmrReply = DMR_REPLY_OFF,          // PTT calls the channel's contact
    .dmrAdmit = DMR_ADMIT_ALWAYS,       // PTT works on a busy channel
    .dmrTones = DMR_TONES_OFF,          // No tones around DMR calls
    .standby = STANDBY_MODE_OFF,        // The knob powers the radio down
    .standbyTime = STANDBY_4H,          // Standby lasts 4 h at most
    .standbyTx = 0,                     // Standby does not transmit
    .standbyStart = STANDBY_START_NOTHING, // Standby starts nothing
    .fmAdmit = FM_ADMIT_ALWAYS,         // PTT works on a busy channel
    .batteryWarn = 0,                   // No beep at a low battery
    .dmrCallAlertAck = 0,               // A call alert is not acknowledged
    .dmrEmergency = DMR_EMERGENCY_OFF,  // The emergency key action does nothing
    .dmrCcFinder = 0,                   // No colour code finder
    .meshRelay = 0,                     // Mesh: no relay
    .meshAck = 0,                       // Mesh: no ACK
    .meshTtl = 3,                       // Mesh: 3 hops, MESH_TTL_DEFAULT
    .audioRate = AUDIO_RATE_8K,         // WAV and USB sound at 8 kHz
    .recWavFormat = REC_WAV_PCM,        // WAV as 16-bit PCM
    .fileRx = 0,                        // Files from other radios refused
    .shareSpare = SHARE_SPARE_50,       // Files for many: half more
    .pttText = PTT_TEXT_COMPOSE,        // PTT in a text mode: compose
    .sstvTxModeLow = SSTV_MODE_MARTIN_M1, // SSTV pictures sent in Martin M1
    .sstvTxModeHigh = 0,
    .volumeLock = 0,                    // The knob sets the volume
    .selcallId = "00000",               // 5-tone ID
    .selcallStd = 0,                    // No 5-tone ID (SELCALL_OFF)
    .selcallWhen = 0,                   // 5-tone ID at PTT press
    .selcallRx = 0,                     // 5-tone IDs of callers not shown
    .fmDataId = 0,                      // No MDC1200 or FleetSync IDs
    .toneSearchKind = 0,                // Tone search: CTCSS, then DCS
    .pin = "",                          // No power-on PIN
    .blackout = 0,                      // LEDs as usual (BLACKOUT_OFF)
    .autoLock = AUTO_LOCK_OFF,          // The keys lock only when asked to
    .voxHang = VOX_HANG_1S,             // VOX: a second of silence
    .lockPtt = 0,                       // The PTT works with locked keys
    .usbVoxHang = USB_SOUND_VOX_HANG_DEFAULT, // USB TX Auto: 0.5 s
    .mdcId = "",                        // No MDC1200 ID
    .mdcTx = 0,                         // Not sent (MDC_TX_OFF)
    .mdcDelay = 0,                      // 100 ms before it
    .m17Speed = 0,                      // As M17 has it (M17_SPEED_NORMAL)
    .m17Preamble = 0,                   // 160 ms (M17_PREAMBLE_160)
#ifdef CONFIG_SCRIPT
    .scriptTx = 0,                      // Scripts do not transmit
    .scriptBoot = 0,                    // No scripts at power-on
    .scriptTxTime = SCRIPT_TX_10S,      // Scripts: at most 10 s a time
    .scriptTxShare = SCRIPT_TX_5_PERCENT, // and 5 % of the time
    .scriptTxLow = SCRIPT_TX_LOW_DEFAULT,
    .scriptTxHigh = SCRIPT_TX_HIGH_DEFAULT,
#endif
    .rxSave = RX_SAVE_OFF,              // The receiver never sleeps
    .rxSaveSleep = RX_SAVE_200MS,       // if it does, 0.2 s at a time
#ifdef CONFIG_NET_SERVICES
    .netServices = NET_SERVICES_OFF,    // No web page on USB Network
    .netChange = 0,                     // It changes nothing
    .netPassword = "",                  // The network reads the status only
    .netPages = 0,                      // Each page is allowed by itself
    .netAir = 0,                        // No answer by radio
    .netAirChange = 0,
    .netAirHostlink = 0,
    .netAirErrors = 0,
    .netAirKnown = 0,
    .netAirTime = SCRIPT_TX_10S,        // At most 10 s a time
    .netAirShare = SCRIPT_TX_10_PERCENT, // and 10 % of the time
    .netAddress = NET_ADDRESS_PRIVATE,  // 12.x is of the Internet
    .netIp = "",
#endif
    .satDoppler = SAT_DOPPLER_OFF,      // No Doppler correction
    .satMinElevation = 2,               // Passes from 10 degrees up
    .radarCourseUp = false,                // North at the top of the radar
    .gpsFixed = false,                     // The fixed position is not used
    .gpsFixedLat = 0,                      // Not set
    .gpsFixedLon = 0,                      // Not set
    .recMissed = MISSED_LIST,              // Missed calls are listed
    .cwTrainSpeed = MORSE_SPEED_12,        // Morse trainer at 12 words a minute
    .cwTrainLesson = 1,                    // The first two letters
    .dtmfKeys = 0,                      // Digits and *, # is the 1750 Hz tone
    .freqTrim = 0,                      // Oscillator as calibrated
    .standbyPin = 0,                    // No PIN after standby
    .aprsBeacon = APRS_BEACON_OFF,      // APRS sends nothing by itself
    .aprsMove = APRS_MOVE_OFF,
    .aprsAck = 0,
    .aprsPath = APRS_PATH_NONE,         // Direct
    .dmrPreamble = 0,                   // DMR data starts with its header
    .msgNotice = MSG_NOTICE_KEY,        // Not missed when away
    .msgSound = 1,
    .msgRepeat = MSG_REPEAT_OFF,        // Messages are sent once
    .dmrRoam = DMR_ROAM_OFF,            // Stay on the DMR repeater
    .dmrRoamWake = 0,                   // ... without transmitting
    .dmrPositionTx = 0,                 // DMR calls carry no position
    .dmrVoiceLevel = VOICE_LEVEL_AS_SENT,// DMR voices as decoded
    .ysfDgIdTx = 0,                     // YSF: DG-ID 00
    .ysfDgIdRx = 0,                     // YSF: calls of every DG-ID
    .ookRx = 1,                            // Remotes and sensors are heard
    .ookRxLevel = 4,                       // As the simulations say
    .converterOffset = 0,               // Frequencies as tuned
    .converterOn = 0,
    .converterTx = 0,                   // No TX into a converter
    .rxNotchHz = RX_NOTCH_HZ_DEFAULT,
    .rxBass = 0,                        // Received audio as it comes
    .rxMid = 0,
    .rxTreble = 0,
    .rxNotch = RX_NOTCH_OFF,
    .parrot = RELAY_OFF,                   // Overs are not repeated
    .parrotPause = PARROT_PAUSE_1S,        // A second after the over
    .parrotId = true,                      // With the callsign in Morse
    .gateway = RELAY_OFF,                  // Messages are not sent on
    .gatewayChannel = 0,                   // On the frequency in use
    .remoteStatus = REMOTE_STATUS_OFF,     // Other radios get no answer
    .msgEncrypt = 0,                       // Forbidden on most amateur bands
    .relayTime = SCRIPT_TX_30S,            // Relayed for half a minute at most
    .relayShare = SCRIPT_TX_10_PERCENT,    // and 10 % of the time
#ifdef CONFIG_NET_SERVICES
    .netDns = "",                          // The PC answers for names
    .netWay = NET_WAY_AIR,                 // Browser and terminal by radio
    .netShell = NET_SHELL_OFF,             // No command line
    .netChat = 0,                          // No chat room
    .netAirUsb = NET_AIR_USB_PC,           // The PC has the DMR ID
    .netAirId = 0,                         // No second one
#endif
    .scheduleAlert = SCHEDULE_ALERT_BEEP, // Nothing without the file
    .scheduleTune = 0,                  // The radio stays where it is
    .txInMenus = 0,                     // The PTT works on the main screens
    .txOwn = TX_OWN_MAIN,               // And so does all else that sends
    .codeSql = CODE_SQL_OFF,            // Every signal opens the squelch
    .codeSqlHold = CODE_SQL_HOLD_30S,
    .codeSqlBeep = 1,                   // Nothing without the code squelch
    .dtmfRx = 0,                        // No DTMF digits shown
    .dtmfCode = "",                     // No code
    .aprsSmart = APRS_SMART_OFF,        // The speed does not count
    .aprsSlow = APRS_SLOW_30M,          // For when it does
    .aprsFast = APRS_FAST_2M,
    .aprsDecay = 0,                     // As often standing still
    .aprsData = APRS_DATA_BOTH,         // Course, speed and altitude
    .aprsSsid = 0,                      // That of the callsign
    .aprsPower = 0,                     // The power of the mode in use
    .aprsWide = 0,                      // 12.5 kHz
    .aprsSymbol = "/>",                 // A car
    .aprsComment = "",
    .aprsFrequency = 0,                 // No beacons from other modes
    .channelDigits = CHANNEL_DIGITS_2S, // Digits go to a channel, after 2 s
#ifdef CONFIG_NET_SERVICES
    .netPagesMore = 0,                  // Each page is allowed by itself
    .netWrite = NET_WRITE_PASSWORD,     // Chat and board: no guests
    .netAirWrite = NET_WRITE_OFF,       // By radio nobody writes
#endif
    .gpsFixedSend = 0,                  // The fixed position is not sent
    .nxdnRate = 0,                      // 4800 bit/s, 6.25 kHz
    .nxdnRxRan = 0,                     // NXDN: calls of every RAN
    .nxdnTxRan = 0,                     // NXDN: RAN 0
    .nxdnId = 0,                        // No unit ID: NXDN does not transmit
    .nxdnDest = NXDN_ID_ALL,            // Everyone
    .nxdnPrivate = 0,                   // As a group call
    .dstarTx = 0,                       // D-STAR does not transmit
    .dstarSuffix = "",                  // Nothing after the callsign
    .dstarUr = "CQCQCQ",                // Everyone
    .dstarRpt1 = "",                    // No repeater
    .dstarRpt2 = "",
    .dstarText = "",                    // No message
    .marineRx = 0,                      // No calls of the marine band
    .pagerRx = 0,                       // POCSAG and FLEX
    .netEdit = false,                   // Writing files is a choice
    .foxEar = false,                    // Fox hunt beeps by the whole range
    .satPicture = SAT_PICTURE_2K,       // Few gaps in pictures from space
    .aprs4800 = false,                  // Packet at 1200 baud
    .pocsagCopies = POCSAG_COPIES_2M,   // One entry for repeated pages
    .overReport = OVER_REPORT_5S,       // A line after each over
    .rollQuiet = ROLL_QUIET_30M,        // Of a net, marked in the list
    .dualList = 0,                      // No list
    .dualRound = 0,                     // One of the list per interval
    .shortcuts = SHORTCUT_USE_HELD,     // Digits held or in the menu
    .zoneAuto = ZONE_AUTO_OFF,          // Zones stay as chosen
    .batteryLog = 0,                    // The page works without a file
    .nightMode = NIGHT_OFF,             // One theme day and night
    .nightTheme = 3,                    // THEME_NIGHT, for when it is on
    .nightFrom = 21,
    .nightTo = 6,
    .safeStart = SAFE_START_OFF,        // As ever: all is on at once
    .safeStartTime = SAFE_START_30S,    // For when it is on
    .safeStartVolume = SAFE_START_25,
    .idleOff = IDLE_OFF_NEVER,          // On until the knob
    .idleOffRx = 1,                     // Never in the middle of a talk
    .foxHistory = FOX_HISTORY_5M,       // Seen only when asked for
    .foxLog = 0,                        // No file
    .bootTime = BOOT_TIME_1S,
    .qrContent = QR_POSITION,
    .spectrumPeaks = 1,
    .micComp = MIC_COMP_OFF,            // The voice as it is spoken
    .loneTime = LONE_TIME_OFF,          // No timer
    .loneAnswer = LONE_ANSWER_1M,       // Then 30 s of countdown
    .loneAlarm = LONE_ALARM_SOUND,      // The alarm is not sent
    .samePlaces = "",                   // Alerts for all places
    .sameSound = SAME_SOUND_BEEPS,      // Three beeps
    .netReadPassword = "",              // Nobody only reads
    .rxAll = 0,                         // The mode of the channel alone
    .rxAllHold = RX_ALL_HOLD_3S,
    .rxAllFm = RX_ALL_FM_1S,
    .hotspotTx = 0,                     // A hotspot program only receives
    .txLock = 0,                        // The radio may transmit
    .autoTxMinute = AUTO_TX_MINUTE_10,  // By itself, all functions together
    .autoTxHour = AUTO_TX_HOUR_120,
    .volumeFine = 0,                    // The steps of the DAC
    .volumeRange = VOLUME_RANGE_FULL,   // As ever
    .volumeLow = 0,
    .msgAllModes = 0,                   // The usual ones, then the others
    .msgOneLine = 0,
    .fileRetry = FILE_RETRY_OFF,        // It would transmit for so long
};
