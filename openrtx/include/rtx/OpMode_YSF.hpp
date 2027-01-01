/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_YSF_H
#define OPMODE_YSF_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "protocols/YSF/Demodulator.hpp"
#include "protocols/YSF/FrameDecoder.hpp"
#include "protocols/YSF/FrameEncoder.hpp"
#include "protocols/YSF/Modulator.hpp"
#include "OpMode.hpp"

#include <memory>

/**
 * Yaesu System Fusion voice, V/D mode 2 (DN): C4FM through the software
 * modem, as M17, and AMBE+2 through the DMR codec thread (core/dmr_codec.h),
 * as DMR. Needs the baseband audio of the MCU audio modification to receive.
 */
class OpMode_YSF : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_YSF();

    /**
     * Destructor.
     */
    ~OpMode_YSF();

    /**
     * Enable the mode: vocoder, modulator and demodulator.
     */
    virtual void enable() override;

    /**
     * Disable the mode and release everything.
     */
    virtual void disable() override;

    /**
     * Update the internal FSM.
     *
     * @param status: current RTX status.
     * @param newCfg: true if a new RTX configuration has been applied.
     */
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * @return OPMODE_YSF.
     */
    virtual opmode getID() override
    {
        return OPMODE_YSF;
    }

    /**
     * @return true while a voice call is being received.
     */
    virtual bool rxSquelchOpen() override
    {
        return callActive;
    }

private:
    /**
     * Follow the settings of the radio's modem: change between it and the
     * MCU baseband outside TX, by disabling and enabling the mode again,
     * and set its phase inversions and receive gain.
     *
     * @param status: current RTX status.
     */
    void chipSettings(const rtxStatus_t *const status);

    /**
     * Stopped: start receiving, or transmitting on PTT.
     */
    void offState(rtxStatus_t *const status);

    /**
     * Receiving: demodulate, decode and play the voice.
     */
    void rxState(rtxStatus_t *const status);

    /**
     * Transmitting: a frame per update, until PTT is released.
     */
    void txState(rtxStatus_t *const status);

    /**
     * Start a transmission: vocoder, modulator, preamble and header.
     */
    void startTransmission(const rtxStatus_t *const status);

    /**
     * Key the transmitter and send the preamble.
     */
    void keyUp();

    /**
     * Transmitting for a hotspot program: a frame of it per update.
     */
    void hostTxState(rtxStatus_t *const status);

    /**
     * Give a received frame, or the loss of the signal, to a hotspot program.
     *
     * @param isGood: the frame was decoded.
     * @param frame: the frame, NULL without one.
     */
    void toHost(const bool isGood, const YSF::frame_t *const frame);

    /**
     * Wait for the five AMBE+2 frames of a communications frame.
     *
     * @return false if the encoder stopped.
     */
    bool popVoice();

    /**
     * Hand the voice received to the recorder and play it.
     */
    void takeVoice(const YSF::frame_t &frame);

    /**
     * Play the voice of a communications frame.
     */
    void playVoice(const YSF::frame_t &frame);

    /**
     * End a received call: stop the decoder, release the speaker.
     */
    void endCall(rtxStatus_t *const status);

    /**
     * Publish the callsigns received.
     */
    void publishCall(rtxStatus_t *const status);

    /**
     * Modem and frame coding, about 2.8 KB: on the heap while the mode is
     * enabled, rather than in the static mode object.
     */
    struct SignalChain {
        YSF::Modulator modulator;     ///< C4FM modulator.
        YSF::Demodulator demodulator; ///< C4FM demodulator.
        YSF::FrameEncoder encoder;    ///< Frames sent.
        YSF::FrameDecoder decoder;    ///< Frames received.
    };

    std::unique_ptr<SignalChain> chain;         ///< While enabled.
    std::array<YSF::ambe_t, YSF::BLOCKS> voice; ///< Voice of a frame sent.
    pathId rxAudioPath;                         ///< Speaker, while receiving.
    pathId txAudioPath;                         ///< Microphone, while sending.
    bool codecOk;                               ///< Vocoder available.
    bool startRx;                               ///< RX to start.
    bool startTx;                               ///< TX to start.
    bool callActive;                            ///< Voice call being received.
    bool hostTx;                                ///< TX is for a hotspot program.
    bool hostRx;                                ///< It gets a call now.
    bool callRecorded;                          ///< recSource is set.
    char recSource[YSF::CALLSIGN_LENGTH + 1];   ///< Its source, as recorded.
    bool invertTxPhase;                         ///< TX baseband inversion.
    bool invertRxPhase;                         ///< RX baseband inversion.
#ifdef CONFIG_CHIP_MODEM
    bool chipPath;      ///< Through the modem.
#endif
};

#endif // OPMODE_YSF_H
