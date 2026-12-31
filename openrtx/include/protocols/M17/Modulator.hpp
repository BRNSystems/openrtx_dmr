/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MODULATOR_H
#define MODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_stream.h"
#include "core/SymbolStream.hpp"
#include "core/low_shelf.hpp"
#include "protocols/M17/PwmCompensator.hpp"
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/DSP.hpp"
#include "protocols/M17/FastShaper.hpp"
#include "core/audio_path.h"
#include "hwconfig.h"
#include <cstdint>
#include <memory>
#include <array>

namespace M17
{

/**
 * Modulator device for M17 protocol. With CONFIG_M17_CHIP the symbols can go
 * unshaped to the radio's own modem, through a SymbolStream, instead of as
 * 48 kHz baseband.
 */
class Modulator
{
public:

    /**
     * Constructor.
     */
    Modulator();

    /**
     * Destructor.
     */
    ~Modulator();

    /**
     * Allocate buffers for baseband audio generation and initialise modulator.
     */
    void init();

    /**
     * Send the symbols to the radio's own modem rather than as baseband,
     * with CONFIG_M17_CHIP. Set before init(), it holds until terminate().
     *
     * @param chip: true for the radio's modem.
     */
    void setChipPath(const bool chip);

    /**
     * Set the deviation of the outer symbols of the baseband, which is
     * DEVIATION_HZ until set. Through the radio's modem the radio driver
     * sets it instead.
     *
     * @param hz: outer symbol deviation, Hz.
     */
    void setDeviation(const uint16_t hz);

    /**
     * Forcefully shutdown modulator and deallocate data buffers.
     */
    void terminate();

    /**
     * Start the modulator.
     *
     * @return true if the modulator has been successfully started.
     */
    bool start();

    /**
     * Send the transmission preamble: alternating +3 and -3 symbols before
     * an LSF, -3 and +3 before BERT frames.
     *
     * @param bert: true for the preamble of a BERT transmission.
     * @param frames: length, in frames of 40 ms.
     */
    void sendPreamble(const bool bert = false,
                      const size_t frames = PREAMBLE_FRAMES);

    /**
     * Generate and transmit the baseband signal obtained by 4FSK modulation of
     * a given block of data.
     *
     * @param frame: M17 frame to be sent.
     * @param isLast: flag signalling that current block is the last one being
     * transmitted.
     */
    void sendFrame(const frame_t& frame);

    /**
     * Send a packet frame of a fast format (docs/specs/m17-fast.md): the
     * packet sync word, and the symbols the shaper was given with load().
     * Not through the radio's modem.
     */
    void sendFastFrame();

    /**
     * Add the pulses of fast packet frames to the baseband.
     *
     * @param shaper: where they come from, nullptr for none. It must last
     * until this is called again.
     */
    void setFastShaper(FastShaper *shaper);

    /**
     * Terminate baseband transmission.
     */
    void stop();

    /**
     * Invert baseband signal phase before output.
     *
     * @param status: if set to true signal phase is inverted.
     */
    void invertPhase(const bool status);

private:

    /**
     * Generate baseband stream from symbol stream.
     */
    void symbolsToBaseband();

    /**
     * Emit the baseband stream towards the output stage, platform dependent.
     */
    void sendBaseband();

    /**
     * Send the symbol buffer: as baseband, or to the radio's modem.
     */
    void sendSymbols();

    static constexpr size_t PREAMBLE_FRAMES    = 4;       ///< 160 ms.
    static constexpr size_t TX_SAMPLE_RATE     = 48000;
    static constexpr size_t SAMPLES_PER_SYMBOL = TX_SAMPLE_RATE / SYMBOL_RATE;
    static constexpr size_t FRAME_SAMPLES      = FRAME_SYMBOLS * SAMPLES_PER_SYMBOL;

    static constexpr float  RRC_GAIN          = 23000.0f;  ///< For DEVIATION_HZ.
    static constexpr float  RRC_OFFSET        = 0.0f;
    static constexpr uint16_t DEVIATION_HZ    = 2400;      ///< Outer symbols.

    FastShaper *fastShaper;       ///< Of the fast packet frames, or nullptr.
    std::array< int8_t, FRAME_SYMBOLS > symbols;
    std::unique_ptr< int16_t[] > baseband_buffer;  ///< Buffer for baseband audio handling.
    std::unique_ptr< RrcFilter48k > rrcFilter;     ///< Pulse shaping, while initialized.
    stream_sample_t              *idleBuffer;      ///< Half baseband buffer, free for processing.
    streamId                     outStream;        ///< Baseband output stream ID.
    pathId                       outPath;          ///< Baseband output path ID.
    bool                         txRunning;        ///< Transmission running.
    float                        rrcGain;          ///< Symbol to baseband gain.
    bool                         invPhase;        ///< Invert signal phase
    bool                         chipPath;         ///< Through the radio's modem.

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    PwmCompensator pwmComp;
    #endif
    #ifdef CONFIG_TX_LOW_SHELF
    LowShelf lowShelf{CONFIG_TX_LOW_SHELF_EXCESS, CONFIG_TX_LOW_SHELF_HZ,
                      TX_SAMPLE_RATE};
    #endif

    #ifdef CONFIG_M17_CHIP
    SymbolStream symbolOut;   ///< Symbols to the radio's own modem.
    #endif
};

} /* M17 */

#endif /* MODULATOR_H */
