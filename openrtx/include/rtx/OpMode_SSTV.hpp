/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_SSTV_H
#define OPMODE_SSTV_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "protocols/data/sstv.h"

#include <memory>

class OpMode_SSTV : public OpMode
{
public:
    OpMode_SSTV();
    ~OpMode_SSTV() override;

    void enable() override;
    void disable() override;
    void update(rtxStatus_t *const status, const bool newCfg) override;

    opmode getID() override
    {
        return OPMODE_SSTV;
    }

private:
    bool startTx();
    void updateTx(rtxStatus_t *const status);
    void stopTx();

    static constexpr uint16_t SOURCE_WIDTH = 160U;
    static constexpr uint16_t SOURCE_HEIGHT = 128U;
    static constexpr size_t TX_BLOCK_SAMPLES = 960U;
    static constexpr size_t TX_BUFFER_SAMPLES = 2U * TX_BLOCK_SAMPLES;
    static constexpr uint32_t TX_SAMPLE_RATE = 48000U;

    struct sstv_encoder encoder;
    std::unique_ptr<uint8_t[]> image;
    std::unique_ptr<stream_sample_t[]> sampleBuffer;
    streamId txStream;
    pathId txPath;
    uint8_t flushBlocks;
    bool txRunning;
    bool encoderFinished;
    bool waitPttRelease;
};

#endif // OPMODE_SSTV_H