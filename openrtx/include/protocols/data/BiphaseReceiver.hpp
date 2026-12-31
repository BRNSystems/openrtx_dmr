/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BIPHASE_RECEIVER_H
#define BIPHASE_RECEIVER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * Frames whose bits each have two halves of opposite level, the first one
 * telling the value: 406 MHz beacons and DFM radiosondes
 * (docs/specs/beacon-406.md, docs/specs/radiosonde.md). It finds a known
 * pattern of bits in any polarity, follows the clock of the sender, and
 * collects the bits after the pattern.
 *
 * Its input is the first half of the bit that ends with the sample, less the
 * second half: the caller makes it from its kind of modulation.
 */
class BiphaseReceiver
{
public:
    static constexpr size_t SYNC_MAX = 24;   ///< Longest pattern, bits.
    static constexpr size_t FRAME_MAX = 264; ///< Longest frame, bits.

    /**
     * What to look for.
     */
    struct Format {
        float bitSamples;   ///< Samples of a bit, up to 20.
        uint32_t sync;      ///< The pattern, its last bit lowest.
        uint8_t syncBits;   ///< Bits in it, at most SYNC_MAX.
        uint8_t tailBits;   ///< Last bits of it that may be inverted.
        uint16_t frameBits; ///< Bits after it, at most FRAME_MAX.
    };

    /**
     * Constructor.
     */
    explicit BiphaseReceiver(const struct Format &format);

    /**
     * Destructor.
     */
    ~BiphaseReceiver();

    /**
     * Forget all, to look for a pattern anew.
     */
    void reset();

    /**
     * Take a sample.
     *
     * @return true if a frame is complete, see frame().
     */
    bool update(const int16_t value);

    /**
     * @return bits of the last frame, the first one highest in the first
     * byte. Valid until the next sample.
     */
    const uint8_t *frame() const
    {
        return data.data();
    }

    /**
     * @return true if the tail of the pattern was inverted.
     */
    bool isTailInverted() const
    {
        return tailInverted;
    }

    /**
     * @return true inside a frame.
     */
    bool isLocked() const
    {
        return receiving;
    }

private:
    static constexpr size_t HISTORY = 384;    ///< Samples kept.
    static constexpr int32_t RIGHT_PARTS = 3; ///< Quality of the pattern
    static constexpr int32_t ALL_PARTS = 4;   ///< asked for: 3/4.
    static constexpr int32_t LEVEL_MIN = 16;  ///< Mean of a bit: not a carrier.
    static constexpr int32_t WEAK_PARTS = 4;  ///< Weak: a 4th of the mean.
    static constexpr size_t WEAK_ONE_OF = 16; ///< Weak bits allowed.
    static constexpr float HOLD = 0.625f; ///< Bits to wait for a better one.
    static constexpr float STEP = 0.033f; ///< Of the clock, bits.
    static constexpr size_t SIDE = 2;     ///< Samples to its two probes.

    /**
     * @param age: samples ago, 0 the newest.
     * @return the sample.
     */
    int32_t at(const size_t age) const
    {
        const size_t pos = (head > age) ? (head - age) : (head + HISTORY - age);
        return history[pos - 1];
    }

    /**
     * Check that all bits of a pattern found are about as strong: noise and
     * the start of a signal are not.
     *
     * @param all: sum of the strengths.
     */
    bool isEven(const bool bodyInverted, const bool tailInverted,
                const int32_t all) const;

    /**
     * Look for the pattern, its last bit ending with the newest sample.
     */
    void search();

    /**
     * Take the next bit once it is there.
     *
     * @return true if it was the last one.
     */
    bool receive();

    const struct Format format;
    int32_t best;      ///< Strongest pattern so far, 0 for none.
    int32_t slope;     ///< Of the last bit, which tells the clock error.
    float age;         ///< Of the next bit, samples; not there yet below 0.
    uint16_t head;     ///< One past the newest sample.
    uint16_t bits;     ///< Received of the frame.
    uint8_t waited;    ///< Samples since the best pattern.
    uint8_t lastBits;  ///< The newest lowest.
    bool receiving;    ///< In a frame.
    bool inverted;     ///< Polarity of the frame.
    bool tailInverted; ///< The tail had the other one.
    std::array<uint16_t, SYNC_MAX> ages; ///< Of the bits of the pattern.
    std::array<int16_t, HISTORY> history;
    std::array<uint8_t, FRAME_MAX / 8> data;
};

#endif // BIPHASE_RECEIVER_H
