/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_NXDN_H
#define OPMODE_NXDN_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/BasebandIn.hpp"
#include "core/BasebandOut.hpp"
#include "protocols/NXDN/Demodulator.hpp"
#include "protocols/NXDN/FrameDecoder.hpp"
#include "protocols/NXDN/FrameEncoder.hpp"
#include "protocols/NXDN/Shaper.hpp"
#include <memory>

/**
 * NXDN voice calls on conventional channels, docs/specs/nxdn.md: 4-level FSK
 * through the software modem and AMBE+2 half rate through the DMR codec
 * thread (core/dmr_codec.h). Needs the baseband audio of the MCU audio
 * modification.
 */
class OpMode_NXDN : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_NXDN();

    /**
     * Destructor.
     */
    ~OpMode_NXDN();

    /**
     * Enable the mode: vocoder and demodulator.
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
     * @return OPMODE_NXDN.
     */
    virtual opmode getID() override
    {
        return OPMODE_NXDN;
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
     * Receiver, on the heap while receiving.
     */
    struct Receiver {
        /**
         * Constructor.
         *
         * @param rate: symbol rate.
         */
        explicit Receiver(const NXDN::Rate rate) : demodulator(rate)
        {
        }

        BasebandIn baseband;           ///< Samples of the discriminator.
        NXDN::Demodulator demodulator; ///< Samples to frames.
        NXDN::FrameDecoder decoder;    ///< Frames to calls and voice.
    };

    /**
     * Transmitter, on the heap while transmitting.
     */
    struct Transmitter {
        /**
         * Constructor.
         *
         * @param rate: symbol rate.
         */
        explicit Transmitter(const NXDN::Rate rate) : shaper(rate)
        {
        }

        BasebandOut baseband;       ///< Samples to the FM modulator.
        NXDN::Shaper shaper;        ///< Symbols to samples.
        NXDN::FrameEncoder encoder; ///< Voice to frames.
        NXDN::frame_t frame;        ///< Frame being sent.
    };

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
     * Start a transmission: vocoder, preamble and header.
     *
     * @return false without memory or the baseband path.
     */
    bool startTransmission(const rtxStatus_t *const status);

    /**
     * End a transmission.
     *
     * @param finish: send the end of the call first.
     */
    void stopTransmission(const bool finish);

    /**
     * Send a symbol.
     *
     * @param symbol: -3 to +3.
     */
    void sendSymbol(const int8_t symbol);

    /**
     * Send the frame in transmitter.
     */
    void sendFrame();

    /**
     * Wait for the voice of a frame.
     *
     * @return false if the encoder stopped.
     */
    bool popVoice(std::array<NXDN::ambe_t, 4> &voice);

    /**
     * Take a received frame.
     */
    void takeFrame(rtxStatus_t *const status);

    /**
     * Play and record the voice of the last frame.
     */
    void playVoice(const rtxStatus_t *const status);

    /**
     * End a received call: stop the decoder, release the speaker.
     */
    void endCall(rtxStatus_t *const status);

    /**
     * Stop receiving and free the receiver.
     */
    void stopReceiver(rtxStatus_t *const status);

    std::unique_ptr<Receiver> receiver;       ///< While receiving.
    std::unique_ptr<Transmitter> transmitter; ///< While transmitting.
    pathId rxAudioPath;                       ///< Speaker, during a call.
    pathId txAudioPath;                       ///< Microphone, while sending.
    NXDN::Rate rate;                          ///< Symbol rate in use.
    bool codecOk;                             ///< Vocoder available.
    bool callActive;                          ///< Voice call being received.
    bool callEnding;                          ///< Its end came, voice plays.
};

#endif // OPMODE_NXDN_H
