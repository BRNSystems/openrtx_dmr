/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DFM_RECEIVER_H
#define DFM_RECEIVER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "protocols/data/BiphaseReceiver.hpp"
#include "protocols/data/dfm.h"

/**
 * Receiver of the DFM radiosondes in the baseband of FM
 * (docs/specs/radiosonde.md).
 */
class DfmReceiver
{
public:
    /**
     * Constructor.
     */
    DfmReceiver();

    /**
     * Destructor.
     */
    ~DfmReceiver();

    /**
     * Forget all, as after a change of the frequency.
     */
    void reset();

    /**
     * Take received samples.
     *
     * @param samples: baseband at 24 kHz.
     * @param count: number of samples.
     * @param data: filled with a report of the sonde.
     * @return true if there is one.
     */
    bool update(const int16_t *samples, const size_t count,
                struct sondeData *data);

    /**
     * @return true if a sonde was heard within the last seconds.
     */
    bool isLocked() const
    {
        return quiet < QUIET;
    }

private:
    static constexpr float BIT_SAMPLES = 24000.0f / 1250.0f;
    static constexpr size_t HALF_BIT = 10;       ///< Samples, rounded up.
    static constexpr size_t LINE = 2 * HALF_BIT; ///< Samples of a bit.
    static constexpr int32_t SCALE = 16;         ///< Of a sum, to 16 bits.
    static constexpr uint32_t QUIET = 24000;     ///< Longest gap, 1 s.
    static constexpr uint32_t GONE = 60 * 24000; ///< After it another sonde.

    /**
     * Take a sample.
     *
     * @return true with a report.
     */
    bool sample(const int16_t in, struct sondeData *data);

    BiphaseReceiver bits;
    struct dfmTracker tracker;
    int32_t newSum; ///< Of the last half bit.
    int32_t oldSum; ///< Of the half bit before.
    uint32_t quiet; ///< Samples since the last frame.
    uint8_t pos;    ///< Oldest sample of the line.
    std::array<int16_t, LINE> line;
};

#endif // DFM_RECEIVER_H
