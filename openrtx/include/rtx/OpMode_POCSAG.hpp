/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_POCSAG_H
#define OPMODE_POCSAG_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "protocols/data/pocsag.h"
#include "protocols/data/pocsag_modulator.h"
#include "OpMode.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>

/** POCSAG one-shot text transmitter over the MCU-to-radio baseband path. */
class OpMode_POCSAG : public OpMode
{
public:
    OpMode_POCSAG();
    ~OpMode_POCSAG() override;

    void enable() override;
    void disable() override;
    void update(rtxStatus_t *const status, const bool newCfg) override;

    opmode getID() override
    {
        return OPMODE_POCSAG;
    }

private:
    /**
     * Start sending the POCSAG mode's page, as set up in the settings, or the
     * messenger's.
     *
     * @param messenger: send the messenger's page, state.messengerText.
     * @return true if the transmission started.
     */
    bool startTx(const bool messenger);
    void updateTx(rtxStatus_t *const status);
    void stopTx();
    void finishTx(rtxStatus_t *const status);
#ifdef CONFIG_DATA_RX
    bool startRx();
    void updateRx(rtxStatus_t *const status);
    void stopRx();
#endif

    static constexpr size_t TX_BLOCK_SAMPLES = 960U;
    static constexpr size_t TX_BUFFER_SAMPLES = 2U * TX_BLOCK_SAMPLES;
    static constexpr uint32_t TX_SAMPLE_RATE = 48000U;

    struct pocsag_modulator modulator;
    std::unique_ptr<uint8_t[]> frame;
    std::unique_ptr<stream_sample_t[]> sampleBuffer;
    streamId txStream;
    pathId txPath;
    uint8_t flushBlocks;
    bool txRunning;
    bool messengerTx;
    bool encoderFinished;
    bool waitPttRelease;
#ifdef CONFIG_DATA_RX
    struct pocsag_demodulator demodulator;
    std::unique_ptr<stream_sample_t[]> rxBuffer;
    streamId rxStream;
    pathId rxPath;
#endif
};

#endif // OPMODE_POCSAG_H