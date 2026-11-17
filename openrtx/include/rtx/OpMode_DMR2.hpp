/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_DMR2_H
#define OPMODE_DMR2_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "rtx/OpMode_DMR.hpp"

/**
 * DMR2 operating mode: DMR with Codec2 3200, the M17 codec, in the voice
 * frames instead of AMBE+2 (core/codec2_dmr.h). The air interface, the link
 * layer, the RF stage and the channel settings are those of OpMode_DMR, so
 * only another DMR2 radio decodes the voice. Calls carry CODEC2_DMR_FID in
 * their link control, so that receivers can tell them from AMBE+2 ones.
 */
class OpMode_DMR2 : public OpMode_DMR
{
public:
    /**
     * Constructor.
     */
    OpMode_DMR2();

    /**
     * Destructor.
     */
    ~OpMode_DMR2();

    /**
     * @return OPMODE_DMR2.
     */
    virtual opmode getID() override
    {
        return OPMODE_DMR2;
    }

protected:
    /**
     * @param rxFid: feature set ID of the received call.
     * @return true for a DMR2 call only.
     */
    virtual bool isOwnVoice(const uint8_t rxFid) const override;
};

#endif // OPMODE_DMR2_H
