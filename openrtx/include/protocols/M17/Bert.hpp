/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_BERT_H
#define M17_BERT_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>
#include <cstddef>
#include "protocols/M17/Datatypes.hpp"
#include "protocols/M17/Prbs.hpp"

namespace M17
{

/**
 * Bit error rate test of the M17 specification: the PRBS9 pattern of the
 * BERT frames, generated for a transmission and checked on reception. The
 * sequence runs on from one frame to the next, 197 bits a frame.
 */
class Bert
{
public:
    /**
     * Constructor.
     */
    Bert();

    /**
     * Destructor.
     */
    ~Bert();

    /**
     * Start the generated sequence again and clear the checker: its lock
     * and its counters.
     */
    void reset();

    /**
     * Fill a BERT frame with the next 197 bits of the sequence; the three
     * bits left in the last byte are zero.
     *
     * @param frame: destination.
     */
    void generate(bert_t &frame);

    /**
     * Check a received BERT frame. Until the checker is locked on the
     * sequence the bits only lock it; then each bit is counted, as an error
     * when it differs. A frame with more than a quarter of its bits wrong
     * is not counted and the checker locks again, as after a lost frame.
     *
     * @param frame: BERT frame, after the FEC.
     * @param corrected: bits the FEC corrected in it.
     */
    void check(const bert_t &frame, const uint16_t corrected);

    /**
     * @return true while the checker is locked on the sequence.
     */
    bool locked() const
    {
        return rxLocked;
    }

    /**
     * @return bits checked since the last reset.
     */
    uint32_t bits() const
    {
        return bitCount;
    }

    /**
     * @return bits found wrong since the last reset.
     */
    uint32_t errors() const
    {
        return errorCount;
    }

    /**
     * @return bits the FEC corrected in the frames counted.
     */
    uint32_t corrected() const
    {
        return correctedCount;
    }

    /**
     * @return frames received since the last reset, counted or not.
     */
    uint32_t frames() const
    {
        return frameCount;
    }

    static constexpr size_t BITS = 197; ///< Pattern bits in a frame.

private:
    /// Wrong bits in a frame above which the checker locks again.
    static constexpr size_t RESYNC_ERRORS = BITS / 4;

    PRBS9 tx;                ///< Generator of the transmitted pattern.
    PRBS9 rx;                ///< Checker of the received pattern.
    uint32_t bitCount;       ///< Bits checked.
    uint32_t errorCount;     ///< Bits wrong.
    uint32_t correctedCount; ///< Bits corrected by the FEC.
    uint32_t frameCount;     ///< Frames received.
    bool rxLocked;           ///< Checker locked.
};

} // namespace M17

#endif // M17_BERT_H
