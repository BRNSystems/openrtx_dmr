/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef YSF_MODULATOR_H
#define YSF_MODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "core/fir.hpp"
#include "core/SymbolStream.hpp"
#include "hwconfig.h"
#include "core/low_shelf.hpp"
#include "protocols/M17/PwmCompensator.hpp"
#include "protocols/YSF/Constants.hpp"
#include "protocols/YSF/DSP.hpp"
#include <array>
#include <cstdint>
#include <memory>

namespace YSF
{

/**
 * C4FM modulator of System Fusion: 4FSK at 4800 symbols per second, root
 * raised cosine shaped, as baseband for the FM modulator. A frame is sent in
 * two halves of 50 ms, which keeps the double buffer at 9.6 kB. With
 * CONFIG_YSF_CHIP the symbols go unshaped to the radio's own modem, through
 * a SymbolStream, instead.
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
     * Allocate the baseband buffers.
     */
    void init();

    /**
     * Send the symbols to the radio's own modem rather than as baseband,
     * with CONFIG_YSF_CHIP. Set before init(), it holds until terminate().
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
     * Stop any transmission and free the buffers.
     */
    void terminate();

    /**
     * Open the baseband path towards the transmitter.
     *
     * @return true if the transmission started.
     */
    bool start();

    /**
     * Send a preamble of alternating outer symbols, as MMDVM sends before a
     * transmission.
     *
     * @param frames: its length, in frames of 100 ms.
     */
    void sendPreamble(const size_t frames);

    /**
     * Send a frame, waiting for the previous one to be sent.
     *
     * @param frame: frame to send.
     */
    void sendFrame(const frame_t &frame);

    /**
     * End the transmission, once the last frame is sent.
     */
    void stop();

    /**
     * Invert the baseband, for radios whose modulator inverts it.
     *
     * @param invert: true to invert.
     */
    void invertPhase(const bool invert);

private:
    /**
     * Shape the symbols of the half frame and hand them to the output
     * stream.
     */
    void sendHalf();

    static constexpr size_t TX_SAMPLE_RATE = 48000;
    static constexpr size_t SAMPLES_PER_SYMBOL = TX_SAMPLE_RATE / SYMBOL_RATE;
    static constexpr size_t HALF_SYMBOLS = FRAME_SYMBOLS / 2;
    static constexpr size_t HALF_SAMPLES = HALF_SYMBOLS * SAMPLES_PER_SYMBOL;

    /**
     * Gain from symbol to baseband: the M17 gain, for ±2.4 kHz, scaled for
     * ±2.7 kHz. System Fusion deviates by 1893/1362 the DMR deviation, the
     * ratio of the levels of MMDVM (YSFTX.cpp, DMRTX.cpp), which shape both
     * with the same filter: 1.39 × 1944 Hz. DEVIATION_HZ is the outer
     * symbol deviation RRC_GAIN gives.
     */
    static constexpr float RRC_GAIN = 23000.0f * 2700.0f / 2400.0f;
    static constexpr uint16_t DEVIATION_HZ = 2700;

    std::unique_ptr<int16_t[]> basebandBuffer; ///< Double buffer.
    std::array<int8_t, HALF_SYMBOLS> symbols;  ///< Half frame of symbols.
    stream_sample_t *idleBuffer;               ///< Half being filled.
    streamId outStream;                        ///< Baseband output stream.
    pathId outPath;                            ///< Baseband output path.
    InterpolatingFir<RRC_TAPS_48K.size(), SAMPLES_PER_SYMBOL>
        rrc;                                   ///< Shaping filter.
    float rrcGain;                             ///< Symbol to baseband gain.
    bool txRunning;                            ///< Transmission running.
    bool invPhase;                             ///< Invert the baseband.
    bool chipPath;                             ///< Through the modem.

#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    PwmCompensator pwmComp;
#endif
#ifdef CONFIG_TX_LOW_SHELF
    LowShelf lowShelf{CONFIG_TX_LOW_SHELF_EXCESS, CONFIG_TX_LOW_SHELF_HZ,
                      TX_SAMPLE_RATE};
#endif
#ifdef CONFIG_YSF_CHIP
    SymbolStream symbolOut; ///< Symbols to the radio's own modem.
#endif
};

} // namespace YSF

#endif // YSF_MODULATOR_H
