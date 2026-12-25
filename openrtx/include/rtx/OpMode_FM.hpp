/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_FM_H
#define OPMODE_FM_H

#include "core/audio_path.h"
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

private:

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

    /**
     * Close the TX audio opened by startTxAudio().
     */
    void stopTxAudio();

    /**
     * End the transmission: release the microphone, turn the radio off and
     * go back to receive.
     *
     * @param status: pointer to the RTX status, its opStatus is updated.
     */
    void stopTx(rtxStatus_t *const status);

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
     * Run the tone tail: end it when its time is up or TX is disabled, or
     * resume the transmission if PTT is pressed again.
     *
     * @param status: pointer to the RTX status.
     */
    void updateTail(rtxStatus_t *const status);
#endif

#ifdef CONFIG_TONE_TAIL
    long long tailEnd;  ///< Tick at which the tone tail ends.
#endif
    bool   rfSqlOpen;   ///< Flag for RF squelch status (analog squelch).
    bool   sqlOpen;     ///< Flag for squelch status.
    bool   enterRx;     ///< Flag for RX management.
#ifdef CONFIG_TONE_TAIL
    bool   inTail;      ///< Transmitting the tone tail.
#endif
    pathId rxAudioPath; ///< Audio path ID for RX
    pathId txAudioPath; ///< Audio path ID for TX
#ifdef CONFIG_FM_TX_MCU
    pathId micPath;     ///< Microphone to MCU, TX through the MCU.
    bool   mcuTx;       ///< TX audio runs through the audio loop.
    bool   sendTx;      ///< The over sends a recording.
    uint8_t fmTxMcu;    ///< fmTxMcu configured when the over began.
#endif
};

#endif /* OPMODE_FM_H */
