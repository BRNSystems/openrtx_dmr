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
#include "protocols/DSTAR/Demodulator.hpp"
#include "protocols/DSTAR/Header.hpp"
#include "protocols/DSTAR/PositionReader.hpp"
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
     * Stopped: start receiving.
     */
    void offState(rtxStatus_t *const status);

    /**
     * Receiving: demodulate, decode and play the voice.
     */
    void rxState(rtxStatus_t *const status);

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

    std::unique_ptr<Receiver> receiver; ///< While receiving.
    ModemVoice voicePath;               ///< Speaker or microphone.
    bool callActive;                    ///< Call being received.
    bool callEnding;                    ///< Its end came, voice plays.
};

#endif // OPMODE_DSTAR_H
