/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/YSF/Demodulator.hpp"
#include "protocols/M17/Utils.hpp"
#include "interfaces/delays.h"
#include <algorithm>
#include <cstdlib>

using namespace YSF;

/*
 * The sync word as symbols, for the correlator.
 */
static std::array<int8_t, SYNC_SYMBOLS> syncSymbols()
{
    std::array<int8_t, SYNC_SYMBOLS> symbols;

    for (size_t i = 0; i < SYNC_BYTES; i++) {
        auto sym = M17::byteToSymbols(SYNC_WORD[i]);
        std::copy(sym.begin(), sym.end(), symbols.begin() + (4 * i));
    }

    return symbols;
}

/*
 * Correlation threshold, from the mean signal magnitude. The correlation
 * peak of the sync word is the sum of its squared symbols times the level of
 * a unit symbol, about half the mean magnitude of random symbols. The
 * threshold is 60% of that peak: low enough for a peak right after the
 * preamble, whose outer symbols raise the mean magnitude by half, and false
 * triggers are rejected by checking the sync word bits.
 */
static float syncThresholdFactor()
{
    float energy = 0.0f;

    for (auto sym : syncSymbols())
        energy += sym * sym;

    return 0.6f * (energy / 2.0f);
}

Demodulator::Demodulator()
    : basebandId(-1)
    , basebandPath(-1)
    , rrc(RRC_TAPS_24K)
    , sampleFilter(SF_NUM, SF_DEN)
    , sync(syncSymbols())
    , chipGain(UPSAMPLE_8K)
    , chipPath(false)
{
}

Demodulator::~Demodulator()
{
    terminate();
}

void Demodulator::init()
{
    size_t size = BASEBAND_SIZE;
#ifdef CONFIG_YSF_CHIP
    if (chipPath)
        size = CHIP_SIZE;
#endif

    basebandBuffer = std::make_unique<int16_t[]>(size);
    demodFrame = std::make_unique<frame_t>();
    readyFrame = std::make_unique<frame_t>();
    reset();
}

void Demodulator::terminate()
{
    stopBasebandSampling();
    basebandBuffer.reset();
    demodFrame.reset();
    readyFrame.reset();
}

void Demodulator::startBasebandSampling()
{
    size_t size = BASEBAND_SIZE;
    uint32_t rate = RX_SAMPLE_RATE;
#ifdef CONFIG_YSF_CHIP
    if (chipPath) {
        size = CHIP_SIZE;
        rate = CHIP_RATE;
    }
#endif

    basebandPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    basebandId = audioStream_start(basebandPath, basebandBuffer.get(), size,
                                   rate, STREAM_INPUT | BUF_CIRC_DOUBLE);
    reset();
}

void Demodulator::setChipPath(const bool chip)
{
    chipPath = chip;
}

void Demodulator::setChipGain(const uint8_t gain)
{
    chipGain = gain;
}

void Demodulator::stopBasebandSampling()
{
    if (basebandId >= 0)
        audioStream_terminate(basebandId);
    audioPath_release(basebandPath);

    basebandId = -1;
    basebandPath = -1;
}

bool Demodulator::update(const bool invertPhase)
{
    if ((basebandId < 0) || (audioPath_getStatus(basebandPath) != PATH_OPEN)) {
        sleepFor(0u, 5u);
        return false;
    }

    dataBlock_t baseband = inputStream_getData(basebandId);
    if (baseband.data == NULL) {
        sleepFor(0u, 5u);
        return false;
    }

    for (size_t i = 0; i < baseband.len; i++) {
#ifdef CONFIG_YSF_CHIP
        if (chipPath) {
            sample8k(baseband.data[i], invertPhase);
            continue;
        }
#endif
        sample(baseband.data[i], invertPhase);
    }

    return newFrame;
}

bool Demodulator::sample(const int16_t rawSample, const bool invertPhase)
{
    float elem = static_cast<float>(dsp_dcBlockFilter(&dcBlock, rawSample));
    if (invertPhase)
        elem = -elem;
    int16_t sample = static_cast<int16_t>(rrc(elem));

    // Clock recovery reset before the first sample of a symbol
    if ((sampleIndex == 0) && resetClockRec) {
        clockRec.reset();
        resetClockRec = false;
        updateSampPoint = false;
    }

    // New sampling point half a symbol away from the current one
    int diff = static_cast<int>(samplingPoint) - static_cast<int>(sampleIndex);
    if (updateSampPoint && (std::abs(diff) == (SAMPLES_PER_SYMBOL / 2))) {
        clockRec.update();
        samplingPoint = clockRec.samplingPoint();
        updateSampPoint = false;
    }

    clockRec.sample(sample);
    correlator.sample(sample);
    corrThreshold = sampleFilter(std::abs(sample));

    switch (demodState) {
        case DemodState::INIT:
            if (initCount == 0)
                demodState = DemodState::UNLOCKED;
            else
                initCount--;
            break;
        case DemodState::UNLOCKED:
            unlockedState();
            break;
        case DemodState::SYNCED:
            syncedState();
            break;
        case DemodState::LOCKED:
            lockedState(sample);
            break;
        case DemodState::SYNC_UPDATE:
            syncUpdateState();
            break;
    }

    sampleIndex = (sampleIndex + 1) % SAMPLES_PER_SYMBOL;
    return newFrame;
}

bool Demodulator::sample8k(const int16_t rawSample, const bool invertPhase)
{
    // Gain of the zero stuffing compensated, saturating
    int32_t scaled = static_cast<int32_t>(rawSample) * chipGain;
    scaled = std::min<int32_t>(std::max<int32_t>(scaled, INT16_MIN), INT16_MAX);

    sample(static_cast<int16_t>(scaled), invertPhase);
    for (size_t i = 1; i < UPSAMPLE_8K; i++)
        sample(0, invertPhase);

    return newFrame;
}

const frame_t &Demodulator::frame()
{
    newFrame = false;
    return *readyFrame;
}

bool Demodulator::isLocked() const
{
    return (demodState == DemodState::LOCKED)
        || (demodState == DemodState::SYNC_UPDATE);
}

void Demodulator::reset()
{
    demodState = DemodState::INIT;
    initCount = RX_SAMPLE_RATE / 50; // 20 ms for the filters to settle
    sampleIndex = 0;
    samplingPoint = 0;
    frameIndex = 0;
    missedSyncs = 0;
    corrThreshold = 0.0f;
    newFrame = false;
    resetClockRec = false;
    updateSampPoint = false;

    dsp_resetState(dcBlock);
    rrc.reset();
    sampleFilter.reset();
    correlator.reset();
    sync.reset();
    clockRec.reset();
    devEstimator.init({ 0, 0 });
}

void Demodulator::unlockedState()
{
    int32_t threshold =
        static_cast<int32_t>(corrThreshold * syncThresholdFactor());

    // Only a positive peak: an inverted sync word is the wrong phase
    if (sync.update(correlator, threshold, INT32_MIN) > 0) {
        samplingPoint = sync.samplingIndex();
        missedSyncs = 0;
        demodState = DemodState::SYNCED;
    }
}

void Demodulator::syncedState()
{
    // The sync word from the correlator memory, at the sampling point
    frameIndex = 0;
    devEstimator.init(correlator.maxDeviation(samplingPoint));

    const size_t syncSamples = SYNC_SYMBOLS * SAMPLES_PER_SYMBOL;
    for (size_t i = 0; i < syncSamples; i++) {
        size_t pos = (correlator.index() + i) % syncSamples;
        if ((pos % SAMPLES_PER_SYMBOL) == samplingPoint)
            quantize(correlator.data()[pos]);
    }

    if (syncErrors(*demodFrame) <= SYNC_ERRORS) {
        demodState = DemodState::LOCKED;
        resetClockRec = true;
    } else {
        demodState = DemodState::UNLOCKED;
    }
}

void Demodulator::lockedState(const int16_t sample)
{
    if (sampleIndex != samplingPoint)
        return;

    quantize(sample);
    devEstimator.sample(sample);

    if (frameIndex == FRAME_SYMBOLS) {
        std::swap(readyFrame, demodFrame);
        frameIndex = 0;
        newFrame = true;
        updateSampPoint = true;
        demodState = DemodState::SYNC_UPDATE;
    }
}

void Demodulator::syncUpdateState()
{
    // A new lock is lost on its first missed sync, a verified one on the
    // fifth in a row, as in the M17 demodulator
    if (syncErrors(*readyFrame) <= SYNC_ERRORS) {
        missedSyncs = (missedSyncs > 0) ? VERIFIED_SYNCS : 1;
        devEstimator.update();
    } else {
        missedSyncs--;
        devEstimator.reinit();
    }

    demodState = (missedSyncs == 0) ? DemodState::UNLOCKED : DemodState::LOCKED;
}

void Demodulator::quantize(const int16_t sample)
{
    auto outer = devEstimator.outerDeviation();
    int8_t symbol;

    // Thresholds two thirds of the outer levels, as in the M17 demodulator
    if (sample > ((2 * outer.first) / 3))
        symbol = +3;
    else if (sample < ((2 * outer.second) / 3))
        symbol = -3;
    else if (sample > 0)
        symbol = +1;
    else
        symbol = -1;

    M17::setSymbol(*demodFrame, frameIndex, symbol);
    frameIndex++;
}

size_t Demodulator::syncErrors(const frame_t &frame)
{
    size_t errors = 0;

    for (size_t i = 0; i < SYNC_BYTES; i++)
        errors += __builtin_popcount(frame[i] ^ SYNC_WORD[i]);

    return errors;
}

constexpr std::array<float, 3> Demodulator::SF_NUM;
constexpr std::array<float, 3> Demodulator::SF_DEN;
