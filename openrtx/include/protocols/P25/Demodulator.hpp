/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef P25_DEMODULATOR_H
#define P25_DEMODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/SymbolClock.hpp"
#include "core/SymbolSync.hpp"
#include "core/fir.hpp"
#include "protocols/P25/Nid.hpp"

namespace P25
{

/**
 * Demodulator of Project 25 phase 1: 4-level FM out of the discriminator at
 * 24 kHz, as data units. Either polarity is received, and a DC offset, that is
 * a frequency error, is taken out by means of the frame sync.
 */
class Demodulator
{
public:
    /**
     * What a sample brought.
     */
    enum class Event : uint8_t {
        NONE, ///< Nothing.
        UNIT, ///< A data unit, see nid() and unit().
        LOST, ///< No data unit for some time.
    };

    /**
     * Constructor.
     */
    Demodulator();

    /**
     * Destructor.
     */
    ~Demodulator();

    /**
     * Forget the signal.
     */
    void reset();

    /**
     * Take a sample.
     *
     * @param raw: discriminator sample at 24 kHz.
     * @return what is ready, to be read before the next sample.
     */
    Event sample(const int16_t raw);

    /**
     * @return network identifier of the last data unit.
     */
    const Nid &nid() const;

    /**
     * @return symbols of the last voice unit, without the status symbols, the
     * frame sync first. Other units have only their identifier.
     */
    const softUnit_t &unit() const;

    /**
     * @return true while data units follow one another.
     */
    bool isLocked() const;

private:
    using sync_t = SymbolSync<SYNC_SYMBOLS, 5>;

    /**
     * Take a symbol of a data unit.
     *
     * @return true if the unit is ready.
     */
    bool takeSymbol(const float symbol);

    /**
     * Read the network identifier.
     *
     * @return true if the unit is ready: there is nothing to read after it.
     */
    bool readNid();

    static constexpr float SPS = 5.0f;            ///< Samples per symbol.
    static constexpr float THRESHOLD = 0.80f;     ///< Quality of a frame sync.
    static constexpr size_t SEARCHING = SIZE_MAX;
    static constexpr uint32_t LOST_AFTER = 10800; ///< 2.5 voice units.

    softUnit_t symbols;                           ///< Data unit being received.
    Fir<31> filter;                               ///< Receive filter.
    sync_t sync;                                  ///< Frame sync detector.
    SymbolClock clock;                            ///< Place of the symbols.
    sync_t::Fit level; ///< Level and offset of the symbols.
    Nid identifier;    ///< Of the unit.
    uint32_t silence;  ///< Samples since the last unit.
    size_t index;      ///< Next symbol, SEARCHING without a unit.
    bool locked;       ///< There was a unit not long ago.
};

} // namespace P25

#endif // P25_DEMODULATOR_H
