/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSC_DECODER_H
#define DSC_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "protocols/data/ToneSlicer.hpp"
#include "protocols/data/dsc.h"

/**
 * Receiver of digital selective calls and of ATIS in FM audio
 * (docs/specs/marine.md).
 */
class DscDecoder
{
public:
    /**
     * Constructor.
     *
     * @param dsc: look for digital selective calls.
     * @param atis: look for ATIS.
     */
    DscDecoder(const bool dsc, const bool atis);

    /**
     * Destructor.
     */
    ~DscDecoder();

    /**
     * Take received samples.
     *
     * @param samples: audio at 8 kHz.
     * @param count: number of samples.
     * @return true if a new call is there, see call().
     */
    bool update(const int16_t *samples, const size_t count);

    /**
     * @return the last call.
     */
    const struct dscCall &call() const
    {
        return last;
    }

private:
    static constexpr float BIT_SAMPLES = ToneSlicer::SAMPLE_RATE / 1200.0f;
    static constexpr float MARK_HZ = 1300.0f;      ///< Y, a 1.
    static constexpr float SPACE_HZ = 2100.0f;     ///< B, a 0.
    static constexpr uint8_t WINDOW = 7;           ///< Samples of the filters.
    static constexpr uint8_t PHASING_FIRST = 125;  ///< In the DX positions.
    static constexpr uint8_t PHASING_SECOND = 104; ///< Last RX one: 104 to 111.
    static constexpr size_t PHASING_SYMBOLS = 16;  ///< The whole sequence.
    static constexpr size_t PHASING_ENOUGH = 3;    ///< Right ones needed.
    static constexpr size_t DATA_START = 12;       ///< Place of the first data.
    static constexpr size_t SPREAD = 5;            ///< Symbols to the copy.
    static constexpr uint8_t BAD_MAX = 6; ///< One after the other: noise.
    static constexpr uint32_t AGAIN = 60 * 1200; ///< Bits, the same call.
    static constexpr size_t RECENT = PHASING_SYMBOLS * DSC_SYMBOL_BITS;

    /**
     * Take a bit.
     *
     * @return true with a new call.
     */
    bool takeBit(const bool bit);

    /**
     * Look for the phasing sequence, ending with the newest symbol.
     *
     * @return true if it is there; place is set to that of the next symbol.
     */
    bool findPhasing();

    /**
     * Put a symbol where it belongs.
     *
     * @param at: its place in the sequence.
     */
    void store(const size_t at, const uint8_t symbol);

    /**
     * Take the next symbol of a sequence.
     *
     * @return true with a new call.
     */
    bool takeSymbol(const uint8_t symbol);

    /**
     * Read the call once it is complete.
     *
     * @param count: symbols received in both copies.
     * @return true if it is new.
     */
    bool finish(const size_t count);

    ToneSlicer slicer;
    struct dscCall last;
    uint32_t quiet;    ///< Bits since the last call.
    uint32_t lastHash; ///< Of the last call.
    uint16_t shift;    ///< Last bits, the newest lowest.
    size_t place;      ///< Of the next symbol in the sequence.
    size_t recentPos;  ///< Oldest entry of recent.
    uint8_t bits;      ///< Bits of the next symbol.
    uint8_t bad;       ///< Wrong symbols one after the other.
    bool receiving;    ///< Inside a sequence.
    const bool dscOn;
    const bool atisOn;
    std::array<uint8_t, RECENT> recent; ///< Symbols ending with each bit.
    std::array<uint8_t, DSC_CALL_MAX> first;
    std::array<uint8_t, DSC_CALL_MAX> second;
};

#endif // DSC_DECODER_H
