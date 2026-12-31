/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSTAR_DEMODULATOR_H
#define DSTAR_DEMODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/SymbolClock.hpp"
#include "core/SymbolSync.hpp"
#include "core/fir.hpp"
#include "protocols/DSTAR/Constants.hpp"

namespace DSTAR
{

/**
 * Demodulator of D-STAR: GMSK of 4800 bit/s out of the discriminator at
 * 24 kHz, as headers and frames. Either polarity is received, and a DC
 * offset, that is a frequency error, is taken out by means of the sync words.
 * A transmission already on the air is joined at its next data sync.
 */
class Demodulator
{
public:
    /**
     * What a sample brought.
     */
    enum class Event : uint8_t {
        NONE,   ///< Nothing.
        HEADER, ///< A header, see header().
        FRAME,  ///< A frame, see voice() and data().
        END,    ///< The sender ended its transmission.
        LOST,   ///< No sync any more.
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
     * The next header or frame is known to be good or not, from its check.
     *
     * @param good: false to wait for a data sync before frames count.
     */
    void setConfirmed(const bool good);

    /**
     * @return the bits of the last header.
     */
    softHeader_t &header();

    /**
     * @return voice of the last frame.
     */
    const voice_t &voice() const;

    /**
     * @return data of the last frame, scrambled as sent.
     */
    const data_t &data() const;

    /**
     * @return place of the last frame: 0 for the one whose data is the sync.
     */
    size_t place() const;

    /**
     * @return true if the last frame has data of the sender.
     */
    bool hasData() const;

    /**
     * @return true once a sync word came where it should, or a header was
     * good.
     */
    bool isLocked() const;

private:
    using sync_t = SymbolSync<SYNC_BITS, 5>;

    /**
     * What is being received.
     */
    enum class State : uint8_t {
        SEARCH, ///< Nothing.
        HEADER, ///< The bits of a header.
        FRAMES, ///< Voice and data.
    };

    /**
     * Look for the start of a transmission, or for a data sync.
     */
    void search(const float value);

    /**
     * Take a bit.
     */
    Event takeBit(const int8_t soft);

    /**
     * Take the last bit of a frame.
     */
    Event endFrame();

    /**
     * Put the clock and the level right where a data sync has just ended.
     */
    void follow(const float value);

    static constexpr float SPS = 5.0f;        ///< Samples per bit.
    static constexpr float THRESHOLD = 0.72f; ///< Quality of a sync word.
    static constexpr uint8_t MAX_MISSED = 3;  ///< Data syncs missed in a row.
    static constexpr int MAX_SYNC_ERRORS = 4; ///< Wrong bits in a data sync.
    static constexpr int MAX_LAST_ERRORS = 5; ///< Wrong bits in an end.

    softHeader_t headerBits;                  ///< Header being received.
    Fir<21> filter;                           ///< Receive filter.
    sync_t frameSync;                         ///< Detector of the start.
    sync_t dataSync;                          ///< Detector of the data sync.
    SymbolClock clock;                        ///< Place of the bits.
    sync_t::Fit level;                        ///< Level and offset of the bits.
    uint64_t lastBits;                        ///< Newest bit in bit 0.
    voice_t voiceBytes;                       ///< Voice being received.
    data_t dataBytes;                         ///< Data being received.
    size_t index;                             ///< Next bit.
    size_t next;    ///< Place of the frame being received.
    size_t last;    ///< Place of the last one.
    State state;    ///< What is being received.
    uint8_t missed; ///< Data syncs missed in a row.
    bool confirmed; ///< It is a transmission.
    bool window;    ///< The peak of a data sync is due.
};

} // namespace DSTAR

#endif // DSTAR_DEMODULATOR_H
