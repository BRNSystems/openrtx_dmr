/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_FM.hpp"
#include "rtx/rtx.h"
#include "core/state.h"
#include <cstring>
#ifdef CONFIG_HOSTLINK
#include "core/hostlink.h"
#endif
#ifdef CONFIG_TONE_SEARCH
#include "core/cps.h"
#include "core/dcs.h"
#endif
#ifdef CONFIG_FM_TX_MCU
#include "core/audio_loop.h"
#include "core/audio_rate.h"
#endif
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#endif
#ifdef CONFIG_ROGER_BEEP
#include "core/roger_beep.h"
#endif
#ifdef CONFIG_SELCALL
#include "core/fm_rxid.h"
#include "core/code_squelch.h"
#include "core/selcall.h"
#if !defined(CONFIG_ROGER_BEEP)
#error "CONFIG_SELCALL sends through the CONFIG_ROGER_BEEP radio calls"
#endif
#endif

// The received audio goes to decoders or to the spectrum
#if defined(CONFIG_SELCALL) || defined(CONFIG_AUDIO_SPECTRUM)
#define FM_LISTEN
#include "core/fm_rxid.h"
#include "core/selcall.h"
#include "protocols/data/same.h"
#endif

/** Period of the FM update loop, ms. */
#define FM_UPDATE_MS 30

/** Carrier before a 5-tone ID at PTT press, for the receiver to settle, ms. */
#define SELCALL_LEAD_MS 200

// A WAV recording sent in FM, through the MCU
#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_VOICE_RECORDER)
#define FM_SEND
#endif

// The own MDC1200 ID sent in FM, through the MCU
#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_SELCALL)
#define FM_DATA_ID
#include "core/mdc_tx.h"
#endif

#ifdef CONFIG_MIC_COMP
#include "core/mic_comp.h"
#endif

// DTMF digits typed while transmitting, through the MCU
#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_DTMF_KEYS)
#define FM_DTMF
#include "core/dtmf_keys.h"
#endif

// The PC's audio from the USB sound card sent in FM, through the MCU
#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_USB_SOUND)
#define FM_USB_TX
#include "core/usb_sound.h"
#endif

// Speech keys the transmitter: heard through the MCU on the air too
#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_MIC_VOX)
#define FM_MIC_VOX
#include "core/fm_rxid.h"
#include "core/mic_vox.h"
#include "core/voicePrompts.h"
#endif

// The PC's audio from the host link, while its PTT is held
#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_HOSTLINK)
#define FM_HOST_TX
#endif

#if defined(FM_USB_TX) || defined(FM_MIC_VOX)
#define FM_VOX
#endif

// Received voice through the MCU for the equalizer and the notch
#ifdef CONFIG_FM_RX_FILTER
#include "core/fm_rx_filter.h"
#include "core/rx_filter.h"
#endif

#if defined(PLATFORM_TTWRPLUS)
#include "drivers/baseband/AT1846S.h"
#endif

/**
 * \internal
 * On MD-UV3x0 radios the volume knob does not regulate the amplitude of the
 * analog signal towards the audio amplifier but it rather serves to provide a
 * digital value to be fed into the HR_C6000 lineout DAC gain. We thus have to
 * provide the helper function below to keep the real volume level consistent
 * with the knob position.
 */
#if defined(PLATFORM_TTWRPLUS)
void _setVolume()
{
    static uint8_t oldVolume = 0xFF;
    uint8_t volume = platform_getVolumeLevel();

    if(volume == oldVolume)
        return;

    // AT1846S volume control is 4 bit
    AT1846S::instance().setRxAudioGain(volume / 16, volume / 16);
    oldVolume = volume;
}
#endif

OpMode_FM::OpMode_FM() : rfSqlOpen(false), sqlOpen(false), enterRx(true)
{
#ifdef CONFIG_TONE_TAIL
    tailEnd = 0;
    inTail  = false;
#endif
#ifdef CONFIG_ROGER_BEEP
    beepEnd  = 0;
    beepStep = 0;
    beepSeq  = TONE_SEQ_ROGER;
    inBeep   = false;
#endif
    rxAudioPath = -1;
    txAudioPath = -1;
#ifdef CONFIG_FM_RX_FILTER
    rxFiltered   = false;
    filterWanted = false;
#endif
    pttLatch_reset(&latch);
    pttKeyed = false;
#ifdef CONFIG_TONE_SEARCH
    toneSearch_stop(&search);
    search.index = 0;
    searchReq  = 0;
    searchSeen = 0;
#endif
#ifdef CONFIG_FM_TX_MCU
    micPath   = -1;
    mcuTx     = false;
    sendTx    = false;
    fmTxMcu   = 0;
#endif
#ifdef FM_DTMF
    inDtmf    = false;
    micTxMcu  = 0;
#endif
#ifdef FM_DATA_ID
    idOver    = false;
    inBurst   = false;
    burstRelease = false;
#endif
#ifdef FM_USB_TX
    usbTx     = false;
#endif
#ifdef FM_VOX
    voxTx     = false;
    voxHold   = false;
#endif
#ifdef CONFIG_FM_ADMIT
    txRefused = false;
#endif
#ifdef FM_MIC_VOX
    micTx     = false;
#endif
}

OpMode_FM::~OpMode_FM()
{
}

void OpMode_FM::enable()
{
    // When starting, close squelch and prepare for entering in RX mode.
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = true;
#ifdef CONFIG_SELCALL
    codeSql   = {};
#endif
#ifdef CONFIG_TONE_TAIL
    inTail    = false;
#endif
#ifdef CONFIG_ROGER_BEEP
    inBeep    = false;
#endif
    pttLatch_reset(&latch);
    pttKeyed  = false;
}

void OpMode_FM::disable()
{
    // Clean shutdown.
#ifdef FM_MIC_VOX
    micVox_listen(false, 0);
    micVox_reset();
    micTx = false;
#endif
    rtx_ledOff(GREEN);
    rtx_ledOff(RED);
    closeRxAudio();
#ifdef FM_LISTEN
    fmRxId_stop();
#endif
#ifdef CONFIG_FM_TX_MCU
    // The rtx status passed to update() is not at hand here: restored at
    // the next configuration
    if (mcuTx) {
        audioLoop_stop(AUDIO_LOOP_FM_TX);
#ifdef CONFIG_VOICE_RECORDER
        recorder_fmTxEnd();
#endif
        audioPath_release(micPath);
        mcuTx = false;
    }
    sendTx = false;
#endif
#ifdef FM_DATA_ID
    mdcTx_stop();
    inBurst = false;
    idOver = false;
#endif
    audioPath_release(txAudioPath);
#ifdef CONFIG_TONE_SEARCH
    endSearch();
#endif
    radio_disableRtx();
    pttLatch_reset(&latch);
    pttKeyed  = false;
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = false;
#ifdef CONFIG_TONE_TAIL
    inTail    = false;
#endif
#ifdef CONFIG_ROGER_BEEP
    inBeep    = false;
#endif
}

#ifdef CONFIG_SELCALL
/*
 * Hand a weather alert to the UI as a received message.
 */
static void takeAlert(rtxStatus_t *const status)
{
    if(fmRxId_takeAlert(state.settings.samePlaces, status->smsRxText, sizeof(status->smsRxText),
                        status->smsRxSourceCall,
                        sizeof(status->smsRxSourceCall)) == false)
        return;

    status->smsRxSource = 0;
    status->smsRxDestination = 0;
    status->smsRxDestinationCall[0] = '\0';
    status->smsRxTransport = SMS_TRANSPORT_WEATHER;
    status->smsRxGeneration++;
}

/*
 * Hand a call of a ship to the UI as a received message, and as a station
 * with a position.
 */
static void takeShip(rtxStatus_t *const status)
{
    struct dscCall call;
    if(fmRxId_takeCall(&call) == false)
        return;

    dsc_describe(&call, status->smsRxText, sizeof(status->smsRxText));
    status->smsRxSource = 0;
    status->smsRxDestination = 0;
    memcpy(status->smsRxSourceCall, call.self, sizeof(status->smsRxSourceCall));
    memcpy(status->smsRxDestinationCall, call.address,
           sizeof(status->smsRxDestinationCall));
    status->smsRxTransport = SMS_TRANSPORT_DSC;
    status->smsRxGeneration++;

#ifdef CONFIG_APRS
    if(call.hasPosition == false)
        return;

    // The position is that of the one in distress
    const char *ship = (call.distress[0] != '\0') ? call.distress : call.self;
    struct aprs_station *heard = &status->aprsHeard;
    memset(heard, 0, sizeof(*heard));
    memcpy(heard->callsign, ship, sizeof(heard->callsign));
    strncpy(heard->comment, dsc_isDistress(&call) ? "DSC distress" : "DSC",
            sizeof(heard->comment) - 1);
    heard->hasPosition = true;
    heard->latitude = call.latitude;
    heard->longitude = call.longitude;
    status->aprsHeardGeneration++;
#endif
}
#endif

#ifdef CONFIG_SELCALL
bool OpMode_FM::updateCodeSquelch()
{
    const uint8_t mode = state.settings.codeSql;
    const uint32_t now = (uint32_t) getTick();
    char heard[FM_RXID_BYTES];
    bool tones;

    if(fmRxId_takeCode(heard, &tones)
       && codeSquelch_matches(mode, tones, heard,
                              tones ? state.settings.selcallId
                                    : state.settings.dtmfCode))
    {
        // Another code of a station already heard is no new call
        if(!codeSql.open && state.settings.codeSqlBeep)
            codeSquelch_postCall();
        codeSquelch_open(&codeSql, now);
    }

    return codeSquelch_update(&codeSql, mode, state.settings.codeSqlHold,
                              rfSqlOpen, now);
}
#endif

void OpMode_FM::update(rtxStatus_t *const status, const bool newCfg)
{
    #if defined(PLATFORM_TTWRPLUS)
    // Set output volume by changing the HR_C6000 DAC gain
    _setVolume();
    #endif

    // The PTT, or the PC's, through the toggle latch; TX disabled drops a
    // latched TX
#ifdef CONFIG_HOSTLINK
    const bool pttIn = platform_getPttStatus() || hostlink_ptt();
#else
    const bool pttIn = platform_getPttStatus();
#endif
    pttKeyed = pttLatch_update(&latch, pttIn,
                               state.settings.pttToggle != 0,
                               (uint32_t) getTick());
    if(rtx_txDisabled(status) && (latch.latched != 0))
    {
        pttLatch_cancel(&latch);
        pttKeyed = false;
    }
#ifdef FM_VOX
    voxTx = voxKeyed(status);
    pttKeyed = pttKeyed || voxTx;
#endif

    // RX logic
    if(status->opStatus == RX)
    {
        // RF squelch mechanism, with the hysteresis setting
        rfSqlOpen = rtx_squelchUpdate(status, rfSqlOpen);

#ifdef CONFIG_TONE_SEARCH
        // While searching the detector probes, the RF squelch alone opens
        updateSearch(status);
        const bool searching = (search.state != TONE_SEARCH_IDLE);
#else
        const bool searching = false;
#endif

#ifdef CONFIG_SELCALL
        const bool called = updateCodeSquelch() || searching;
#else
        const bool called = true;
#endif

        // Local flags for current RF and tone squelch status
        bool rfSql   = called && (((status->rxToneEn == 0) || searching)
                                  && (rfSqlOpen == true));
        bool toneSql = called && ((status->rxToneEn == 1)
                                  && (searching == false)
                                  && radio_checkRxDigitalSquelch());
        status->rxActivity = rfSql || toneSql;

        // Audio control
        if((sqlOpen == false) && (rfSql || toneSql))
        {
            sqlOpen = openRxAudio();
        }

        if((sqlOpen == true) && (rfSql == false) && (toneSql == false))
        {
            closeRxAudio();
            sqlOpen = false;
        }
#ifdef CONFIG_FM_RX_FILTER
        followRxFilter();
#endif

#ifdef CONFIG_SELCALL
        const uint8_t codeMode = state.settings.codeSql;
        const bool tones = status->selcallRx || (codeMode == CODE_SQL_SELCALL);
        const bool dtmf = state.settings.dtmfRx || (codeMode == CODE_SQL_DTMF);
        fmRxId_update(tones ? status->selcallStd : SELCALL_OFF,
                      status->fmDataId, state.settings.sameRx,
                      state.settings.marineRx, dtmf, rfSqlOpen,
                      (uint32_t) getTick());
        fmRxId_get(status->fmRxId);
        takeAlert(status);
        takeShip(status);
#elif defined(CONFIG_AUDIO_SPECTRUM)
        fmRxId_update(SELCALL_OFF, FM_DATA_ID_OFF, SAME_RX_OFF, MARINE_RX_OFF,
                      false, rfSqlOpen, (uint32_t) getTick());
#endif
    }
    else if((status->opStatus == OFF) && enterRx)
    {
        radio_disableRtx();

        radio_enableRx();
        status->opStatus = RX;
        enterRx = false;
    }

#ifdef FM_MIC_VOX
    updateMicVox(status);
#endif

#ifdef CONFIG_FM_ADMIT
    checkAdmit(status);
#endif

    // TX logic: the PTT, or a recording sent (the PTT wins and ends it)
    const bool ptt = pttKeyed;
#ifdef FM_SEND
    const bool send = !ptt && recorder_sending();
#else
    const bool send = false;
#endif
    if((ptt || send) && (status->opStatus != TX)
       && (rtx_txDisabledForFileSend(status, send) == false))
    {
        closeRxAudio();
#ifdef FM_LISTEN
        fmRxId_stop();
#endif
#ifdef CONFIG_SELCALL
        // The answer is heard
        if(ptt && (state.settings.codeSql != CODE_SQL_OFF))
            codeSquelch_open(&codeSql, (uint32_t) getTick());
#endif
#ifdef CONFIG_TONE_SEARCH
        endSearch();
#endif
        radio_disableRtx();

#ifdef CONFIG_FM_TX_MCU
        fmTxMcu = status->fmTxMcu;
#ifdef CONFIG_MIC_COMP
        // The compressor hears the voice through the MCU only
        if(state.settings.micComp != MIC_COMP_OFF)
            status->fmTxMcu = 1;
#endif
#endif
#ifdef FM_MIC_VOX
        // The end of the speech is heard through the MCU only
        micTx = voxTx && ptt && micVoxHeard();
        if(micTx)
            status->fmTxMcu = 1;
#endif
#ifdef FM_DATA_ID
        // Not when the VOX keys: nobody pressed a PTT
        idOver = ptt && (status->mdcTx != MDC_TX_OFF);
#ifdef FM_VOX
        idOver = idOver && !voxTx;
#endif
        if(idOver)
            status->fmTxMcu = 1;
        const bool burst = idOver && mdcTx_sendsAt(status->mdcTx, false)
                           && startBurst(status, false);
#else
        const bool burst = false;
#endif
        if(burst || startTxAudio(status, send))
        {
            radio_enableTx();
            status->opStatus = TX;
#ifdef FM_DATA_ID
            // Without the MCU between, the radio has the microphone input
            idOver = idOver && (status->fmTxMcu != 0);
#endif
#ifdef CONFIG_SELCALL
            // The own ID first, at a PTT press; after the MDC1200 one
            if(ptt && !burst && selcall_sendsAt(status->selcallWhen, false))
                startSeq(status, TONE_SEQ_ID_PRESS);
#endif
        }
        else
        {
            stopTx(status);
        }
    }

    checkTxEnd(status);
#ifdef FM_DTMF
    updateDtmf(status, newCfg);
#endif

    // After the PTT: the roger beep, then the tone tail, then unkey
#ifdef FM_DATA_ID
    if(inBurst)
        updateBurst(status);
    else
#endif
#ifdef CONFIG_ROGER_BEEP
    if(inBeep)
        updateSeq(status, newCfg);
    else
#endif
#ifdef CONFIG_TONE_TAIL
    if(inTail)
        updateTail(status, newCfg);
    else
#endif
    if(!txKeyed() && (status->opStatus == TX))
        releaseTx(status);
#if !defined(CONFIG_TONE_TAIL) && !defined(CONFIG_ROGER_BEEP)
    (void) newCfg;
#endif

    // Led control logic
    switch(status->opStatus)
    {
        case RX:
            // The detector flags of a tone type not armed mean nothing
            if((status->rxToneEn == 1) && radio_checkRxDigitalSquelch())
            {
                rtx_ledOn(GREEN);  // Red + green LEDs ("orange"): tone squelch open
                rtx_ledOn(RED);
            }
            // With a tone squelch only what it lets through, or a tone search
            else if(rfSqlOpen
                    && ((status->rxToneEn == 0) || status->rxActivity))
            {
                rtx_ledOn(GREEN);  // Green LED only: RF squelch open
                rtx_ledOff(RED);
            }
            else
            {
                rtx_ledOff(GREEN);
                rtx_ledOff(RED);
            }

            break;

        case TX:
            rtx_ledOff(GREEN);
            rtx_ledOn(RED);
            break;

        default:
            rtx_ledOff(GREEN);
            rtx_ledOff(RED);
            break;
    }

    // Sleep thread for 30ms for 33Hz update rate; a tone sequence changes
    // note on time instead
    long long sleepMs = FM_UPDATE_MS;
#ifdef CONFIG_ROGER_BEEP
    if(inBeep)
    {
        const long long left = beepEnd - getTick();
        if(left < sleepMs)
            sleepMs = (left > 0) ? left : 1;
    }
#endif
    sleepFor(0u, (unsigned int) sleepMs);
}

bool OpMode_FM::rxSquelchOpen()
{
    return sqlOpen;
}

bool OpMode_FM::openRxAudio()
{
#ifdef CONFIG_FM_RX_FILTER
    rxFiltered = fmRxFilter_start();
    if(rxFiltered)
        return true;
#endif
    rxAudioPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);
    return rxAudioPath > 0;
}

void OpMode_FM::closeRxAudio()
{
#ifdef CONFIG_FM_RX_FILTER
    if(rxFiltered)
        fmRxFilter_stop();
    rxFiltered = false;
#endif
    audioPath_release(rxAudioPath);
    rxAudioPath = -1;
}

#ifdef CONFIG_FM_RX_FILTER
void OpMode_FM::followRxFilter()
{
    const bool wanted = rxFilter_wanted(&state.settings);
    const bool switchedOn = wanted && !filterWanted;

    filterWanted = wanted;
    if(sqlOpen == false)
        return;

    if(rxFiltered && !fmRxFilter_running())
    {
        // Until the squelch opens again: it would end again at once
        closeRxAudio();
        rxAudioPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);
        sqlOpen = rxAudioPath > 0;
    }
    else if(!rxFiltered && switchedOn)
    {
        closeRxAudio();
        sqlOpen = openRxAudio();
    }
}
#endif

bool OpMode_FM::txKeyed()
{
#ifdef FM_SEND
    if (sendTx)
        return audioLoop_running(AUDIO_LOOP_FM_TX);
#endif
#ifdef FM_DTMF
    // Digits typed before the PTT was released still go out
    if (inDtmf && dtmfKeys_sending())
        return true;
#endif
    return pttKeyed;
}

#ifdef FM_MIC_VOX
/*
 * A block of an over speech keyed: for the recorder, and for the end of the
 * speech.
 */
static void micTxBlock(const int16_t *samples, size_t count)
{
#ifdef CONFIG_VOICE_RECORDER
    recorder_fmTxBlock(samples, count);
#endif
    micVox_samples(samples, count);
}
#endif

bool OpMode_FM::startTxAudio(rtxStatus_t *const status, const bool send)
{
#ifdef FM_SEND
    if (send) {
        txAudioPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
        if ((txAudioPath < 0)
            || (audioLoop_startSource(AUDIO_LOOP_FM_TX, txAudioPath,
                                      AUDIO_RATE_HZ_8K, recorder_fmTxSamples)
                != 0)) {
            audioPath_release(txAudioPath);
            txAudioPath = -1;
            return false;
        }

        // The radio takes the line input for this over
        status->fmTxMcu = 1;
        mcuTx = true;
        sendTx = true;
        return true;
    }
#else
    (void) send;
#endif
#ifdef FM_USB_TX
    if (startUsbTx(status))
        return true;
#endif
#ifdef FM_HOST_TX
    if (hostlink_ptt() && !platform_getPttStatus())
        return startHostTx(status);
#endif
#ifdef CONFIG_FM_TX_MCU
    if (status->fmTxMcu) {
#ifdef CONFIG_VOICE_RECORDER
        audioLoopTap tap = recorder_fmTxBlock;
#else
        audioLoopTap tap = NULL;
#endif
#ifdef FM_MIC_VOX
        if(micTx)
            tap = micTxBlock;
#endif
        micPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
        txAudioPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
        if ((micPath >= 0) && (txAudioPath >= 0)
            && (audioLoop_start(AUDIO_LOOP_FM_TX, micPath, txAudioPath,
                                AUDIO_RATE_HZ_8K, tap)
                == 0)) {
            mcuTx = true;
            return true;
        }

        audioPath_release(micPath);
        audioPath_release(txAudioPath);
        micPath = -1;
        // The radio takes the microphone input for this over
        status->fmTxMcu = 0;
    }
#else
    (void) status;
#endif
    txAudioPath = audioPath_request(SOURCE_MIC, SINK_RTX, PRIO_TX);
    return true;
}

#ifdef FM_HOST_TX
static bool hostTxSamples(int16_t *samples, size_t count)
{
    static_assert(AUDIO_LOOP_SAMPLES == HOSTLINK_AUDIO_SAMPLES,
                  "A block of the loop is a frame of the PC");

    if (hostlink_takeAudio(samples) == false)
        memset(samples, 0x00, count * sizeof(int16_t));

    return true;
}

bool OpMode_FM::startHostTx(rtxStatus_t *const status)
{
    // Also when this fails: the radio must not take the microphone input
    status->fmTxMcu = 1;

    txAudioPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if ((txAudioPath < 0)
        || (audioLoop_startSource(AUDIO_LOOP_FM_TX, txAudioPath,
                                  AUDIO_RATE_HZ_8K, hostTxSamples)
            != 0)) {
        audioPath_release(txAudioPath);
        txAudioPath = -1;
        return false;
    }

    mcuTx = true;
    return true;
}
#endif

#ifdef FM_USB_TX
bool OpMode_FM::startUsbTx(rtxStatus_t *const status)
{
    if ((state.settings.usbSoundTx == 0) || !usbSound_takeLoop())
        return false;

    txAudioPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if ((txAudioPath < 0)
        || (audioLoop_startSource(AUDIO_LOOP_FM_TX, txAudioPath,
                                  AUDIO_RATE_HZ_8K, usbSound_txSamples)
            != 0)) {
        audioPath_release(txAudioPath);
        txAudioPath = -1;
        usbSound_giveLoop();
        return false;
    }

    // The radio takes the line input for this over
    status->fmTxMcu = 1;
    mcuTx = true;
    usbTx = true;
    return true;
}
#endif

#ifdef FM_VOX
bool OpMode_FM::voxKeyed(const rtxStatus_t *const status)
{
    bool loud = false;

#ifdef FM_USB_TX
    loud = (state.settings.usbSoundTx == USB_TX_AUTO)
        && usbSound_voxActive(state.settings.usbVoxHang
                              * USB_SOUND_VOX_HANG_UNIT);
#endif
#ifdef FM_MIC_VOX
    // It starts an over from quiet RX, or keeps its own going
    loud = loud || (((status->opStatus == RX) || micTx) && micVoxHeard());
#endif

    if(!loud)
        voxHold = false;

    return loud && !voxHold && (rtx_voxDisabled(status) == false);
}
#endif

#ifdef FM_MIC_VOX
bool OpMode_FM::micVoxHeard() const
{
    static const uint16_t hangMs[VOX_HANG_NUM] = { 500, 1000, 2000, 3000 };

    return (state.settings.voxLevel != 0)
        && micVox_active(hangMs[state.settings.voxHang]);
}

void OpMode_FM::updateMicVox(const rtxStatus_t *const status)
{
    if(status->opStatus == TX)
        return;

    // Never its own speaker: received audio, prompts and beeps
    const bool quiet = !rfSqlOpen && !sqlOpen && !vp_isPlaying()
                    && !vp_isBeeping();
    const bool want = quiet && (state.settings.voxLevel != 0)
                   && (status->opStatus == RX) && !pttKeyed
                   && !rtx_voxDisabled(status);

    micTx = false;
#ifdef FM_LISTEN
    if(want)
        fmRxId_pause();
#endif
    micVox_listen(want, (uint32_t) getTick());
    if(!want && !voxTx)
        micVox_reset();
}
#endif

void OpMode_FM::stopTxAudio()
{
#ifdef CONFIG_FM_TX_MCU
    if (mcuTx) {
        audioLoop_stop(AUDIO_LOOP_FM_TX);
#ifdef CONFIG_VOICE_RECORDER
        recorder_fmTxEnd();
#endif
        audioPath_release(micPath);
        micPath = -1;
        mcuTx = false;
    }
#ifdef FM_DATA_ID
    mdcTx_stop();
    inBurst = false;
#endif
#ifdef FM_DTMF
    if (inDtmf)
        dtmfKeys_stop();
    inDtmf = false;
#endif
#ifdef FM_USB_TX
    if (usbTx) {
        usbSound_giveLoop();
        usbTx = false;
    }
#endif
    sendTx = false;
#endif
    audioPath_release(txAudioPath);
    txAudioPath = -1;
}

void OpMode_FM::stopTx(rtxStatus_t *const status)
{
    stopTxAudio();
#ifdef CONFIG_FM_TX_MCU
    // The over may have changed it: back to the configured route
    status->fmTxMcu = fmTxMcu;
#endif
#ifdef FM_DATA_ID
    idOver = false;
#endif
    radio_disableRtx();

    status->opStatus = OFF;
    enterRx = true;
    sqlOpen = false;  // Force squelch to be redetected.
#ifdef CONFIG_TONE_TAIL
    inTail  = false;
#endif
#ifdef CONFIG_ROGER_BEEP
    inBeep  = false;  // radio_disableRtx() gave the microphone back
#endif
}

#ifdef FM_DATA_ID
bool OpMode_FM::startBurst(rtxStatus_t *const status, const bool release)
{
    if (mdcTx_start(status->mdcId, release, status->mdcDelay) < 0)
        return false;

    txAudioPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if ((txAudioPath < 0)
        || (audioLoop_startSource(AUDIO_LOOP_FM_TX, txAudioPath,
                                  AUDIO_RATE_HZ_8K, mdcTx_samples)
            != 0)) {
        audioPath_release(txAudioPath);
        txAudioPath = -1;
        mdcTx_stop();
        return false;
    }

    mcuTx = true;
    inBurst = true;
    burstRelease = release;
    return true;
}

bool OpMode_FM::resumeMic(rtxStatus_t *const status)
{
    status->fmTxMcu = 1;
    if (startTxAudio(status, false) && (status->fmTxMcu != 0))
        return true;

    stopTx(status);
    pttLatch_cancel(&latch);
    pttKeyed = false;
    return false;
}

void OpMode_FM::updateBurst(rtxStatus_t *const status)
{
    // PTT again after the over: microphone back, the carrier never dropped
    if (burstRelease && pttKeyed) {
        stopTxAudio();
        resumeMic(status);
        return;
    }

    if (audioLoop_running(AUDIO_LOOP_FM_TX))
        return;

    stopTxAudio();
    if (burstRelease) {
        releaseTones(status);
        return;
    }

    if (resumeMic(status) == false)
        return;

    if (selcall_sendsAt(status->selcallWhen, false))
        startSeq(status, TONE_SEQ_ID_PRESS);
}
#endif

#ifdef FM_DTMF
bool OpMode_FM::dtmfAllowed() const
{
    bool other = (pttKeyed == false) || sendTx;
#ifdef CONFIG_ROGER_BEEP
    other = other || inBeep;
#endif
#ifdef CONFIG_TONE_TAIL
    other = other || inTail;
#endif
#ifdef FM_DATA_ID
    other = other || inBurst;
#endif
#ifdef FM_USB_TX
    other = other || usbTx;
#endif
#ifdef FM_VOX
    other = other || voxTx;
#endif
#ifdef FM_HOST_TX
    other = other || (hostlink_ptt() && !platform_getPttStatus());
#endif
    return !other;
}

void OpMode_FM::updateDtmf(rtxStatus_t *const status, const bool newCfg)
{
    if (status->opStatus != TX) {
        if (dtmfKeys_pending())
            dtmfKeys_stop();
        return;
    }

    if (inDtmf) {
        if (audioLoop_running(AUDIO_LOOP_FM_TX)) {
            // A new configuration may have put the microphone back
            if (newCfg) {
                status->fmTxMcu = 1;
                radio_setTxLineIn(true);
            }
            return;
        }

        // The microphone again; without the PTT the over ends now
        stopTxAudio();
        status->fmTxMcu = micTxMcu;
        if (pttKeyed)
            startTxAudio(status, false);
        radio_setTxLineIn(status->fmTxMcu != 0);
        return;
    }

    if (dtmfKeys_pending() == false)
        return;

    if ((dtmfAllowed() == false) || (dtmfKeys_start() < 0)) {
        dtmfKeys_stop();
        return;
    }

    stopTxAudio();
    micTxMcu = status->fmTxMcu;
    status->fmTxMcu = 1;
    radio_setTxLineIn(true);
    mcuTx = true;
    inDtmf = true;
    txAudioPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    // If the loop does not start the next update brings the microphone back
    if (txAudioPath >= 0)
        audioLoop_startSource(AUDIO_LOOP_FM_TX, txAudioPath, AUDIO_RATE_HZ_8K,
                              dtmfKeys_samples);
}
#endif

void OpMode_FM::releaseTx(rtxStatus_t *const status)
{
#ifdef FM_DATA_ID
    if (idOver && mdcTx_sendsAt(status->mdcTx, true)) {
        stopTxAudio();
        if (startBurst(status, true))
            return;
    }
#endif
    releaseTones(status);
}

void OpMode_FM::releaseTones(rtxStatus_t *const status)
{
#ifdef CONFIG_SELCALL
    if(selcall_sendsAt(status->selcallWhen, true)
       && startSeq(status, TONE_SEQ_ID_RELEASE))
        return;
#endif
#ifdef CONFIG_ROGER_BEEP
    if(startSeq(status, TONE_SEQ_ROGER))
        return;
#endif
    endOver(status);
}

void OpMode_FM::endOver(rtxStatus_t *const status)
{
#ifdef CONFIG_TONE_TAIL
    if(startTail(status))
        return;
#endif
    stopTx(status);
}

#ifdef CONFIG_ROGER_BEEP
bool OpMode_FM::seqNote(const rtxStatus_t *const status, const uint8_t step,
                        struct rogerNote *note)
{
#ifdef CONFIG_SELCALL
    if(beepSeq == TONE_SEQ_ID_PRESS)
    {
        const uint8_t digit = (step > 0) ? step - 1 : 0;
        const bool found = selcall_note(status->selcallStd, status->selcallId,
                                        digit, note);
        if(step == 0)
        {
            note->freqHz = 0;
            note->ms = SELCALL_LEAD_MS;
        }
        return found;
    }
    if(beepSeq != TONE_SEQ_ROGER)
        return selcall_note(status->selcallStd, status->selcallId, step,
                            note);
#endif
    return rogerBeep_note(status->rogerBeep, step, note);
}

bool OpMode_FM::startSeq(rtxStatus_t *const status, const uint8_t seq)
{
    struct rogerNote note;
    beepSeq = seq;
    if(seqNote(status, 0, &note) == false)
        return false;

    // At release the microphone goes, the carrier stays; at PTT press the
    // tone generator takes the TX audio over the microphone
    if(seq != TONE_SEQ_ID_PRESS)
        stopTxAudio();
    radio_setTxBeep(note.freqHz);
    beepStep = 0;
    beepEnd  = getTick() + note.ms;
    inBeep   = true;
    return true;
}

void OpMode_FM::updateSeq(rtxStatus_t *const status, const bool newCfg)
{
    // PTT again after the over: microphone back, the carrier never dropped
    if(pttKeyed && (beepSeq != TONE_SEQ_ID_PRESS))
    {
        radio_endTxBeep();
        inBeep = false;
        startTxAudio(status, false);
        return;
    }

    struct rogerNote note;
    if(getTick() < beepEnd)
    {
        // A new configuration may have put the microphone back
        if(newCfg && seqNote(status, beepStep, &note))
            radio_setTxBeep(note.freqHz);
        return;
    }

    if(seqNote(status, beepStep + 1, &note))
    {
        beepStep++;
        radio_setTxBeep(note.freqHz);
        beepEnd += note.ms;
        return;
    }

    radio_endTxBeep();
    inBeep = false;
    if(beepSeq == TONE_SEQ_ID_PRESS)
        return;     // The microphone has the TX audio again

    if((beepSeq == TONE_SEQ_ID_RELEASE) && startSeq(status, TONE_SEQ_ROGER))
        return;

    endOver(status);
}
#endif

#ifdef CONFIG_TONE_TAIL
bool OpMode_FM::startTail(rtxStatus_t *const status)
{
    if((status->txToneEn == 0) || (status->toneTailMs == 0))
        return false;

    // A silent tail: the microphone goes, the carrier stays
    stopTxAudio();
    radio_setToneTail(true);
    tailEnd = getTick() + status->toneTailMs;
    inTail  = true;
    return true;
}

void OpMode_FM::updateTail(rtxStatus_t *const status, const bool newCfg)
{
    if((status->txToneEn == 0) || (status->toneTailMs == 0))
    {
        stopTx(status);
        return;
    }

    // PTT again: tone and microphone back, the carrier never dropped
    if(pttKeyed)
    {
        radio_setToneTail(false);
        startTxAudio(status, false);
        inTail = false;
        return;
    }

    if(getTick() >= tailEnd)
        stopTx(status);
    else if(newCfg)
        radio_setToneTail(true);
}
#endif

#ifdef CONFIG_FM_ADMIT
bool OpMode_FM::channelBusy(const rtxStatus_t *const status) const
{
    const uint8_t admit = state.settings.fmAdmit;
    const bool ownTone = (admit == FM_ADMIT_TONE) && (status->rxToneEn != 0)
                      && status->rxActivity;

    return rfSqlOpen && !ownTone;
}

void OpMode_FM::checkAdmit(rtxStatus_t *const status)
{
    // A cancelled latch hides a PTT still held
    const bool released = !pttKeyed && (latch.held == 0);

    if (released || (state.settings.fmAdmit == FM_ADMIT_ALWAYS)) {
        txRefused = false;
    } else if (status->opStatus == OFF) {
        // Back from TX: the squelch has not looked yet
        pttKeyed = false;
    } else if (pttKeyed && (status->opStatus == RX) && channelBusy(status)) {
        txRefused = true;
    }

    // Until the PTT is released, also when the channel gets free
    if (txRefused) {
        pttLatch_cancel(&latch);
        pttKeyed = false;
    }

    status->fmTxRefused = txRefused;
}
#endif

void OpMode_FM::checkTxEnd(rtxStatus_t *const status)
{
    if(status->opStatus != TX)
        return;

    const uint16_t limitS = txTimer_limitS(state.settings.tx_timer);
    bool unattended = (latch.latched != 0);
#ifdef FM_VOX
    // Nobody holds the PTT of a VOX over either
    unattended = unattended || voxTx;
#endif
    const uint32_t endMs  = txTimer_endMs(limitS,
                                          state.settings.txTimerEnd != 0,
                                          unattended);
    const bool timeUp = (endMs != 0) && (rtx_txTimeMs() >= endMs);

#ifdef FM_SEND
    const bool fileSend = recorder_sending() && !pttKeyed;
#else
    const bool fileSend = false;
#endif
    if(timeUp || rtx_txDisabledForFileSend(status, fileSend))
    {
        stopTx(status);
        pttLatch_cancel(&latch);
        pttKeyed = false;
#ifdef FM_VOX
        voxHold = voxTx;
        voxTx = false;
#ifdef FM_MIC_VOX
        if(micTx)
            micVox_waitQuiet();
#endif
#endif
    }
}

#ifdef CONFIG_TONE_SEARCH
void OpMode_FM::requestToneSearch(const bool run)
{
    const uint8_t count = (uint8_t) ((searchReq >> 1) + 1U);

    searchReq = (uint8_t) ((count << 1) | (run ? 1U : 0U));
}

uint8_t OpMode_FM::toneSearchState(uint16_t *index) const
{
    *index = search.index;
    return search.state;
}

void OpMode_FM::updateSearch(const rtxStatus_t *const status)
{
    const uint8_t req = searchReq;

    if(req != searchSeen)
    {
        searchSeen = req;
        if((req & 1U) != 0)
        {
            toneSearch_start(&search, (uint32_t) getTick(),
                             status->toneSearchKind);
            armProbe();
        }
        else
        {
            endSearch();
        }
    }

    if(search.state == TONE_SEARCH_IDLE)
        return;

    const bool detected = radio_checkRxDigitalSquelch();
    if(toneSearch_update(&search, rfSqlOpen, detected, (uint32_t) getTick()))
        armProbe();
}

void OpMode_FM::armProbe()
{
    uint8_t type;
    uint8_t tone;

    toneSearch_probe(search.index, &type, &tone);
    if(type == TONE_CTCSS)
        radio_probeRxCtcss(ctcss_tone[tone]);
    else
        radio_probeRxDcs(dcs_codes[tone], type == TONE_DCS_INV);
}

void OpMode_FM::endSearch()
{
    if(search.state == TONE_SEARCH_IDLE)
        return;

    toneSearch_stop(&search);
    radio_probeRxCtcss(0);
}
#endif
