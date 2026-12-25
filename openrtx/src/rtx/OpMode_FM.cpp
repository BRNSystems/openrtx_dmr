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
#ifdef CONFIG_FM_TX_MCU
#include "core/audio_loop.h"
#endif
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#endif

// A WAV recording sent in FM, through the MCU
#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_VOICE_RECORDER)
#define FM_SEND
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
    rxAudioPath = -1;
    txAudioPath = -1;
#ifdef CONFIG_FM_TX_MCU
    micPath   = -1;
    mcuTx     = false;
    sendTx    = false;
    fmTxMcu   = 0;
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
#ifdef CONFIG_TONE_TAIL
    inTail    = false;
#endif
}

void OpMode_FM::disable()
{
    // Clean shutdown.
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    audioPath_release(rxAudioPath);
#ifdef CONFIG_FM_TX_MCU
    // The rtx status passed to update() is not at hand here: restored at
    // the next configuration
    if (mcuTx) {
        audioLoop_stop();
        audioPath_release(micPath);
        mcuTx = false;
    }
    sendTx = false;
#endif
    audioPath_release(txAudioPath);
    radio_disableRtx();
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = false;
#ifdef CONFIG_TONE_TAIL
    inTail    = false;
#endif
}

void OpMode_FM::update(rtxStatus_t *const status, const bool newCfg)
{
    (void) newCfg;

    #if defined(PLATFORM_TTWRPLUS)
    // Set output volume by changing the HR_C6000 DAC gain
    _setVolume();
    #endif

    // RX logic
    if(status->opStatus == RX)
    {
        // RF squelch mechanism, with the hysteresis setting
        rfSqlOpen = rtx_squelchUpdate(status, rfSqlOpen);

        // Local flags for current RF and tone squelch status
        bool rfSql   = ((status->rxToneEn == 0) && (rfSqlOpen == true));
        bool toneSql = ((status->rxToneEn == 1) && radio_checkRxDigitalSquelch());
        status->rxActivity = rfSql || toneSql;

        // Audio control
        if((sqlOpen == false) && (rfSql || toneSql))
        {
            rxAudioPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);
            if(rxAudioPath > 0) sqlOpen = true;
        }

        if((sqlOpen == true) && (rfSql == false) && (toneSql == false))
        {
            audioPath_release(rxAudioPath);
            sqlOpen = false;
        }
    }
    else if((status->opStatus == OFF) && enterRx)
    {
        radio_disableRtx();

        radio_enableRx();
        status->opStatus = RX;
        enterRx = false;
    }

    // TX logic: the PTT, or a recording sent (the PTT wins and ends it)
    const bool ptt = platform_getPttStatus();
#ifdef FM_SEND
    const bool send = !ptt && recorder_sending();
#else
    const bool send = false;
#endif
    if((ptt || send) && (status->opStatus != TX) && (status->txDisable == 0))
    {
        audioPath_release(rxAudioPath);
        radio_disableRtx();

#ifdef CONFIG_FM_TX_MCU
        fmTxMcu = status->fmTxMcu;
#endif
        if(startTxAudio(status, send))
        {
            radio_enableTx();
            status->opStatus = TX;
        }
        else
        {
            stopTx(status);
        }
    }

#ifdef CONFIG_TONE_TAIL
    if(inTail)
        updateTail(status);
    else if(!txKeyed() && (status->opStatus == TX))
    {
        if(startTail(status) == false)
            stopTx(status);
    }
#else
    if(!txKeyed() && (status->opStatus == TX))
        stopTx(status);
#endif

    // Led control logic
    switch(status->opStatus)
    {
        case RX:
            // The detector flags of a tone type not armed mean nothing
            if((status->rxToneEn == 1) && radio_checkRxDigitalSquelch())
            {
                platform_ledOn(GREEN);  // Red + green LEDs ("orange"): tone squelch open
                platform_ledOn(RED);
            }
            else if(rfSqlOpen)
            {
                platform_ledOn(GREEN);  // Green LED only: RF squelch open
                platform_ledOff(RED);
            }
            else
            {
                platform_ledOff(GREEN);
                platform_ledOff(RED);
            }

            break;

        case TX:
            platform_ledOff(GREEN);
            platform_ledOn(RED);
            break;

        default:
            platform_ledOff(GREEN);
            platform_ledOff(RED);
            break;
    }

    // Sleep thread for 30ms for 33Hz update rate
    sleepFor(0u, 30u);
}

bool OpMode_FM::rxSquelchOpen()
{
    return sqlOpen;
}

bool OpMode_FM::txKeyed()
{
#ifdef FM_SEND
    if (sendTx)
        return audioLoop_running();
#endif
    return platform_getPttStatus();
}

bool OpMode_FM::startTxAudio(rtxStatus_t *const status, const bool send)
{
#ifdef FM_SEND
    if (send) {
        txAudioPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
        if ((txAudioPath < 0)
            || (audioLoop_startSource(txAudioPath, recorder_fmTxSamples) != 0)) {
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
#ifdef CONFIG_FM_TX_MCU
    if (status->fmTxMcu) {
#ifdef CONFIG_VOICE_RECORDER
        const audioLoopTap tap = recorder_fmTxBlock;
#else
        const audioLoopTap tap = NULL;
#endif
        micPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
        txAudioPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
        if ((micPath >= 0) && (txAudioPath >= 0)
            && (audioLoop_start(micPath, txAudioPath, tap) == 0)) {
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

void OpMode_FM::stopTxAudio()
{
#ifdef CONFIG_FM_TX_MCU
    if (mcuTx) {
        audioLoop_stop();
        audioPath_release(micPath);
        micPath = -1;
        mcuTx = false;
    }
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
    radio_disableRtx();

    status->opStatus = OFF;
    enterRx = true;
    sqlOpen = false;  // Force squelch to be redetected.
#ifdef CONFIG_TONE_TAIL
    inTail  = false;
#endif
}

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

void OpMode_FM::updateTail(rtxStatus_t *const status)
{
    if(status->txDisable == 1)
    {
        stopTx(status);
        return;
    }

    // PTT again: tone and microphone back, the carrier never dropped
    if(platform_getPttStatus())
    {
        radio_setToneTail(false);
        startTxAudio(status, false);
        inTail = false;
        return;
    }

    if(getTick() >= tailEnd)
        stopTx(status);
}
#endif
