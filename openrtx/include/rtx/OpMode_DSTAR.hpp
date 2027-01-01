/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_DSTAR_H
#define OPMODE_DSTAR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/BasebandIn.hpp"
#include "core/BasebandOut.hpp"
#include "protocols/DSTAR/Demodulator.hpp"
#include "protocols/DSTAR/FrameEncoder.hpp"
#include "protocols/DSTAR/Header.hpp"
#include "protocols/DSTAR/PositionReader.hpp"
#include "protocols/DSTAR/Shaper.hpp"
#include "protocols/DSTAR/SlowDataDecoder.hpp"
#include "rtx/ModemVoice.hpp"
#include <memory>

/**
 * D-STAR digital voice, docs/specs/dstar.md: GMSK of 4800 bit/s through the
 * software modem, AMBE voice through the DMR codec thread (core/dmr_codec.h),
 * and the header, message and position sent along. Needs the baseband audio of
 * the MCU audio modification.
 */
class OpMode_DSTAR : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_DSTAR();

    /**
     * Destructor.
     */
    ~OpMode_DSTAR();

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
     * @return OPMODE_DSTAR.
     */
    virtual opmode getID() override
    {
        return OPMODE_DSTAR;
    }

    /**
     * @return true while a call is being received.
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
        BasebandIn baseband;               ///< Samples of the discriminator.
        DSTAR::Demodulator demodulator;    ///< Samples to header and frames.
        DSTAR::SlowDataDecoder slowData;   ///< Data sent along with the voice.
        DSTAR::PositionReader position;    ///< Positions in that data.
        DSTAR::Header caller;              ///< Who calls whom, once known.
        char text[DSTAR::TEXT_LENGTH + 1]; ///< Message, "" until it is there.
    };

    /**
     * Transmitter, on the heap while transmitting.
     */
    struct Transmitter {
        BasebandOut baseband;        ///< Samples to the FM modulator.
        DSTAR::Shaper shaper;        ///< Bits to samples.
        DSTAR::FrameEncoder encoder; ///< Voice to frames.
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
     * Start a transmission: vocoder, bit synchronisation and header.
     *
     * @return false without memory, vocoder or baseband path.
     */
    bool startTransmission(const rtxStatus_t *const status);

    /**
     * End a transmission.
     *
     * @param finish: send the end of the call first.
     */
    void stopTransmission(const bool finish);

    /**
     * Start to transmit for a hotspot program, which has sent a header.
     *
     * @return false if it cannot.
     */
    bool startHostTransmission();

    /**
     * Send the bit sync and the header.
     */
    void sendStart();

    /**
     * Transmitting for a hotspot program: a frame of it per update.
     */
    void hostTxState(rtxStatus_t *const status);

    /**
     * Give the last frame received to a hotspot program.
     */
    void frameToHost();

    /**
     * Tell a hotspot program that the call it gets is over.
     *
     * @param ended: false if the signal was lost.
     */
    void endToHost(const bool ended);

    /**
     * Send a bit, or the carrier alone.
     *
     * @param level: 1 for a one, -1 for a zero, 0 for the carrier.
     */
    void sendLevel(const int8_t level);

    /**
     * Send bytes, the least significant bit first.
     */
    void sendBytes(const uint8_t *bytes, const size_t length);

    /**
     * Take the header at the start of a call.
     */
    void takeHeader(rtxStatus_t *const status);

    /**
     * Take a voice and data frame.
     */
    void takeFrame(rtxStatus_t *const status);

    /**
     * Take the data sent along in a frame.
     */
    void takeData(rtxStatus_t *const status);

    /**
     * Put what is known of the call into the status.
     */
    void showCall(rtxStatus_t *const status);

    /**
     * Report the station of a line with a position.
     */
    void reportPosition(rtxStatus_t *const status);

    /**
     * A call has started, nothing is known of it.
     */
    void beginCall();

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
    ModemVoice voicePath;                     ///< Speaker or microphone.
    bool callActive;                          ///< Call being received.
    bool callEnding;                          ///< Its end came, voice plays.
    bool hostTx;                              ///< TX for a hotspot program.
    bool hostRx;                              ///< It gets the call.
};

#endif // OPMODE_DSTAR_H
