/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef YSF_DEMODULATOR_H
#define YSF_DEMODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

// Synchronizer.hpp uses std::abs without including it
#include <cstdlib>
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "core/dsp.h"
#include "core/fir.hpp"
#include "core/iir.hpp"
#include "hwconfig.h"
#include "protocols/M17/ClockRecovery.hpp"
#include "protocols/M17/Correlator.hpp"
#include "protocols/M17/DevEstimator.hpp"
#include "protocols/M17/Synchronizer.hpp"
#include "protocols/YSF/Constants.hpp"
#include "protocols/YSF/DSP.hpp"
#include <array>
#include <cstdint>
#include <memory>

namespace YSF
{

/**
 * C4FM demodulator of System Fusion, on the discriminator samples. It finds
 * the sync word, then samples the symbols of each frame at the recovered
 * timing, checking the sync word of every frame to keep its lock. The
 * building blocks are those of the M17 demodulator.
 */
class Demodulator
{
public:
    /**
     * Constructor.
     */
    Demodulator();

    /**
     * Destructor.
     */
    ~Demodulator();

    /**
     * Allocate the buffers and reset the state.
     */
    void init();

    /**
     * Stop sampling and free the buffers.
     */
    void terminate();

    /**
     * Start sampling the discriminator.
     */
    void startBasebandSampling();

    /**
     * Stop sampling the discriminator.
     */
    void stopBasebandSampling();

    /**
     * Receive the radio's own FM demodulator output at 8 kHz, through
     * sample8k(), rather than the 24 kHz baseband, with CONFIG_YSF_CHIP.
     * Set before init(), it holds until terminate().
     *
     * @param chip: true for the radio's demodulator.
     */
    void setChipPath(const bool chip);

    /**
     * Set the gain of sample8k(), UPSAMPLE_8K until set: the zero stuffing
     * divides the level by UPSAMPLE_8K.
     *
     * @param gain: gain, 1 to 7.
     */
    void setChipGain(const uint8_t gain);

    /**
     * Process the samples of the last half buffer.
     *
     * @param invertPhase: invert the baseband first.
     * @return true if a new frame is ready.
     */
    bool update(const bool invertPhase = false);

    /**
     * Process one baseband sample.
     *
     * @param rawSample: discriminator sample.
     * @param invertPhase: invert it first.
     * @return true if a new frame is ready, not yet read with frame().
     */
    bool sample(const int16_t rawSample, const bool invertPhase = false);

    /**
     * Process one baseband sample taken at 8 kHz, a third of the
     * demodulator rate: the sample and two zeros go through sample(), whose
     * RRC filter removes the images above 4 kHz.
     *
     * @param rawSample: discriminator sample, at 8 kHz.
     * @param invertPhase: invert it first.
     * @return true if a new frame is ready, not yet read with frame().
     */
    bool sample8k(const int16_t rawSample, const bool invertPhase = false);

    /**
     * @return the last frame received, starting with its sync word.
     */
    const frame_t &frame();

    /**
     * @return true while locked on a System Fusion signal.
     */
    bool isLocked() const;

private:
    /**
     * Reset the state, for a new acquisition.
     */
    void reset();

    /**
     * Search for the sync word.
     */
    void unlockedState();

    /**
     * Read the sync word just found, to confirm it.
     */
    void syncedState();

    /**
     * Sample the symbols of the frame.
     */
    void lockedState(const int16_t sample);

    /**
     * Check the sync word of the frame just completed, to keep the lock.
     */
    void syncUpdateState();

    /**
     * Append the symbol of a sample to the frame being received.
     */
    void quantize(const int16_t sample);

    /**
     * @return the bit errors of the sync word at the start of a frame.
     */
    static size_t syncErrors(const frame_t &frame);

    static constexpr size_t RX_SAMPLE_RATE = 24000;
    static constexpr size_t SAMPLES_PER_SYMBOL = RX_SAMPLE_RATE / SYMBOL_RATE;
    static constexpr size_t BUF_SAMPLES = (FRAME_SYMBOLS / 2)
                                        * SAMPLES_PER_SYMBOL;
    static constexpr size_t SYNC_ERRORS = 3; ///< Accepted in a sync word.
    static constexpr size_t UPSAMPLE_8K = RX_SAMPLE_RATE / 8000;

    static constexpr size_t BASEBAND_SIZE = 2 * BUF_SAMPLES;

    /*
     * Baseband input stream through the radio's modem: its own FM
     * demodulator output at 8 kHz, in halves of CONFIG_BASEBAND_RX_HALF
     * samples, the target's block size, each sample through sample8k().
     */
#ifdef CONFIG_YSF_CHIP
    static constexpr size_t CHIP_RATE = 8000;
    static constexpr size_t CHIP_SIZE = 2 * CONFIG_BASEBAND_RX_HALF;
#endif
    static constexpr uint8_t VERIFIED_SYNCS = 5;

    /**
     * States of the demodulator.
     */
    enum class DemodState {
        INIT,        ///< Letting the filters settle.
        UNLOCKED,    ///< Searching for the sync word.
        SYNCED,      ///< Sync word found, to confirm.
        LOCKED,      ///< Receiving a frame.
        SYNC_UPDATE, ///< Checking the sync word of a frame.
    };

    /**
     * Low-pass filter of the signal magnitude, for the correlation
     * threshold, as in the M17 demodulator.
     */
    static constexpr std::array<float, 3> SF_NUM = {
        4.24433681e-05f,
        8.48867363e-05f,
        4.24433681e-05f,
    };
    static constexpr std::array<float, 3> SF_DEN = {
        1.0f,
        -1.98148851f,
        0.98165828f,
    };

    std::unique_ptr<int16_t[]> basebandBuffer; ///< Sampling double buffer.
    std::unique_ptr<frame_t> demodFrame;       ///< Frame being received.
    std::unique_ptr<frame_t> readyFrame;       ///< Last frame received.
    streamId basebandId;                       ///< Input stream.
    pathId basebandPath;                       ///< Input path.
    DemodState demodState;                     ///< Current state.
    uint32_t initCount;     ///< Samples left before searching.
    uint32_t sampleIndex;   ///< Sample within a symbol.
    uint32_t samplingPoint; ///< Sample of each symbol taken.
    uint16_t frameIndex;    ///< Symbols of the frame received.
    uint8_t missedSyncs;    ///< Missed syncs left before the lock is lost.
    float corrThreshold;    ///< Mean signal magnitude.
    bool newFrame;          ///< readyFrame not read yet.
    bool resetClockRec;     ///< Clock recovery reset pending.
    bool updateSampPoint;   ///< Sampling point update pending.
    struct dcBlock dcBlock; ///< DC removal filter.
    Fir<RRC_TAPS_24K.size()> rrc; ///< Matched filter.
    Iir<3> sampleFilter;          ///< Magnitude filter.
    DevEstimator devEstimator;    ///< Symbol levels.
    Correlator<SYNC_SYMBOLS, SAMPLES_PER_SYMBOL> correlator;
    Synchronizer<SYNC_SYMBOLS, SAMPLES_PER_SYMBOL> sync;
    uint8_t chipGain; ///< Gain of sample8k().
    bool chipPath;    ///< From the radio's modem.
    ClockRecovery<SAMPLES_PER_SYMBOL> clockRec;
};

} // namespace YSF

#endif // YSF_DEMODULATOR_H
