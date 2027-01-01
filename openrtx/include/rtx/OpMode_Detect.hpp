/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_DETECT_H
#define OPMODE_DETECT_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/BasebandIn.hpp"
#include "protocols/ModeDetector.hpp"
#include <memory>

/**
 * Specialisation of the OpMode class that finds out which digital mode is
 * received, docs/specs/all-modes.md. It transmits and plays nothing.
 */
class OpMode_Detect : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_Detect();

    /**
     * Destructor.
     */
    ~OpMode_Detect();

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
     * @return OPMODE_DETECT.
     */
    virtual opmode getID() override
    {
        return OPMODE_DETECT;
    }

    /**
     * @return true while there is a signal of whatever kind.
     */
    virtual bool rxSquelchOpen() override
    {
        return carrier;
    }

    /**
     * Take the mode found, once.
     *
     * @param nxdnRate: set to the NXDN::Rate when it is OPMODE_NXDN.
     * @return enum opmode, OPMODE_NONE: none.
     */
    uint8_t takeFound(uint8_t &nxdnRate);

private:
    /**
     * Receiver, on the heap while the mode is on.
     */
    struct Receiver {
        BasebandIn baseband;   ///< Samples of the discriminator.
        ModeDetector detector; ///< Looks for sync words.
    };

    /**
     * Stopped: start receiving.
     */
    void offState(rtxStatus_t *const status);

    /**
     * Receiving: look for a mode.
     */
    void rxState(rtxStatus_t *const status);

    std::unique_ptr<Receiver> receiver; ///< While the mode is on.
    ModeDetector::Signal found;         ///< Not taken yet.
    bool carrier;                       ///< The squelch is open.
};

#endif // OPMODE_DETECT_H
