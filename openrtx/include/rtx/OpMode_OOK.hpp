/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_OOK_H
#define OPMODE_OOK_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "protocols/data/ook.h"

#include <cstddef>
#include <memory>

/** Fixed-code OOK remote transmitter; rolling-code support is excluded. */
class OpMode_OOK : public OpMode
{
public:
    OpMode_OOK();
    ~OpMode_OOK() override;

    void enable() override;
    void disable() override;
    void update(rtxStatus_t *const status, const bool newCfg) override;

    opmode getID() override
    {
        return OPMODE_OOK;
    }

private:
    bool startTx(const freq_t txFrequency);
    void stopTx();

    std::unique_ptr<struct ook_pulse[]> pulses;
    size_t pulseCount;
    long long carrierReadyAt;
    bool transmitting;
    bool carrierPending;
    bool waitPttRelease;
};

#endif // OPMODE_OOK_H
