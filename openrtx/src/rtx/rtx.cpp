/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/radio.h"
#include "hwconfig.h"
#include <string.h>
#include <errno.h>
#include "rtx/rtx.h"
#include "core/converter.h"
#include "core/rssi.h"
#include "core/noise_squelch.h"
#include "core/rx_watch.h"
#include "rtx/OpMode_FM.hpp"
#include "rtx/OpMode_M17.hpp"
#ifdef CONFIG_RTTY
#include "rtx/OpMode_RTTY.hpp"
#endif
#ifdef CONFIG_POCSAG
#include "rtx/OpMode_POCSAG.hpp"
#endif
#ifdef CONFIG_OOK
#include "rtx/OpMode_OOK.hpp"
#endif
#ifdef CONFIG_CW
#include "rtx/OpMode_CW.hpp"
#endif
#ifdef CONFIG_SSTV
#include "rtx/OpMode_SSTV.hpp"
#endif
#ifdef CONFIG_APRS
#include "rtx/OpMode_APRS.hpp"
#endif
#ifdef CONFIG_APRS_AUTO
#include "core/aprs_away.h"
#include "core/aprs_beacon.h"
#include "rtx/beacon_channel.h"
#endif
#ifdef CONFIG_DMR
#include "core/utils.h"
#include "interfaces/dmr.h"
#include "rtx/OpMode_DMR.hpp"
#include "rtx/OpMode_DMR2.hpp"
#endif
#ifdef CONFIG_YSF
#include "rtx/OpMode_YSF.hpp"
#endif
#ifdef CONFIG_NXDN
#include "rtx/OpMode_NXDN.hpp"
#endif
#ifdef CONFIG_DSTAR
#include "rtx/OpMode_DSTAR.hpp"
#endif
#ifdef CONFIG_P25
#include "rtx/OpMode_P25.hpp"
#endif
#ifdef CONFIG_SONDE
#include "rtx/OpMode_Sonde.hpp"
#endif
#ifdef CONFIG_BAND_SCOPE
#include "rtx/OpMode_Scope.hpp"
#endif
#ifdef CONFIG_RX_ALL
#include "rtx/OpMode_Detect.hpp"
#include "rtx/all_modes.h"
#endif
#ifdef CONFIG_EVENT_LOG
#include "core/state.h"
#include "rtx/overlog.h"
#endif
#include "interfaces/delays.h"
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#include "core/hostlink.h"
#include "interfaces/platform.h"
#endif
#include "core/trace.h"
#include "core/usb_sound.h"

static pthread_mutex_t   *cfgMutex;     // Mutex for incoming config messages
static const rtxStatus_t *newCnf;       // Pointer for incoming config messages
static uint8_t            newSmsTx;     // Messenger TX request not yet taken
static rtxStatus_t        rtxStatus;    // RTX driver status
static rssi_t             rssi;         // Current RSSI in dBm, uncorrected
static int8_t             rssiOffset;   // Correction of the RX band, dB
static bool               reinitFilter; // Flag for RSSI filter re-initialisation
#ifdef CONFIG_VOICE_RECORDER
static bool               pttWas;       // PTT at the last step, recorder
#endif
#ifdef CONFIG_DMR
static uint32_t dmrRxGroup[DMR_RX_GROUP_SIZE]; // RX group, copied in rtx_task()
#endif
static freq_t             prevRxFrequency; // RX frequency of the last configuration
static uint32_t           txStart;      // Tick the TX began, ms; 0 outside TX
#ifdef CONFIG_EVENT_LOG
static struct overLog     overLog;      // Overs for the event log
#endif

#if defined(CONFIG_APRS_AUTO) || defined(CONFIG_RX_ALL)
static const rtxStatus_t *lastCnf;      // Of the UI, to go back to
#endif

#ifdef CONFIG_APRS_AUTO
#define BEACON_LOOK_MS 250              // Between two looks for a beacon due
static struct aprsAway    away;         // Beacons from other modes
static uint32_t           beaconLookAt; // Tick of the last look, ms
static bool               dualWas;      // The last one was of the dual watch
#endif

#ifdef CONFIG_SCRIPT
#define LED_BLINK_MS 125                // Half a period of the blinking
static volatile uint32_t  blinkUntil;   // Tick the blinking ends, 0: none
static volatile bool      stopTx;       // rtx_stopTx() called
static uint8_t            ledsWanted;   // LEDs the OpMode lit, a bit each
#endif

static OpMode     noMode;               // Empty opMode handler for opmode::NONE
// Pointer to currently active opMode handler, valid before rtx_init(): the
// voice recorder thread asks it about the squelch from boot
static OpMode  *currMode = &noMode;
static OpMode_FM  fmMode;               // FM mode handler
#ifdef CONFIG_M17
static OpMode_M17 m17Mode;              // M17 mode handler
#endif
#ifdef CONFIG_RTTY
static OpMode_RTTY rttyMode;            // RTTY mode handler
#endif
#ifdef CONFIG_POCSAG
static OpMode_POCSAG pocsagMode;        // POCSAG mode handler
#endif
#ifdef CONFIG_OOK
static OpMode_OOK ookMode;              // Fixed-code OOK remote handler
#endif
#ifdef CONFIG_CW
static OpMode_CW cwMode;                // Morse keyed-carrier handler
#endif
#ifdef CONFIG_SSTV
static OpMode_SSTV sstvMode;            // Martin M1 color-bar transmitter
#endif
#ifdef CONFIG_APRS
static OpMode_APRS aprsMode;            // APRS one-shot transmitter
#endif
#ifdef CONFIG_DMR
static OpMode_DMR dmrMode;              // DMR mode handler
static OpMode_DMR2 dmr2Mode;            // DMR with Codec2 mode handler
#endif
#ifdef CONFIG_YSF
static OpMode_YSF ysfMode;              // System Fusion mode handler
#endif
#ifdef CONFIG_NXDN
static OpMode_NXDN nxdnMode;            // NXDN mode handler
#endif
#ifdef CONFIG_DSTAR
static OpMode_DSTAR dstarMode;          // D-STAR mode handler
#endif
#ifdef CONFIG_P25
static OpMode_P25 p25Mode;              // P25 mode handler
#endif
#ifdef CONFIG_SONDE
static OpMode_Sonde sondeMode;          // Weather balloons, receive only
#endif
#ifdef CONFIG_RX_ALL
static OpMode_Detect detectMode;        // Finds the mode received
#endif
#ifdef CONFIG_BAND_SCOPE
static OpMode_Scope scopeMode;          // Band scope sweep, receive only
// Held while a sweep is copied out and while the scope frees its sweeps
static pthread_mutex_t scopeMutex = PTHREAD_MUTEX_INITIALIZER;
#endif


#ifdef CONFIG_DMR
/*
 * Take the RX group list by value while holding the configuration mutex: the
 * UI thread rewrites the list it points to at the next configuration.
 */
static void copyDmrRxGroup()
{
    size_t size = 0;

    if(rtxStatus.dmrRxGroup != NULL)
    {
        size = rtxStatus.dmrRxGroupSize;
        if(size > ARRAY_SIZE(dmrRxGroup))
            size = ARRAY_SIZE(dmrRxGroup);

        memcpy(dmrRxGroup, rtxStatus.dmrRxGroup, size * sizeof(uint32_t));
    }

    rtxStatus.dmrRxGroup     = dmrRxGroup;
    rtxStatus.dmrRxGroupSize = size;
}
#endif

void rtx_init(pthread_mutex_t *m)
{
    // Initialise mutex for configuration access
    cfgMutex = m;
    newCnf   = NULL;
#if defined(CONFIG_APRS_AUTO) || defined(CONFIG_RX_ALL)
    lastCnf  = NULL;
#endif
#ifdef CONFIG_APRS_AUTO
    away     = {};
    dualWas  = false;
#endif
    newSmsTx = SMS_TX_REQUEST_NONE;

    /*
     * Default initialisation for rtx status
     */
    rtxStatus.opMode        = OPMODE_NONE;
    rtxStatus.aprsAway      = 0;
    rtxStatus.bandwidth     = BW_25;
    rtxStatus.txDisable     = 0;
    rtxStatus.uiTxDisable   = 0;
    rtxStatus.sqlHyst       = 0;
#ifdef CONFIG_NOISE_SQUELCH
    rtxStatus.sqlMode       = SQL_MODE_RSSI;
    rtxStatus.noiseSql      = NOISE_SQL_LEVEL_DEFAULT;
#endif
    rtxStatus.opStatus      = OFF;
    rtxStatus.rxActivity    = 0;
    rtxStatus.rxFrequency   = 430000000;
    rtxStatus.txFrequency   = 430000000;
    rtxStatus.txPower       = 0.0f;
    rtxStatus.sqlLevel      = 1;
#ifdef CONFIG_RSSI_CAL
    rtxStatus.sqlDbm        = rssi_sqlFromLevel(1);
    rtxStatus.rssiOffsetVhf = 0;
    rtxStatus.rssiOffsetUhf = 0;
#endif
    rtxStatus.rxToneEn      = 0;
    rtxStatus.rxTone        = 0;
    rtxStatus.txToneEn      = 0;
    rtxStatus.txTone        = 0;
    rtxStatus.invertRxPhase = false;
    rtxStatus.lsfOk         = false;
    rtxStatus.M17_src[0]    = '\0';
    rtxStatus.M17_dst[0]    = '\0';
    rtxStatus.M17_link[0]   = '\0';
    rtxStatus.M17_refl[0]   = '\0';
    rtxStatus.M17_meta_text[0] = '\0';
#ifdef CONFIG_RTTY
    rtxStatus.rttyRxText[0] = '\0';
#endif
#ifdef CONFIG_POCSAG
    rtxStatus.pocsagRxText[0] = '\0';
#endif
#ifdef CONFIG_BAND_SCOPE
    rtxStatus.scopeSweep = NULL;
#endif
    currMode = &noMode;

    /*
     * Initialise low-level platform-specific driver
     */
    radio_init(&rtxStatus);
    radio_updateConfiguration();

    /*
     * Initial value for RSSI filter
     */
    rssi         = radio_getRssi();
    rssiOffset   = 0;
    reinitFilter = false;
    prevRxFrequency = rtxStatus.rxFrequency;
    txStart = 0;
#ifdef CONFIG_EVENT_LOG
    overlog_reset(&overLog, rtxStatus.smsRxGeneration);
#endif
}

void rtx_terminate()
{
    rtxStatus.opStatus = OFF;
    rtxStatus.opMode   = OPMODE_NONE;
    currMode->disable();
    radio_terminate();
}

void rtx_configure(const rtxStatus_t *cfg)
{
    /*
     * NOTE: an incoming configuration may overwrite a preceding one not yet
     * read by the radio task. This mechanism ensures that the radio driver
     * always gets the most recent configuration.
     */

    pthread_mutex_lock(cfgMutex);
    newCnf = cfg;
    pthread_mutex_unlock(cfgMutex);
}

void rtx_requestSmsTx(const uint8_t request)
{
    pthread_mutex_lock(cfgMutex);
    newSmsTx = request;
    pthread_mutex_unlock(cfgMutex);
}

rtxStatus_t rtx_getCurrentStatus()
{
    return rtxStatus;
}

bool rtx_isTransmitting()
{
    return rtxStatus.opStatus == TX;
}

freq_t rtx_getRxFrequency()
{
    return rtxStatus.rxFrequency;
}

freq_t rtx_getTxFrequency()
{
    return rtxStatus.txFrequency;
}

uint8_t rtx_getOpmode()
{
    return rtxStatus.opMode;
}

void rtx_getM17Status(struct rtxM17Status *status)
{
    #ifdef CONFIG_M17
    m17Mode.getStatus(status);
    #else
    memset(status, 0, sizeof(*status));
    #endif
}

#ifdef CONFIG_SCRIPT
/*
 * Leave the OpMode and enter it again: that ends its transmission. A
 * message being sent counts as sent, so that the UI goes back to its mode.
 */
static void restartMode()
{
    trace_event("tx stopped");
    currMode->disable();
    rtxStatus.opStatus = OFF;
    rtxStatus.smsTxRequest = SMS_TX_REQUEST_NONE;
    rtxStatus.smsTxGeneration++;
    currMode->enable();
    radio_updateConfiguration();
}

/*
 * Blink, or give the LEDs back to the OpMode.
 */
static void blinkUpdate(const uint32_t now)
{
    if(blinkUntil == 0)
        return;

    const bool over = (int32_t)(now - blinkUntil) >= 0;
    const bool lit = ((now / LED_BLINK_MS) & 1) != 0;
    static const led_t leds[] = { GREEN, RED };

    if(over)
        blinkUntil = 0;
    for(const led_t led : leds)
    {
        const bool on = over ? ((ledsWanted & (1 << led)) != 0) : lit;
        if(on && (rtxStatus.ledsOff == 0))
            platform_ledOn(led);
        else
            platform_ledOff(led);
    }
}

void rtx_ledBlink(const uint32_t ms)
{
    const uint32_t end = (uint32_t) getTick() + ms;

    blinkUntil = (end != 0) ? end : 1;
}

void rtx_stopTx()
{
    stopTx = true;
}
#endif

/*
 * A message no mode has begun with: the mode was left while it waited for the
 * channel. It must not be sent when that mode is used again, much later. The
 * longest wait is 10 s, and dual watch may be away for some time.
 */
static constexpr uint32_t REQUEST_WAIT_MS = 30000;
static uint32_t requestedAt; // Tick of the last request
static uint8_t requestSeen;  // That request, until it is begun with

static void dropOldRequest()
{
    // The modes make requests too: the mesh for its answers
    if(rtxStatus.smsTxRequest != requestSeen)
    {
        requestSeen = rtxStatus.smsTxRequest;
        requestedAt = (uint32_t) getTick();
    }

    if((rtxStatus.smsTxRequest == SMS_TX_REQUEST_NONE)
       || (((uint32_t) getTick() - requestedAt) < REQUEST_WAIT_MS))
        return;

    trace_event("message %u dropped", rtxStatus.smsTxRequest);
    rtxStatus.smsTxRequest = SMS_TX_REQUEST_NONE;
    requestSeen = SMS_TX_REQUEST_NONE;
    rtxStatus.smsTxGeneration++;
}

#ifdef CONFIG_RX_SAVE
#define RX_SLEEP_STEP_MS 10             // Of the rtx thread, meanwhile
static struct rxWatch rxWatch;          // Low power watch

/*
 * Modes whose signals are above the squelch and which need no receiver
 * between them.
 */
static bool canSleep()
{
    // Speech keys the transmitter: it is listened for in RX
    if((state.settings.voxLevel != 0)
       || (state.settings.usbSoundTx == USB_TX_AUTO))
        return false;

    #ifdef CONFIG_TONE_SEARCH
    uint16_t index;
    if((rtxStatus.opMode == OPMODE_FM)
       && (fmMode.toneSearchState(&index) != TONE_SEARCH_IDLE))
        return false;
    #endif

    switch(rtxStatus.opMode)
    {
        case OPMODE_FM:
        case OPMODE_M17:
        case OPMODE_DMR:
        case OPMODE_DMR2:
        case OPMODE_YSF:
        case OPMODE_NXDN:
        case OPMODE_DSTAR:
        case OPMODE_P25:
        case OPMODE_POCSAG:
        case OPMODE_APRS:
        case OPMODE_RTTY:
        case OPMODE_DETECT:
            return true;
        default:
            return false;
    }
}

/*
 * Let the receiver sleep on a quiet channel, or wake it up.
 *
 * @return true while the OpMode is not to run: the receiver is off, or its
 * RSSI is not valid yet.
 */
static bool receiverSleeps(const bool reconfigure)
{
    const uint32_t now = (uint32_t) getTick();
    const bool asleep = (rxWatch.state == RX_WATCH_ASLEEP);
    const bool ptt = platform_getPttStatus() || hostlink_ptt();
    const bool saving = (rtxStatus.rxSave != 0) && canSleep()
                     && (rtxStatus.opStatus == RX) && !reconfigure;
    // The RSSI is that of the last run: none since the receiver slept
    const bool heard = (rxWatch.state != RX_WATCH_ASLEEP)
                    && !rxWatch_settling(&rxWatch, now) && !rtx_channelQuiet();
    const bool busy = !saving || ptt || heard
                   || (rtxStatus.smsTxRequest != SMS_TX_REQUEST_NONE);

    const uint8_t next =
        rxWatch_update(&rxWatch, busy, rtxStatus.rxSaveMs, now);
    const bool sleeps = (next == RX_WATCH_ASLEEP);

    if(sleeps && !asleep)
        radio_disableRtx();
    if(!sleeps && asleep && (rtxStatus.opStatus == RX))
        radio_enableRx();

    if(!sleeps && !rxWatch_settling(&rxWatch, now))
        return false;

    reinitFilter = true;
    #ifdef CONFIG_SCRIPT
    blinkUpdate(now);
    #endif
    sleepFor(0, RX_SLEEP_STEP_MS);
    return true;
}
#endif

#ifdef CONFIG_APRS_AUTO
/*
 * Whether the radio is on the APRS frequency for a beacon and has to go back
 * now. The PTT comes first.
 */
static bool beaconOver()
{
    if(rtxStatus.aprsAway == 0)
        return false;

    struct aprsBeaconStatus beacon;
    aprsMode.beaconStatus(&beacon);
    const bool wanted = (beacon.hold == APRS_HOLD_NONE)
                     && (beacon.due != APRS_REASON_NONE)
                     && !rtx_ownTxDisabled(&rtxStatus, false);

    return aprsAway_isOver(&away, wanted, rtxStatus.opStatus == TX,
                           (uint32_t) getTick())
        || platform_getPttStatus() || hostlink_ptt();
}

/*
 * A configuration of the UI was taken. Another channel has to be quiet for
 * a while too, but for the two dual watch listens to in turn.
 */
static void beaconConfigured(const freq_t before)
{
    #ifdef CONFIG_DUAL_WATCH
    const bool dual = state.dualAway || dualWas;
    dualWas = state.dualAway;
    #else
    const bool dual = false;
    #endif

    if((away.state != APRS_AWAY_HOME)
       || ((rtxStatus.rxFrequency != before) && !dual))
        aprsAway_back(&away);
}

/*
 * Leave the channel for the APRS frequency if a beacon is due and the radio
 * is not used.
 *
 * @return true if the configuration was changed for it.
 */
static bool beaconLeaves()
{
    const uint32_t now = (uint32_t) getTick();
    // The APRS mode sends them on its own channel
    if((lastCnf == NULL) || (rtxStatus.aprsAway != 0)
       || (rtxStatus.opMode == OPMODE_APRS))
        return false;

    const bool quiet = (rtxStatus.opStatus == RX) && rtx_channelQuiet()
                    && (rtxStatus.smsTxRequest == SMS_TX_REQUEST_NONE)
                    && !platform_getPttStatus() && !hostlink_ptt();
    if(!aprsAway_mayLeave(&away, quiet, now)
       || ((now - beaconLookAt) < BEACON_LOOK_MS))
        return false;
    beaconLookAt = now;

    struct aprsBeaconStatus beacon;
    aprsMode.beaconStatus(&beacon);
    if((beacon.hold != APRS_HOLD_NONE) || (beacon.due == APRS_REASON_NONE)
       || (beaconChannel_hold(&rtxStatus) != APRS_HOLD_NONE))
        return false;

    trace_event("beacon away");
    aprsAway_leave(&away, now);
    beaconChannel_tune(&rtxStatus);
    return true;
}

void rtx_getBeaconStatus(struct aprsBeaconStatus *status)
{
    aprsMode.beaconStatus(status);
    if(status->hold != APRS_HOLD_NONE)
        return;

    status->hold = beaconChannel_hold(&rtxStatus);
    // Due and nothing in its way but the channel
    if((status->hold == APRS_HOLD_NONE) && (status->due != APRS_REASON_NONE))
        status->hold = APRS_HOLD_CHANNEL;
}

bool rtx_beaconAway()
{
    return rtxStatus.aprsAway != 0;
}
#endif

#ifdef CONFIG_RX_ALL
/*
 * Whether the mode to receive changes, setting rx_all. Outside the lock of the
 * configuration: it asks others that have locks of their own.
 */
static bool modeChanges()
{
    if((lastCnf == NULL) || (rtxStatus.aprsAway != 0))
        return false;

    struct allModesHeard heard;
    heard.request = (newSmsTx != SMS_TX_REQUEST_NONE)
                 && (newSmsTx != SMS_TX_REQUEST_CANCEL);
    heard.signal = (rtxStatus.rxActivity != 0) || currMode->rxSquelchOpen();
    heard.found = OPMODE_NONE;
    heard.nxdnRate = 0;
    if(currMode == &detectMode)
        heard.found = detectMode.takeFound(heard.nxdnRate);

    return allModes_step(&rtxStatus, &heard);
}

/*
 * Another mode than that of the channel, which a message is not for.
 */
static bool isElsewhere()
{
    return (rtxStatus.rxAllHome != 0)
        && (rtxStatus.opMode != rtxStatus.rxAllHome);
}
#endif

void rtx_goHome()
{
#ifdef CONFIG_RX_ALL
    if(!isElsewhere())
        return;

    allModes_goHome();
    for(size_t i = 0; (i < 20) && isElsewhere(); i++)
        sleepFor(0, 10);
#endif
}

void rtx_task()
{
    // Check if there is a pending new configuration and, in case, read it.
    bool reconfigure = false;
#ifdef CONFIG_APRS_AUTO
    const bool goBack = beaconOver();
    const bool wasAway = (rtxStatus.aprsAway != 0);
#endif
#ifdef CONFIG_RX_ALL
    const bool modeChange = modeChanges();
#endif
    if(pthread_mutex_trylock(cfgMutex) == 0)
    {
#ifdef CONFIG_APRS_AUTO
        // Back to the channel as the UI set it last. A message is not for the
        // frequency of the beacons
        if((newCnf == NULL) && wasAway
           && (goBack || (newSmsTx != SMS_TX_REQUEST_NONE)))
            newCnf = lastCnf;
#endif
#ifdef CONFIG_RX_ALL
        if((newCnf == NULL) && modeChange)
            newCnf = lastCnf;
#endif
        if(newCnf != NULL)
        {
            // Copy new configuration and override opStatus flags
            uint8_t tmp = rtxStatus.opStatus;
            const uint8_t pendingSmsRequest = rtxStatus.smsTxRequest;
            const uint32_t smsTxGeneration = rtxStatus.smsTxGeneration;
            const uint8_t smsDeliveryTag = rtxStatus.smsDeliveryTag;
            const uint8_t smsDelivery = rtxStatus.smsDelivery;
            const uint32_t smsGeneration = rtxStatus.smsRxGeneration;
            const uint32_t smsSource = rtxStatus.smsRxSource;
            const uint32_t smsDestination = rtxStatus.smsRxDestination;
            const uint8_t smsTransport = rtxStatus.smsRxTransport;
            // The CW mode sets the keying, not the configuration
            const bool cwCarrierKeying = rtxStatus.cwCarrierKeying;
#ifdef CONFIG_APRS_AUTO
            const freq_t frequencyWas = rtxStatus.rxFrequency;
#endif
#ifdef CONFIG_RX_ALL
            const uint8_t modeWas = rtxStatus.opMode;
#endif
#ifdef CONFIG_RTTY
            const uint8_t rttySmsSent = rtxStatus.rttySmsSent;
#endif
            char smsText[SMS_HISTORY_TEXT_SIZE];
            char smsSourceCall[10];
            char smsDestinationCall[10];
            memcpy(smsText, rtxStatus.smsRxText, sizeof(smsText));
            memcpy(smsSourceCall, rtxStatus.smsRxSourceCall,
                   sizeof(smsSourceCall));
            memcpy(smsDestinationCall, rtxStatus.smsRxDestinationCall,
                   sizeof(smsDestinationCall));
#ifdef CONFIG_BAND_SCOPE
            // Written by the scope OpMode only, never by a configuration
            const struct scopeSweep *scopeSweep = rtxStatus.scopeSweep;
#endif
            memcpy(&rtxStatus, newCnf, sizeof(rtxStatus_t));
#ifdef CONFIG_BAND_SCOPE
            rtxStatus.scopeSweep = scopeSweep;
#endif
            rtxStatus.opStatus = tmp;
            rtxStatus.smsTxRequest = pendingSmsRequest;
            rtxStatus.smsTxGeneration = smsTxGeneration;
            rtxStatus.smsDeliveryTag = smsDeliveryTag;
            rtxStatus.smsDelivery = smsDelivery;
            rtxStatus.smsRxGeneration = smsGeneration;
            rtxStatus.smsRxSource = smsSource;
            rtxStatus.smsRxDestination = smsDestination;
            rtxStatus.smsRxTransport = smsTransport;
            rtxStatus.cwCarrierKeying = cwCarrierKeying;
#ifdef CONFIG_RTTY
            rtxStatus.rttySmsSent = rttySmsSent;
#endif
            memcpy(rtxStatus.smsRxText, smsText, sizeof(smsText));
            memcpy(rtxStatus.smsRxSourceCall, smsSourceCall,
                   sizeof(smsSourceCall));
            memcpy(rtxStatus.smsRxDestinationCall, smsDestinationCall,
                   sizeof(smsDestinationCall));
#ifdef CONFIG_DMR
            copyDmrRxGroup();
#endif

            reconfigure = true;
#ifdef CONFIG_APRS_AUTO
            rtxStatus.aprsAway = 0;
            beaconConfigured(frequencyWas);
#endif
#if defined(CONFIG_APRS_AUTO) || defined(CONFIG_RX_ALL)
            lastCnf = newCnf;
#endif
#ifdef CONFIG_RX_ALL
            allModes_configure(&rtxStatus, modeWas);
#endif
            newCnf = NULL;
        }

        // After the configuration, which may change the mode to send it in
#ifdef CONFIG_RX_ALL
        const bool takesRequest = !isElsewhere();
#else
        const bool takesRequest = true;
#endif
        if(takesRequest && (newSmsTx != SMS_TX_REQUEST_NONE))
        {
            rtxStatus.smsTxRequest = (newSmsTx == SMS_TX_REQUEST_CANCEL) ?
                                         SMS_TX_REQUEST_NONE :
                                         newSmsTx;
            newSmsTx = SMS_TX_REQUEST_NONE;
            requestedAt = (uint32_t) getTick();
        }

        pthread_mutex_unlock(cfgMutex);
    }
    dropOldRequest();

#ifdef CONFIG_APRS_AUTO
    if(!reconfigure)
        reconfigure = beaconLeaves();
#endif

    if(reconfigure)
    {
        // A new frequency: start the RSSI filter again from its first
        // reading rather than from the level of the old one
        if(rtxStatus.rxFrequency != prevRxFrequency)
            reinitFilter = true;
        prevRxFrequency = rtxStatus.rxFrequency;

        // What the OpMode heard was on the old configuration
        rtxStatus.rxActivity = 0;

        // Blackout turned on: dark at once, not at the next LED change
        if (rtxStatus.ledsOff != 0) {
            platform_ledOff(GREEN);
            platform_ledOff(RED);
        }

        // Force TX and RX tone squelch to off for OpModes different from FM.
        if(rtxStatus.opMode != OPMODE_FM)
        {
            rtxStatus.txToneEn = 0;
            rtxStatus.rxToneEn = 0;
        }

        /*
         * Handle change of opMode:
         * - deactivate current opMode and switch operating status to "OFF";
         * - update pointer to current mode handler to the OpMode object for the
         *   selected mode;
         * - enable the new mode handler
         */
        if(currMode->getID() != rtxStatus.opMode)
        {
#ifdef CONFIG_USB_SOUND
            // The PC's recording stream ends before the radio changes
            usbSound_setMode(rtxStatus.opMode);
#endif
            // Forward opMode change also to radio driver
            trace_event("opmode %u", rtxStatus.opMode);
            radio_setOpmode(static_cast< enum opmode >(rtxStatus.opMode));

#ifdef CONFIG_BAND_SCOPE
            // The scope frees its sweeps when disabled: not while copied
            if(currMode == &scopeMode)
            {
                pthread_mutex_lock(&scopeMutex);
                rtxStatus.scopeSweep = NULL;
                currMode->disable();
                pthread_mutex_unlock(&scopeMutex);
            }
            else
            {
                currMode->disable();
            }
#else
            currMode->disable();
#endif
            rtxStatus.opStatus = OFF;
#ifdef CONFIG_VOICE_RECORDER
            // Before the new mode takes its vocoder
            recorder_modeChange(rtxStatus.opMode);
#endif

            switch(rtxStatus.opMode)
            {
                case OPMODE_NONE: currMode = &noMode;  break;
                case OPMODE_FM:   currMode = &fmMode;  break;
                #ifdef CONFIG_M17
                case OPMODE_M17:  currMode = &m17Mode; break;
                #endif
                #ifdef CONFIG_RTTY
                case OPMODE_RTTY: currMode = &rttyMode; break;
                #endif
                #ifdef CONFIG_POCSAG
                case OPMODE_POCSAG: currMode = &pocsagMode; break;
                #endif
                #ifdef CONFIG_OOK
                case OPMODE_OOK: currMode = &ookMode; break;
                #endif
                #ifdef CONFIG_CW
                case OPMODE_CW: currMode = &cwMode; break;
                #endif
                #ifdef CONFIG_SSTV
                case OPMODE_SSTV: currMode = &sstvMode; break;
                #endif
                #ifdef CONFIG_APRS
                case OPMODE_APRS: currMode = &aprsMode; break;
                #endif
                #ifdef CONFIG_DMR
                case OPMODE_DMR:  currMode = &dmrMode; break;
                case OPMODE_DMR2: currMode = &dmr2Mode; break;
                #endif
                #ifdef CONFIG_YSF
                case OPMODE_YSF:  currMode = &ysfMode; break;
                #endif
                #ifdef CONFIG_NXDN
                case OPMODE_NXDN: currMode = &nxdnMode; break;
                #endif
                #ifdef CONFIG_DSTAR
                case OPMODE_DSTAR: currMode = &dstarMode; break;
                #endif
                #ifdef CONFIG_P25
                case OPMODE_P25: currMode = &p25Mode; break;
                #endif
                #ifdef CONFIG_SONDE
                case OPMODE_SONDE: currMode = &sondeMode; break;
                #endif
                #ifdef CONFIG_RX_ALL
                case OPMODE_DETECT: currMode = &detectMode; break;
                #endif
                #ifdef CONFIG_BAND_SCOPE
                case OPMODE_SCOPE: currMode = &scopeMode; break;
                #endif
                default:   currMode = &noMode;
            }

            currMode->enable();
        }
#ifdef CONFIG_APRS_AUTO
        // The channel of the user is an APRS one: what was sent on the other
        // frequency ends too
        else if(wasAway)
        {
            currMode->disable();
            rtxStatus.opStatus = OFF;
            currMode->enable();
        }
#endif

        // Tell radio driver that there was a change in its configuration.
        radio_updateConfiguration();

#ifdef CONFIG_RSSI_CAL
        rssiOffset = rssi_bandOffset(rtxStatus.rxFrequency,
                                     rtxStatus.rssiOffsetVhf,
                                     rtxStatus.rssiOffsetUhf);
#endif
    }

#ifdef CONFIG_RX_SAVE
    if(receiverSleeps(reconfigure))
        return;
#endif

    /*
     * RSSI update block, run only when radio is in RX mode.
     *
     * RSSI value is passed through a filter with a time constant of 60ms
     * (cut-off frequency of 15Hz) at an update rate of 33.3Hz.
     *
     * The low pass filter skips an update step if a new configuration has
     * just been applied. This is a workaround for the AT1846S returning a
     * full-scale RSSI value immediately after one of its parameters changed,
     * thus causing the squelch to open briefly.
     *
     * Also, the RSSI filter is re-initialised every time radio stage is
     * switched back from TX/OFF to RX. This provides a workaround for some
     * radios reporting a full-scale RSSI value when transmitting.
     */
    if(rtxStatus.opStatus == RX)
    {

        if(!reconfigure)
        {
            if(!reinitFilter)
            {
                /*
                 * Filter RSSI value using 15.16 fixed point math. Equivalent
                 * floating point code is: rssi = 0.74*radio_getRssi() + 0.26*rssi
                 */
                int32_t filt_rssi = radio_getRssi() * 0xBD70    // 0.74 * radio_getRssi
                                  + rssi            * 0x428F;   // 0.26 * rssi
                rssi = (filt_rssi + 32768) >> 16;               // Round to nearest
            }
            else
            {
                rssi = radio_getRssi();
                reinitFilter = false;
            }
        }
    }
    else
    {
        // Reinit required if current operating status is TX or OFF
        reinitFilter = true;
    }

#ifdef CONFIG_VOICE_RECORDER
    /*
     * A PTT press takes the vocoders back from the recorder (playback, the
     * encoder of a memo) before the OpMode starts its own. A recording
     * sent is the OpMode's own TX.
     */
    const bool ptt = platform_getPttStatus() || hostlink_ptt();
    if(ptt && !pttWas)
        recorder_releaseVocoders();
    pttWas = ptt;
#endif

    /*
     * Forward the periodic update step to the currently active opMode handler.
     * Call is placed after RSSI update to allow handler's code have a fresh
     * version of the RSSI level.
     */
    currMode->update(&rtxStatus, reconfigure);

#ifdef CONFIG_SCRIPT
    if(stopTx)
    {
        stopTx = false;
        if(rtxStatus.opStatus == TX)
            restartMode();
    }
    blinkUpdate((uint32_t) getTick());
#endif

    if(rtxStatus.opStatus != RX)
        rtxStatus.rxActivity = 0;

    const long long now = getTick();
    if(rtxStatus.opStatus != TX)
        txStart = 0;
    else if(txStart == 0)
    {
        // 0 means no TX. Never later than now: the time on air would be
        // negative, and the TX timer over at once
        txStart = (uint32_t) now;
        if(txStart == 0)
            txStart = UINT32_MAX;
    }

#ifdef CONFIG_EVENT_LOG
    struct eventRecord over;
    if(overlog_update(&overLog, &rtxStatus, rtx_getRssi(), now, &state.time,
                      &over))
    {
        if(converter_active(&state.settings))
            over.frequency |= EVENTLOG_CONVERTER;
        eventlog_append(&over);
    }
#endif
}

uint32_t rtx_txTimeMs()
{
    const uint32_t start = txStart;

    return (start == 0) ? 0 : ((uint32_t) getTick() - start);
}

uint32_t rtx_txPower()
{
    return rtxStatus.txPower;
}

#ifdef CONFIG_TONE_SEARCH
void rtx_toneSearch(const bool run)
{
    fmMode.requestToneSearch(run);
}

uint8_t rtx_toneSearchState(uint16_t *index)
{
    return fmMode.toneSearchState(index);
}
#endif

rssi_t rtx_getRssi()
{
    return rssi + rssiOffset;
}

rssi_t rtx_getRawRssi()
{
    return rssi;
}

rssi_t rtx_squelchDbm(const rtxStatus_t *status)
{
#ifdef CONFIG_RSSI_CAL
    return status->sqlDbm;
#else
    return rssi_sqlFromLevel(status->sqlLevel);
#endif
}

bool rtx_squelchUpdate(const rtxStatus_t *status, const bool open)
{
    const bool rssiOpen = rssi_sqlUpdate(open, rtx_getRssi(),
                                         rtx_squelchDbm(status),
                                         status->sqlHyst + 1);
#ifdef CONFIG_NOISE_SQUELCH
    if(status->sqlMode == SQL_MODE_RSSI)
        return rssiOpen;

    const uint8_t threshold = noiseSql_threshold(status->noiseSql);
    const bool noiseOpen    = noiseSql_update(open, radio_getNoise(),
                                              threshold);

    return (status->sqlMode == SQL_MODE_NOISE) ? noiseOpen
                                               : (rssiOpen && noiseOpen);
#else
    return rssiOpen;
#endif
}

bool rtx_rxSquelchOpen()
{
    return currMode->rxSquelchOpen();
}

bool rtx_rxActivity()
{
    return rtxStatus.rxActivity;
}

bool rtx_channelQuiet()
{
    #ifdef CONFIG_RSSI_CAL
    if (rtx_getRssi() >= state.settings.sqlDbm)
        return false;
    #endif

    return !rtx_isTransmitting() && !rtx_rxActivity() && !rtx_rxSquelchOpen();
}

void rtx_ledOn(const led_t led)
{
#ifdef CONFIG_SCRIPT
    ledsWanted |= 1 << led;
    if (blinkUntil != 0)
        return;
#endif
    if (rtxStatus.ledsOff == 0)
        platform_ledOn(led);
}

void rtx_ledOff(const led_t led)
{
#ifdef CONFIG_SCRIPT
    ledsWanted &= ~(1 << led);
    if (blinkUntil != 0)
        return;
#endif
    platform_ledOff(led);
}

bool rtx_isDmrMode(const uint8_t mode)
{
    return (mode == OPMODE_DMR) || (mode == OPMODE_DMR2);
}

bool rtx_carriesIp(const uint8_t mode)
{
    #ifdef CONFIG_M17_IP
    if (mode == OPMODE_M17)
        return true;
    #endif

    return rtx_isDmrMode(mode);
}

#ifdef CONFIG_BAND_SCOPE
int rtx_getScopeSweep(struct scopeSweep *sweep)
{
    int ret = -ENOENT;

    pthread_mutex_lock(&scopeMutex);
    if(rtxStatus.scopeSweep != NULL)
    {
        memcpy(sweep, rtxStatus.scopeSweep, sizeof(struct scopeSweep));
        ret = 0;
    }
    pthread_mutex_unlock(&scopeMutex);

    return ret;
}
#endif
