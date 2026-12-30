/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSK_FRAME_SYNC_H
#define MSK_FRAME_SYNC_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "protocols/data/MskDemodulator.hpp"

/**
 * Second half of the MSK receiver: finds a sync word in the output of a
 * demodulator by correlation, takes the phase and the bit clock from it and
 * reads the bits after it. All bits are running XORs of the bits of 1800 Hz,
 * beginning with the sync word.
 */
class MskFrameSync
{
public:
    static constexpr size_t SYNC_MAX = 40;     ///< Bits of a sync word.
    static constexpr size_t PAYLOAD_MAX = 112; ///< Bits after it.

    /**
     * Constructor.
     *
     * @param sync: sync word as running XORs, the last bit lowest.
     * @param syncBits: its length, at most SYNC_MAX.
     * @param payloadBits: bits to read after it, at most PAYLOAD_MAX.
     */
    MskFrameSync(const uint64_t sync, const uint8_t syncBits,
                 const uint8_t payloadBits);

    /**
     * Destructor.
     */
    ~MskFrameSync();

    /**
     * Look at the newest output of the demodulator; after each update of it.
     *
     * @param demodulator: always the same one.
     * @return true if a frame is complete, see data().
     */
    bool update(const MskDemodulator &demodulator);

    /**
     * @return the bits of the last frame, the first one in the highest bit
     * of the first byte. Valid until the next update().
     */
    const std::array<uint8_t, PAYLOAD_MAX / 8> &data() const
    {
        return payload;
    }

private:
    /**
     * Correlate the last bits with the sync word.
     *
     * @param re: filled with the sum, in phase.
     * @param im: filled with the sum, in quadrature.
     * @return how alike they are, 0 to 1.
     */
    float correlate(const MskDemodulator &demodulator, float *re,
                    float *im) const;

    /**
     * Read the next bit, if it is there already.
     *
     * @return true if it was the last one.
     */
    bool readBit(const MskDemodulator &demodulator);

    /// Likeness of a sync word. An undisturbed one has 0.83, its bits spill
    /// into the other quadrature; noise has one over the number of bits.
    static constexpr float THRESHOLD = 0.4f;
    static constexpr float TRACKING = 0.08f; ///< Weight of a bit.
    static constexpr uint8_t SEARCH = 6;     ///< Samples to a better match.

    enum class State : uint8_t {
        HUNTING,  ///< No sync word yet.
        CHOOSING, ///< One found, the next samples may match better.
        READING,  ///< Bits of the payload.
    };

    std::array<uint8_t, PAYLOAD_MAX / 8> payload;
    std::array<uint16_t, SYNC_MAX> age; ///< Samples from a bit to the last.
    const uint64_t sync;
    const uint8_t syncBits;
    const uint8_t payloadBits;
    State state;
    uint8_t bit;     ///< Next bit of the payload.
    uint32_t syncAt; ///< Time of the last bit of the sync word.
    float best;      ///< Likeness then.
    float phaseRe;   ///< Direction of a 1.
    float phaseIm;
};

#endif // MSK_FRAME_SYNC_H
