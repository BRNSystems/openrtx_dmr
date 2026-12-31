/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_P25_H
#define OPMODE_P25_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/BasebandIn.hpp"
#include "protocols/P25/CallDecoder.hpp"
#include "protocols/P25/Demodulator.hpp"
#include <memory>

/**
 * Project 25 phase 1, docs/specs/p25.md: who calls whom, receive only and
 * without the voice. Needs the baseband audio of the MCU audio modification.
 */
class OpMode_P25 : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_P25();

    /**
     * Destructor.
     */
    ~OpMode_P25();

    /**
     * Enable the mode.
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
     * @return OPMODE_P25.
     */
    virtual opmode getID() override
    {
        return OPMODE_P25;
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
     * Receiver, on the heap while the mode is on.
     */
    struct Receiver {
        BasebandIn baseband;          ///< Samples of the discriminator.
        P25::Demodulator demodulator; ///< Samples to data units.
        P25::CallDecoder decoder;     ///< Data units to calls.
    };

    /**
     * Stopped: start receiving.
     */
    void offState(rtxStatus_t *const status);

    /**
     * Receiving: demodulate and decode.
     */
    void rxState(rtxStatus_t *const status);

    /**
     * Take a received data unit.
     */
    void takeUnit(rtxStatus_t *const status);

    /**
     * Put what is known of the call into the status.
     */
    void showCall(rtxStatus_t *const status);

    /**
     * The call has ended.
     */
    void endCall(rtxStatus_t *const status);

    std::unique_ptr<Receiver> receiver; ///< While the mode is on.
    bool callActive;                    ///< Call being received.
};

#endif // OPMODE_P25_H
