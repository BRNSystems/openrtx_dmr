/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NXDN_DEMODULATOR_H
#define NXDN_DEMODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/SymbolClock.hpp"
#include "core/SymbolSync.hpp"
#include "core/fir.hpp"
#include "protocols/NXDN/Constants.hpp"

namespace NXDN
{

/**
 * Demodulator of NXDN: 4-level FSK out of the discriminator at 24 kHz, as
 * frames of symbols. Either polarity is received, and a DC offset, that is a
 * frequency error, is taken out by means of the frame sync word.
 */
class Demodulator
{
public:
    /**
     * Constructor.
     *
     * @param rate: symbol rate to receive.
     */
    explicit Demodulator(const Rate rate);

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
     * @return true if a new frame is ready, to be read before the next
     * sample.
     */
    bool sample(const int16_t raw);

    /**
     * @return the last frame.
     */
    softFrame_t &frame();

    /**
     * @return true while frames follow one another.
     */
    bool isLocked() const;

    /**
     * @return true while a frame is being received, which after a single
     * sync word may be noise.
     */
    bool isReceiving() const;

private:
    using sync_t = SymbolSync<FSW_SYMBOLS, 5>;

    /**
     * Start a frame at the peak just found.
     *
     * @param newest: the newest filtered sample.
     */
    void lock(const float newest);

    /**
     * Look for the sync word of the next frame around its place.
     */
    void checkSync(const float value);

    static constexpr float SPS = 5.0f;        ///< Samples per symbol.
    static constexpr float THRESHOLD = 0.82f; ///< Quality of a sync word.
    static constexpr uint8_t MAX_MISSED = 5;  ///< N7, table 5.9-3.
    static constexpr size_t SEARCHING = FRAME_SYMBOLS;

    softFrame_t symbols; ///< Frame being received.
    Fir<41> filter;      ///< Receive filter of the standard.
    sync_t sync;         ///< Frame sync word detector.
    SymbolClock clock;   ///< Place of the symbols.
    sync_t::Fit level;   ///< Level and offset of the symbols.
    float held;          ///< First sample of a pair, at 4800 bit/s.
    size_t index;        ///< Next symbol, SEARCHING without a frame.
    uint8_t missed;      ///< Sync words missed in a row.
    bool confirmed;      ///< Two sync words in a row were found.
    bool window;         ///< The next sync word is due.
    bool halve;          ///< Average pairs of samples.
    bool second;         ///< The next sample is the second of a pair.
};

} // namespace NXDN

#endif // NXDN_DEMODULATOR_H
