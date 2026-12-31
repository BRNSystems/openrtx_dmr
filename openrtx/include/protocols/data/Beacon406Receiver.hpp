/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BEACON406_RECEIVER_H
#define BEACON406_RECEIVER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "protocols/data/BiphaseReceiver.hpp"
#include "protocols/data/beacon406.h"

/**
 * Receiver of 406 MHz distress beacons in the baseband of FM: the phase they
 * send is the sum of the frequency (docs/specs/beacon-406.md).
 */
class Beacon406Receiver
{
public:
    /**
     * Constructor.
     */
    Beacon406Receiver();

    /**
     * Destructor.
     */
    ~Beacon406Receiver();

    /**
     * Forget all.
     */
    void reset();

    /**
     * Take received samples.
     *
     * @param samples: baseband at 24 kHz.
     * @param count: number of samples.
     * @return true if a message is there, see message().
     */
    bool update(const int16_t *samples, const size_t count);

    /**
     * @return the last message.
     */
    const struct beacon406 &message() const
    {
        return last;
    }

    /**
     * @return true inside a message.
     */
    bool isLocked() const
    {
        return bits.isLocked();
    }

private:
    static constexpr size_t HALF_BIT = 30;  ///< Samples, 400 bit/s.
    static constexpr size_t LINE = 480;     ///< Samples of the mean.
    static constexpr size_t DECIMATION = 4; ///< To 15 samples a bit.
    static constexpr int32_t SCALE = 256;   ///< Of the sums, to 16 bits.

    /**
     * Take a sample.
     *
     * @return true with a message.
     */
    bool sample(const int16_t in);

    BiphaseReceiver bits;
    struct beacon406 last;
    int32_t newSum;  ///< Of the last half bit.
    int32_t oldSum;  ///< Of the half bit before.
    int32_t lineSum; ///< Of the whole line.
    int32_t twice;   ///< Sum of the newSum of the last half bit.
    uint16_t pos;    ///< Oldest sample of the line.
    uint8_t skipped; ///< Samples since the last one passed on.
    std::array<int16_t, LINE> line;
};

#endif // BEACON406_RECEIVER_H
