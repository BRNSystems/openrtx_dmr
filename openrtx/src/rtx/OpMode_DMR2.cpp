/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/codec2_dmr.h"
#include "rtx/OpMode_DMR2.hpp"

OpMode_DMR2::OpMode_DMR2() : OpMode_DMR(&codec2Dmr_ops, CODEC2_DMR_FID)
{
}

OpMode_DMR2::~OpMode_DMR2()
{
}

bool OpMode_DMR2::isOwnVoice(const uint8_t rxFid) const
{
    return rxFid == CODEC2_DMR_FID;
}
