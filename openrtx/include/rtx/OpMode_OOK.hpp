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
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "protocols/data/OokReader.hpp"
#include "protocols/data/ook.h"
#include "protocols/data/ook_rx.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

/**
 * Keyed carriers: sends the fixed code of a preset on PTT, and with
 * CONFIG_OOK_RX receives remotes and sensors (docs/specs/ook-rx.md). Of
 * rolling codes only the kind is shown; they cannot be stored or sent.
 */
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
    static constexpr size_t BLOCK_SAMPLES = 480; ///< 20 ms.

    /**
     * What the receiver needs, on the heap.
     */
    struct Receiver {
        OokReader reader;
        struct ookCollector collector;
        std::array<int16_t, BLOCK_SAMPLES / 2> times;
        std::array<stream_sample_t, 2 * BLOCK_SAMPLES> buffer;
    };

    /**
     * Allocate the receiver and start the baseband stream, if they are not
     * there.
     *
     * @return true if it runs.
     */
    bool startRx();

    /**
     * Stop the baseband stream.
     */
    void stopRx();

    /**
     * Stop receiving and free the memory.
     */
    void closeRx();

    /**
     * Receive for one step, or wait for one if there is nothing to receive.
     */
    void receive(const rtxStatus_t *status);

    /**
     * Read the frames of a block from its times.
     */
    void readFrames(const rtxStatus_t *status, const size_t count);

    bool startTx(const freq_t txFrequency);
    void stopTx();

    std::unique_ptr<struct ook_pulse[]> pulses;
    std::unique_ptr<Receiver> receiver;
    size_t pulseCount;
    long long carrierReadyAt;
    streamId rxStream;
    pathId rxPath;
    bool transmitting;
    bool carrierPending;
    bool waitPttRelease;
};

#endif // OPMODE_OOK_H
