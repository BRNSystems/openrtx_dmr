/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_FASTSHAPER_H
#define M17_FASTSHAPER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/M17/FastFormat.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace M17
{

/**
 * Root raised cosine pulses, roll-off 0.5, for the symbols of the fast packet
 * frames: makes the baseband from them, and finds them in a received one.
 */
class FastShaper
{
public:
    /// Samples of the 24 kHz baseband find() reads before the time it is given
    static constexpr size_t MARGIN = 24;
    /// Samples it reads in all: until the pulse of the last symbol ends.
    static constexpr size_t FRAME_SAMPLES = 1000;

    /**
     * Constructor.
     */
    FastShaper();

    /**
     * Destructor.
     */
    ~FastShaper();

    /**
     * Compute the pulse of a format, before load() or find().
     *
     * @param format: the format, one of FastFormat::get().
     */
    void setFormat(const FastFormat &format);

    /**
     * Forget the symbols sent, and the timing of those received.
     */
    void reset();

    /**
     * Give the symbols of the frame that begins with the next sample. Those
     * of the frame before it fade out meanwhile.
     *
     * @param symbols: symbols of the format set.
     */
    void load(const int8_t *symbols);

    /**
     * No more frames: what remains fades out.
     */
    void unload();

    /**
     * @return the next sample of the 48 kHz baseband, 1 being the peak of an
     * outer symbol.
     */
    float next();

    /**
     * Find the symbols of a received frame.
     *
     * @param baseband: FRAME_SAMPLES samples at 24 kHz, the first symbol of
     * the sync word MARGIN after the start.
     * @param symbols: filled with the symbols of the format set, 1 being the
     * lowest positive level.
     * @return false if there is no signal.
     */
    bool find(const int16_t *baseband, float *symbols);

private:
    /**
     * Take the symbols with a shift in time.
     *
     * @param baseband: as for find().
     * @param shift: in 1/PHASES of a sample.
     * @param symbols: filled.
     * @param every: only the first of so many symbols each time.
     * @return how far they are from the levels, squared, 1 being the lowest
     * positive level; negative if there is no signal.
     */
    float take(const int16_t *baseband, const int shift, float *symbols,
               const size_t every) const;

    static constexpr size_t DELAY = 40; ///< Of the filter of the sync word.
    static constexpr size_t REACH = 4;  ///< Symbols a pulse lasts, each way.
    static constexpr int PHASES = 8;    ///< Steps of a sample in reception.
    static constexpr size_t TX_TAPS = (REACH * 10) + 1;
    static constexpr size_t RX_TAPS = (REACH * 5 * PHASES) + 1;

    const FastFormat *format;
    std::array<float, TX_TAPS> txPulse; ///< Half of the pulse, at 48 kHz.
    std::array<float, RX_TAPS> rxPulse; ///< The same at 24 kHz * PHASES.
    /// Symbols of the frame sent and of the one before.
    std::array<std::array<int8_t, FastFormat::MAX_SYMBOLS>, 2> sent;
    std::array<bool, 2> loaded; ///< Whether they hold any.
    uint8_t current;            ///< Which one is sent.
    bool tracking;              ///< The time of the last frame is known.
    int8_t lastShift;           ///< It, as for take().
    uint16_t position;          ///< Samples since the start of its frame.
};

} // namespace M17

#endif // M17_FASTSHAPER_H
