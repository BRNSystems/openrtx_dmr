/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DEMODULATOR_H
#define DEMODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/iir.hpp"
#include <cstdint>
#include <cstddef>
#include <memory>
#include <array>
#include "core/dsp.h"
#include <cmath>
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "hwconfig.h"
#include "protocols/M17/Datatypes.hpp"
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/Correlator.hpp"
#include "protocols/M17/FastShaper.hpp"
#include "protocols/M17/Synchronizer.hpp"
#include "protocols/M17/DevEstimator.hpp"
#include "protocols/M17/DSP.hpp"
#include "protocols/M17/ClockRecovery.hpp"

namespace M17
{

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
     * Allocate buffers for baseband signal sampling and initialise demodulator.
     */
    void init();

    /**
     * Shutdown modulator and deallocate data buffers.
     */
    void terminate();

    /**
     * Starts the sampling of the baseband signal in a double buffer.
     */
    void startBasebandSampling();

    /**
     * Stops the sampling of the baseband signal in a double buffer.
     */
    void stopBasebandSampling();

    /**
     * Receive the radio's own FM demodulator output at 8 kHz, through
     * sample8k(), rather than the 24 kHz baseband, with CONFIG_M17_CHIP.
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
     * Look for the BERT sync word too, to lock on a BERT transmission,
     * which has no LSF. Off by default.
     *
     * @param enable: true to lock on BERT frames.
     */
    void setBert(const bool enable);

    /**
     * Returns the a frame decoded from the baseband signal.
     *
     * @return reference to the internal data structure containing the last
     * decoded frame.
     */
    const frame_t& getFrame();

    /**
     * Levels the symbols of the last decoded frame were received with. They
     * tell the frame decoder how sure each bit is.
     *
     * @return the levels, valid as long as the frame.
     */
    const symbols_t &getSymbols() const
    {
        return *readySymbols;
    }

    /**
     * Demodulates data from the ADC and fills the idle frame.
     * Everytime this function is called a whole ADC buffer is consumed.
     *
     * @param invertPhase: invert the phase of the baseband signal before decoding.
     * @return true if a new frame has been fully decoded.
     */
    bool update(const bool invertPhase = false);

    /**
     * Process a single baseband sample through the demodulation chain.
     *
     * @param rawSample: signed 16-bit baseband sample.
     * @param invertPhase: invert the phase of the sample before decoding.
     * @return true if a new frame has been fully decoded and not yet read
     * with getFrame().
     */
    bool sample(int16_t rawSample, bool invertPhase = false);

    /**
     * Process a baseband sample taken at 8 kHz, a third of the demodulator
     * rate: the sample and two zeros go through sample(), whose RRC filter
     * removes the images above 4 kHz.
     *
     * @param rawSample: signed 16-bit baseband sample, at 8 kHz.
     * @param invertPhase: invert the phase of the sample before decoding.
     * @return true if a new frame has been fully decoded and not yet read
     * with getFrame().
     */
    bool sample8k(int16_t rawSample, bool invertPhase = false);

    /**
     * Keep the sampling point and the deviation as they are until the lock is
     * lost: the symbols of fast packet frames say nothing about them. To be
     * called for the link setup frame that announces them.
     */
    void holdTiming();

    /**
     * Copy the baseband of the last frame decoded, before the matched filter,
     * to look for the symbols of a fast packet frame in it. To be called
     * before the next update().
     *
     * @param baseband: FastShaper::FRAME_SAMPLES samples, filled.
     */
    void getFrameBaseband(int16_t *baseband) const;

    /**
     * @return true if a demodulator is locked on an M17 stream.
     */
    bool isLocked();

private:

    /**
     * Quantize a given sample to its corresponding symbol and append it to the
     * ongoing frame. When a frame is complete, it swaps the pointers and updates
     * newFrame variable.
     *
     * @param sample: baseband sample.
     * @return quantized symbol.
     */
    void quantize(const int16_t sample);

    /**
     * Reset the demodulator state.
     */
    void reset();

    /**
     * State handler function for DemodState::UNLOCKED: search for an LSF or
     * stream syncword to acquire a lock on.
     */
    void unlockedState();

    /**
     * State handler function for DemodState::SYNCED: lock on a candidate
     * whose LSF score is high enough, or whose stream syncword matches.
     */
    void syncedState();

    /**
     * State handler function for DemodState::LOCKED
     *
     * @param sample: current baseband sample
     */
    void lockedState(int16_t sample);

    /**
     * State handler function for DemodState::SYNC_UPDATE: check the syncword
     * of the frame just completed, to verify a new lock and then to keep it.
     */
    void syncUpdateState();

    /**
     * Set frameIndex to zero and quantize the correlator syncword region using
     * the given sampling point.
     *
     * @param samplePoint: sampling point within the symbol period.
     */
    void quantizeSyncword(const uint32_t samplePoint);

    /**
     * Check a syncword by its symbol signs, independent of the deviation.
     *
     * @param frame: frame starting with the syncword.
     * @return true if the signs match an LSF, stream or packet syncword,
     * or a BERT one while enabled.
     */
    bool validSyncSigns(const frame_t &frame);

    /**
     * Score the end of a preamble and an LSF syncword at a sampling point:
     * the correlation of their 16 samples with the expected symbols, which
     * does not depend on the signal level or offset.
     *
     * @param samplePoint: sampling point within the symbol period.
     * @return the correlation coefficient, from -1 to 1.
     */
    float lsfScore(const uint32_t samplePoint);

    /**
     * M17 baseband signal sampled at 24kHz, half of an M17 frame is processed
     * at each update of the demodulator.
     */
    static constexpr size_t  RX_SAMPLE_RATE     = 24000;
    static constexpr size_t  SAMPLES_PER_SYMBOL = RX_SAMPLE_RATE / SYMBOL_RATE;
    static constexpr size_t  FRAME_SAMPLES      = FRAME_SYMBOLS * SAMPLES_PER_SYMBOL;
    static constexpr size_t  SAMPLE_BUF_SIZE    = FRAME_SAMPLES / 2;
    static constexpr size_t  SYNCWORD_SAMPLES   = SAMPLES_PER_SYMBOL * SYNCWORD_SYMBOLS;
    static constexpr float   LSF_SCORE          = 0.92f;  ///< Minimum lsfScore() of an LSF lock
    static constexpr size_t  UPSAMPLE_8K        = RX_SAMPLE_RATE / 8000;
    static constexpr int8_t  BERT_SIGN          = 2;  ///< syncSign of a BERT sync word.

    static constexpr size_t  BASEBAND_SIZE      = 2 * SAMPLE_BUF_SIZE;
    static constexpr size_t  RRC_DELAY          = 20;  ///< Of the matched filter, samples.
    /// Baseband kept: a frame, and what update() may take after its end.
    #ifdef CONFIG_M17_CHIP
    static constexpr size_t  UPDATE_SIZE        = UPSAMPLE_8K * CONFIG_BASEBAND_RX_HALF;
    #else
    static constexpr size_t  UPDATE_SIZE        = SAMPLE_BUF_SIZE;
    #endif
    static constexpr size_t  HISTORY_SIZE       = FastShaper::FRAME_SAMPLES + UPDATE_SIZE;

    /**
     * Baseband input stream through the radio's modem: its own FM
     * demodulator output at 8 kHz, in halves of CONFIG_BASEBAND_RX_HALF
     * samples, the target's block size, each sample through sample8k().
     */
    #ifdef CONFIG_M17_CHIP
    static constexpr size_t  CHIP_RATE          = 8000;
    static constexpr size_t  CHIP_SIZE          = 2 * CONFIG_BASEBAND_RX_HALF;
    #endif

    /**
     * Internal state of the demodulator.
     */
    enum class DemodState
    {
        INIT,       ///< Initializing
        UNLOCKED,   ///< Not locked
        SYNCED,     ///< Synchronized, validate syncword
        LOCKED,     ///< Locked
        SYNC_UPDATE ///< Updating the synchronization state
    };

    /**
     * Cofficients of the sample filter
     */
    static constexpr std::array < float, 3 > sfNum = {4.24433681e-05f, 8.48867363e-05f, 4.24433681e-05f};
    static constexpr std::array < float, 3 > sfDen = {1.0f,           -1.98148851f,     0.98165828f};

    DemodState                     demodState;      ///< Demodulator state
    std::unique_ptr< int16_t[] >   baseband_buffer; ///< Buffer for baseband audio handling.
    streamId                       basebandId;      ///< Id of the baseband input stream.
    pathId                         basebandPath;    ///< Id of the baseband input path.
    std::unique_ptr< int16_t[] >   history;         ///< Baseband received, a ring.
    size_t                         historyPos;      ///< Next place in it.
    size_t                         frameStart;      ///< Place of the last frame in it.
    std::unique_ptr<frame_t >      demodFrame;      ///< Frame being demodulated.
    std::unique_ptr<frame_t >      readyFrame;      ///< Fully demodulated frame to be returned.
    std::unique_ptr<symbols_t >    demodSymbols;    ///< Its symbols as received.
    std::unique_ptr<symbols_t >    readySymbols;    ///< Symbols of the frame to be returned.
    std::unique_ptr<RrcFilter24k > rrcFilter;       ///< Matched filter, while initialized.
    bool                           newFrame;        ///< A new frame has been fully decoded.
    bool                           resetClockRec;   ///< Clock recovery reset request.
    bool                           hold;            ///< Fast packet frames: no timing from them.
    bool                           updateSampPoint; ///< Sampling point update pending.
    uint16_t                       frameIndex;      ///< Index for filling the raw frame.
    uint32_t                       sampleIndex;     ///< Sample index, from 0 to (SAMPLES_PER_SYMBOL - 1)
    uint32_t                       samplingPoint;   ///< Symbol sampling point
    int8_t                         syncSign;        ///< Sign of the last syncword correlation peak
    uint32_t                       sampleCount;     ///< Free-running sample counter
    uint8_t                        missedSyncs;     ///< Missed syncs left before the lock is lost
    bool                           lastSyncValid;   ///< Signs of the last syncword are valid
    uint32_t                       initCount;       ///< Downcounter for initialization
    float                          corrThreshold;   ///< Correlation threshold
    struct dcBlock                 dcBlock;         ///< State of the DC removal filter
    uint8_t                        chipGain;        ///< Gain of sample8k().
    bool                           chipPath;        ///< From the radio's modem.
    bool                           bert;            ///< Lock on BERT frames too.

    Correlator   < SYNCWORD_SYMBOLS, SAMPLES_PER_SYMBOL > correlator;
    Correlator   < SYNCWORD_SYMBOLS, SAMPLES_PER_SYMBOL > preamble;  ///< The 8 symbols before correlator's

    // LSF syncword minus its mean, times four: an offset does not move the peak
    Synchronizer < SYNCWORD_SYMBOLS, SAMPLES_PER_SYMBOL > lsfSync   {{ +9, +9, +9, +9, -15, -15, +9, -15 }};
    #ifdef CONFIG_M17_BERT
    Synchronizer < SYNCWORD_SYMBOLS, SAMPLES_PER_SYMBOL > bertSync  {{ -3, +3, -3, -3, +3, +3, +3, +3 }};
    #endif
    Iir          < 3 >                                        sampleFilter{sfNum, sfDen};
    DevEstimator                                              devEstimator;
    ClockRecovery< SAMPLES_PER_SYMBOL >                       clockRec;
};

} /* M17 */

#endif /* DEMODULATOR_H */
