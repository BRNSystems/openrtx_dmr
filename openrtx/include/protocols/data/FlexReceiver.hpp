/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FLEX_RECEIVER_H
#define FLEX_RECEIVER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "protocols/data/flex.h"

/**
 * Receiver of FLEX pagers in the baseband of FM, all four modes
 * (docs/specs/flex.md).
 *
 * The pages of a frame are there when it is over, and until the next one is.
 */
class FlexReceiver
{
public:
    /**
     * Constructor.
     */
    FlexReceiver();

    /**
     * Destructor.
     */
    ~FlexReceiver();

    /**
     * Forget all, as after a change of the frequency.
     */
    void reset();

    /**
     * Take received samples.
     *
     * @param samples: baseband at 24 kHz.
     * @param count: number of samples.
     */
    void update(const int16_t *samples, const size_t count);

    /**
     * Read the next page of the last frame.
     *
     * @param page: filled with the page.
     * @return false if there is no other.
     */
    bool nextPage(struct flexPage *page);

    /**
     * @return true while a frame is received.
     */
    bool isLocked() const
    {
        return state != HUNT;
    }

private:
    /// Part of the frame that is received.
    enum State : uint8_t {
        HUNT,   ///< Looking for the synchronisation.
        HEADER, ///< After it, up to the frame information.
        SYNC2,  ///< Second synchronisation, at the rate of the data.
        DATA,   ///< The blocks.
    };

    /**
     * A mode of the signal.
     */
    struct Mode {
        uint16_t code;   ///< In the synchronisation.
        bool fast;       ///< 3200 symbols a second, not 1600.
        bool fourLevels; ///< Two bits a symbol.
    };

    static constexpr size_t MODES = 4;
    static constexpr size_t PHASES = 4;
    static constexpr size_t SYMBOL = 15;        ///< Samples at 1600 a second.
    static constexpr size_t MEAN = 32 * SYMBOL; ///< Samples of the mean.
    static constexpr size_t BOX = 8;            ///< Samples of the filter.
    static constexpr int32_t ONE = 256;         ///< A sample in time.
    static constexpr int32_t HALF_SLOW = (SYMBOL * ONE) / 2;
    static constexpr int32_t HALF_FAST = HALF_SLOW / 2;
    static constexpr int32_t TIME_STEP = 8;        ///< Of the clock, a symbol.
    static constexpr int32_t FIRST_STEP = 48;      ///< The same in the header.
    static constexpr int32_t LEVEL_MIN = 16 * BOX; ///< Weaker is no signal.
    static constexpr int32_t LEVEL_SHIFT = 6;      ///< Speed of the levels.
    static constexpr int SYNC_ERRORS = 6;          ///< Of its 64 bits.
    static constexpr uint32_t MARKER = 0xA6C6AAAA;
    static constexpr size_t TAIL = 16;             ///< Bits after the code.
    static constexpr size_t HEADER_BITS = TAIL + 32;
    static constexpr size_t SYNC2_SLOW = 40;       ///< Symbols, 25 ms.
    static constexpr size_t BLOCK_BITS = 32 * FLEX_BLOCK_WORDS;
    static const std::array<Mode, MODES> TABLE;

    /**
     * Take a sample.
     */
    void sample(const int16_t in);

    /**
     * Look for the synchronisation.
     *
     * @param value: filtered sample.
     */
    void hunt(const int32_t value);

    /**
     * Move the clock and find the symbols.
     *
     * @param value: filtered sample.
     */
    void track(const int32_t value);

    /**
     * Take a symbol.
     *
     * @param value: filtered sample at its middle.
     */
    void symbol(const int32_t value);

    /**
     * Take a symbol before the data.
     */
    void headerSymbol(const int32_t value);

    /**
     * Start the data after the frame information.
     *
     * @return false if that is wrong.
     */
    bool startData();

    /**
     * Take a symbol of the data.
     */
    void dataSymbol(const int32_t value);

    /**
     * Correct the words of a received block.
     *
     * @return false if all had wrong bits: the signal is gone.
     */
    bool endBlock();

    /**
     * The frame is over, its pages can be read.
     */
    void endFrame();

    using Words = std::array<std::array<uint32_t, FLEX_WORDS>, PHASES>;

    std::array<Words, 2> frames;            ///< Received, and to be read.
    std::array<uint64_t, SYMBOL> registers; ///< Bits, for each time.
    std::array<struct flexCursor, PHASES> cursors;
    int32_t meanSum;                        ///< Of the samples in the line.
    int32_t centre;                         ///< Level of no deviation.
    int32_t level;      ///< Of the outer deviation, from the centre.
    int32_t before;     ///< Filtered sample before this one.
    int32_t lastSymbol; ///< Value of the symbol before.
    int32_t between;    ///< Value half way to this one.
    int32_t wait;       ///< Time to the next half symbol, in 1/ONE.
    int32_t highSum;    ///< Of the high symbols in the header.
    int32_t lowSum;     ///< Of the low ones.
    uint32_t info;      ///< Frame information word.
    uint16_t column;    ///< Bits of each phase, or symbols, by now.
    uint16_t meanPos;   ///< Oldest sample in the line.
    uint8_t highs;      ///< Symbols in highSum.
    uint8_t lows;       ///< Symbols in lowSum.
    uint8_t run;        ///< Samples in a row that fit.
    uint8_t mode;       ///< Index in TABLE.
    uint8_t receiving;  ///< Index in frames, the other one is read.
    uint8_t reading;    ///< Phase to be read, PHASES if none is left.
    State state;
    bool inverted;      ///< High and low are exchanged.
    bool half;          ///< The next time is between two symbols.
    bool odd;           ///< Second symbol of a pair, at 3200.
    std::array<int16_t, MEAN> line;
};

#endif // FLEX_RECEIVER_H
