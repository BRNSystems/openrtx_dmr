/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_SONDE_H
#define OPMODE_SONDE_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "protocols/data/Beacon406Receiver.hpp"
#include "protocols/data/DfmReceiver.hpp"
#include "protocols/data/Rs41Demodulator.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

/**
 * Weather balloons, RS41 and DFM (docs/specs/radiosonde.md), and the distress
 * beacons just above their band (docs/specs/beacon-406.md): receive only.
 */
class OpMode_Sonde : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_Sonde();

    /**
     * Destructor.
     */
    ~OpMode_Sonde() override;

    /**
     * Allocate the receiver and the list of the sondes heard.
     */
    void enable() override;

    /**
     * Stop receiving and free the memory.
     */
    void disable() override;

    /**
     * Receive for one step.
     *
     * @param status: status of the rtx thread; a sonde heard goes in
     * aprsHeard, as a station.
     * @param newCfg: unused.
     */
    void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * @return OPMODE_SONDE.
     */
    opmode getID() override
    {
        return OPMODE_SONDE;
    }

private:
    static constexpr size_t BLOCK_SAMPLES = 480; ///< 20 ms.
    static constexpr uint32_t BEACON_AGAIN_MS = 10 * 60 * 1000;

    /**
     * What the receiver needs, on the heap.
     */
    struct Receiver {
        Rs41Demodulator demodulator;
        DfmReceiver dfm;
        Beacon406Receiver beacons;
        struct beacon406 lastBeacon; ///< Its id is empty before the first.
        uint32_t beaconTick;         ///< When its message was shown, ms.
        std::array<stream_sample_t, 2 * BLOCK_SAMPLES> buffer;
    };

    /**
     * Start the baseband stream if it does not run.
     *
     * @return true if it runs.
     */
    bool startRx();

    /**
     * Stop the baseband stream.
     */
    void stopRx();

    /**
     * Hand a frame to the lists of the UI and of the host link.
     */
    static void report(rtxStatus_t *const status, const struct sondeData &data);

    /**
     * Hand a beacon to the UI: a received message, once in BEACON_AGAIN_MS,
     * and a station.
     */
    void report(rtxStatus_t *const status, const struct beacon406 &beacon);

    /**
     * @return true for a beacon that was not heard within BEACON_AGAIN_MS.
     */
    bool isNew(const struct beacon406 &beacon);

    std::unique_ptr<Receiver> receiver;
    streamId rxStream;
    pathId rxPath;
};

#endif // OPMODE_SONDE_H
