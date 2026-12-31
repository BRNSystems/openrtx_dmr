/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_FM_H
#define OPMODE_FM_H

#include "core/audio_path.h"
#include "core/tone_search.h"
#include "core/code_squelch.h"
#include "core/tx_timer.h"
#include "core/roger_beep.h"
#include "OpMode.hpp"

/**
 * Specialisation of the OpMode class for the management of analog FM operating
 * mode.
 */

class OpMode_FM : public OpMode
{
public:

    /**
     * Constructor.
     */
    OpMode_FM();

    /**
     * Destructor.
     */
    ~OpMode_FM();

    /**
     * Enable the operating mode.
     *
     * Application must ensure this function is being called when entering the
     * new operating mode and always before the first call of "update".
     */
    virtual void enable() override;

    /**
     * Disable the operating mode. This function ensures that, after being
     * called, the radio, the audio amplifier and the microphone are in OFF state.
     *
     * Application must ensure this function is being called when exiting the
     * current operating mode.
     */
    virtual void disable() override;

    /**
     * Update the internal FSM.
     * Application code has to call this function periodically, to ensure proper
     * functionality.
     *
     * @param status: pointer to the rtxStatus_t structure containing the current
     * RTX status. Internal FSM may change the current value of the opStatus flag.
     * @param newCfg: flag used inform the internal FSM that a new RTX configuration
     * has been applied.
     */
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * Get the mode identifier corresponding to the OpMode class.
     *
     * @return the corresponding flag from the opmode enum.
     */
    virtual opmode getID() override
    {
        return OPMODE_FM;
    }

    /**
     * Check if RX squelch is open.
     *
     * @return true if RX squelch is open.
     */
    virtual bool rxSquelchOpen() override;

#ifdef CONFIG_TONE_SEARCH
    /**
     * Ask for a CTCSS tone search to start or stop, from another thread:
     * applied at the next update().
     *
     * @param run: true to start a search from the first tone, false to end
     * one, found or not.
     */
    void requestToneSearch(const bool run);

    /**
     * State of the tone search.
     *
     * @param index: filled with the probe index, see toneSearch_probe().
     * @return the enum toneSearchState.
     */
    uint8_t toneSearchState(uint16_t *index) const;
#endif

private:

#ifdef CONFIG_SELCALL
    /**
     * Follow the code squelch.
     *
     * @return true if a signal may be heard.
     */
    bool updateCodeSquelch();

#endif
    /**
     * Open the way of the received audio to the speaker: through the filters
     * if one is on, else the direct one.
     *
     * @return true if it is open.
     */
    bool openRxAudio();

    /**
     * Close what openRxAudio() opened.
     */
    void closeRxAudio();

#ifdef CONFIG_FM_RX_FILTER
    /**
     * While the squelch is open, go through the filters when one gets
     * switched on, and back to the direct way when they ended.
     */
    void followRxFilter();
#endif

    /**
     * Open the TX audio: microphone to transmitter, or with fmTxMcu
     * microphone to MCU to transmitter through the audio loop, which the
     * voice recorder taps; or a WAV recording sent (FM_SEND), through the
     * loop from recorder_fmTxSamples(). If the loop cannot start the over
     * goes the usual way. fmTxMcu is set to the input the radio takes and
     * put back when the over ends (stopTx()).
     *
     * @param status: pointer to the RTX status.
     * @param send: send the recording of recorder_sending().
     * @return false if a send could not start.
     */
    bool startTxAudio(rtxStatus_t *const status, const bool send);

    /**
     * @return true while the over goes on: the PTT is held, or the
     * recording sent has samples left.
     */
    bool txKeyed();

#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_HOSTLINK)
    /**
     * Send the PC's audio of the host link, or silence without any: the PC
     * holds the PTT, nobody at the radio does.
     *
     * @param status: pointer to the RTX status.
     * @return false if it could not start, never the microphone instead.
     */
    bool startHostTx(rtxStatus_t *const status);
#endif

    /**
     * Close the TX audio opened by startTxAudio().
     */
    void stopTxAudio();

#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_USB_SOUND)
    /**
     * Send the audio the PC plays on the USB sound card instead of the
     * microphone, when usb_sound_tx is on and the PC plays.
     *
     * @param status: pointer to the RTX status.
     * @return true if the TX audio comes from the PC.
     */
    bool startUsbTx(rtxStatus_t *const status);
#endif

#ifdef CONFIG_FM_TX_MCU
    /**
     * The VOX, on the PC's audio (usb_sound_tx Auto) or on the microphone
     * (vox_level): whether it keys the transmitter now. After an over the TX
     * timer ended it keys again only once the audio went quiet.
     *
     * @param status: pointer to the RTX status.
     * @return true while the audio keys the transmitter.
     */
    bool voxKeyed(const rtxStatus_t *const status);

    /**
     * @return true while someone speaks into the microphone and the VOX on it
     * is on.
     */
    bool micVoxHeard() const;

    /**
     * Listen to the microphone while there is nothing to receive and the
     * speaker is silent.
     *
     * @param status: pointer to the RTX status.
     */
    void updateMicVox(const rtxStatus_t *const status);
#endif

#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_SELCALL)
    /**
     * Send the own MDC1200 ID, the carrier on: in place of the microphone.
     *
     * @param status: pointer to the RTX status.
     * @param release: at PTT release, else at press.
     * @return true if it started.
     */
    bool startBurst(rtxStatus_t *const status, const bool release);

    /**
     * When the ID ended, what follows it: the microphone and the 5-tone ID
     * at press, the rest of the over's end at release. The PTT pressed again
     * cuts one at release.
     *
     * @param status: pointer to the RTX status.
     */
    void updateBurst(rtxStatus_t *const status);

    /**
     * The microphone after an ID, through the MCU: the radio is set for
     * that. The over ends if it cannot start.
     *
     * @param status: pointer to the RTX status.
     * @return true if it started.
     */
    bool resumeMic(rtxStatus_t *const status);
#endif

#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_DTMF_KEYS)
    /**
     * Send the DTMF digits typed during an over in place of the microphone,
     * which comes back after them.
     *
     * @param status: pointer to the RTX status.
     * @param newCfg: a new radio configuration has been applied.
     */
    void updateDtmf(rtxStatus_t *const status, const bool newCfg);

    /**
     * @return true if the over sends the microphone now, so that digits may
     * take its place.
     */
    bool dtmfAllowed() const;
#endif

    /**
     * End the transmission: release the microphone, turn the radio off and
     * go back to receive.
     *
     * @param status: pointer to the RTX status, its opStatus is updated.
     */
    void stopTx(rtxStatus_t *const status);

    /**
     * End the transmission when the TX timer runs out, when it ends TX or
     * when the PTT toggle latched it, or when TX gets disabled. A PTT still
     * held does not key TX again until it is released.
     *
     * @param status: pointer to the RTX status.
     */
    void checkTxEnd(rtxStatus_t *const status);

#ifdef CONFIG_FM_ADMIT
    /**
     * @return true if the setting keeps PTT off the channel now.
     */
    bool channelBusy(const rtxStatus_t *const status) const;

    /**
     * Refuse a PTT pressed on a busy channel, until it is released.
     *
     * @param status: pointer to the RTX status, tells the UI.
     */
    void checkAdmit(rtxStatus_t *const status);
#endif

#ifdef CONFIG_TONE_SEARCH
    /**
     * Apply a tone search request and step the search, in RX.
     *
     * @param status: pointer to the RTX status, for the search kind.
     */
    void updateSearch(const rtxStatus_t *const status);

    /**
     * Arm the RX detector on the CTCSS tone or DCS code of the search's
     * probe.
     */
    void armProbe();

    /**
     * End the tone search, the channel's detector armed again.
     */
    void endSearch();
#endif

    /**
     * End an over at PTT release: the MDC1200 ID if it is on, else what
     * releaseTones() does.
     *
     * @param status: pointer to the RTX status.
     */
    void releaseTx(rtxStatus_t *const status);

    /**
     * End an over after the MDC1200 ID: the 5-tone ID and the roger beep if
     * they are on, else what endOver() does.
     *
     * @param status: pointer to the RTX status.
     */
    void releaseTones(rtxStatus_t *const status);

    /**
     * End an over after the roger beep: the tone tail if it is on, else
     * the carrier drops now.
     *
     * @param status: pointer to the RTX status.
     */
    void endOver(rtxStatus_t *const status);

#ifdef CONFIG_ROGER_BEEP
    /**
     * Note of the tone sequence playing.
     *
     * @param status: pointer to the RTX status.
     * @param step: the note index, from 0.
     * @param note: filled with the note.
     * @return true if the sequence has a note at step.
     */
    bool seqNote(const rtxStatus_t *const status, const uint8_t step,
                 struct rogerNote *note);

    /**
     * Start a tone sequence: the 5-tone ID at PTT press, over the
     * microphone, or the ID or roger beep at release, microphone off; the
     * carrier stays either way.
     *
     * @param status: pointer to the RTX status.
     * @param seq: the sequence, TONE_SEQ_*.
     * @return true if the sequence started, false if it is off.
     */
    bool startSeq(rtxStatus_t *const status, const uint8_t seq);

    /**
     * Step the tone sequence: next note when one ends, then what follows
     * it (microphone, roger beep, tail or end of TX). The PTT pressed
     * again cuts a sequence at release and brings the microphone back.
     *
     * @param status: pointer to the RTX status.
     * @param newCfg: a new radio configuration has been applied.
     */
    void updateSeq(rtxStatus_t *const status, const bool newCfg);
#endif

#ifdef CONFIG_TONE_TAIL
    /**
     * Start the tone tail at PTT release, if the channel sends a tone and
     * the tail is on: microphone off, tail signal on, carrier kept.
     *
     * @param status: pointer to the RTX status.
     * @return true if the tail started, false to end the transmission now.
     */
    bool startTail(rtxStatus_t *const status);

    /**
     * Run the tone tail, restoring it after reconfiguration, ending it when
     * disabled or expired, or resuming transmission if PTT is pressed again.
     *
     * @param status: pointer to the RTX status.
     * @param newCfg: a new radio configuration has been applied.
     */
    void updateTail(rtxStatus_t *const status, const bool newCfg);
#endif

#ifdef CONFIG_TONE_TAIL
    long long tailEnd;  ///< Tick at which the tone tail ends.
#endif
#ifdef CONFIG_ROGER_BEEP
    /// Tone sequences, played one at a time.
    enum : uint8_t {
        TONE_SEQ_ID_PRESS   = 0, ///< 5-tone ID at PTT press.
        TONE_SEQ_ID_RELEASE = 1, ///< 5-tone ID at PTT release.
        TONE_SEQ_ROGER      = 2, ///< Roger beep.
    };

    long long beepEnd;  ///< Tick at which the sequence's note ends.
#endif
    struct pttLatch latch; ///< PTT toggle.
#ifdef CONFIG_TONE_SEARCH
    struct toneSearch search; ///< CTCSS tone search.
    uint8_t searchReq;  ///< Request count << 1 | start, one byte written.
    uint8_t searchSeen; ///< Last searchReq applied by updateSearch().
#endif
#ifdef CONFIG_SELCALL
    struct codeSquelch codeSql; ///< Opened by a code received.
#endif
    bool   pttKeyed;    ///< The PTT, through the latch, keys TX.
    bool   rfSqlOpen;   ///< Flag for RF squelch status (analog squelch).
    bool   sqlOpen;     ///< Flag for squelch status.
    bool   enterRx;     ///< Flag for RX management.
#ifdef CONFIG_TONE_TAIL
    bool   inTail;      ///< Transmitting the tone tail.
#endif
#ifdef CONFIG_ROGER_BEEP
    bool   inBeep;      ///< Transmitting a tone sequence.
    uint8_t beepStep;   ///< Note of the sequence playing.
    uint8_t beepSeq;    ///< The sequence playing, TONE_SEQ_*.
#endif
    pathId rxAudioPath; ///< Audio path ID for RX
#ifdef CONFIG_FM_RX_FILTER
    bool   rxFiltered;  ///< RX audio goes through the filters instead.
    bool   filterWanted; ///< A filter was on at the last update.
#endif
    pathId txAudioPath; ///< Audio path ID for TX
#ifdef CONFIG_FM_TX_MCU
    pathId micPath;     ///< Microphone to MCU, TX through the MCU.
    bool   mcuTx;       ///< TX audio runs through the audio loop.
    bool   sendTx;      ///< The over sends a recording.
    uint8_t fmTxMcu;    ///< fmTxMcu configured when the over began.
#ifdef CONFIG_DTMF_KEYS
    bool   inDtmf;      ///< Transmitting DTMF digits.
    uint8_t micTxMcu;   ///< fmTxMcu of the microphone they replace.
#endif
#ifdef CONFIG_SELCALL
    bool   idOver;      ///< The over goes through the MCU for the ID.
    bool   inBurst;     ///< Transmitting the MDC1200 ID.
    bool   burstRelease; ///< ... at PTT release.
#endif
#endif
#if defined(CONFIG_FM_TX_MCU) && defined(CONFIG_USB_SOUND)
    bool   usbTx;       ///< The over sends the PC's audio.
#endif
#ifdef CONFIG_FM_TX_MCU
    bool   voxTx;       ///< The VOX keys the transmitter.
    bool   voxHold;     ///< The VOX waits for quiet before keying.
    bool   micTx;       ///< Speech keyed the over under way.
#endif
#ifdef CONFIG_FM_ADMIT
    bool   txRefused;   ///< This press of the PTT was refused.
#endif
};

#endif /* OPMODE_FM_H */
