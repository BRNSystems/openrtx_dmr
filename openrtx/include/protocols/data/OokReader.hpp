/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OOK_READER_H
#define OOK_READER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * On and off times of a keyed carrier, read from the output of an FM
 * discriminator (docs/specs/ook-rx.md): noise without a carrier, a steady
 * level with one. The level says how far off frequency the carrier is, so it
 * is looked for in each block. Pure: the samples may come from a file.
 */
class OokReader
{
public:
    static constexpr uint32_t SAMPLE_RATE = 24000; ///< Of the radio, Hz.
    static constexpr uint8_t LEVEL_MAX = 9;     ///< Largest sensitivity.
    static constexpr uint8_t LEVEL_DEFAULT = 4; ///< Default sensitivity.
    static constexpr int16_t TIME_MAX = 32000;  ///< Longest time given, us.

    /**
     * Constructor.
     *
     * @param rate: samples a second.
     */
    explicit OokReader(const uint32_t rate = SAMPLE_RATE);

    /**
     * Destructor.
     */
    ~OokReader();

    /**
     * Forget everything received.
     */
    void reset();

    /**
     * Set how far from its level a carrier may be.
     *
     * @param level: 0 for strong signals only, to LEVEL_MAX for noisy ones.
     */
    void setSensitivity(const uint8_t level);

    /**
     * Process a block of samples, best 20 ms or so: the level of the carrier
     * is looked for in all of it before the times are read.
     *
     * @param samples: baseband samples, of either polarity.
     * @param count: number of them.
     * @param times: filled with the times that ended, us: above 0 with the
     * carrier, below 0 without, in turns. A pause longer than TIME_MAX is
     * given once as -TIME_MAX, when it gets that long.
     * @param max: room in times; more are lost. count / 2 is always enough.
     * @return number of times.
     */
    size_t process(const int16_t *samples, const size_t count, int16_t *times,
                   const size_t max);

    /**
     * @return true while a carrier is there.
     */
    bool carrier() const
    {
        return on;
    }

    /**
     * @return the level of the carrier, in sample units: its offset.
     */
    int16_t carrierLevel() const
    {
        return static_cast<int16_t>(level);
    }

    /**
     * @return the noise without a carrier, mean of the absolute values.
     */
    uint16_t noiseLevel() const
    {
        return static_cast<uint16_t>(noise);
    }

private:
    void findLevel(const int16_t *samples, const size_t count);
    void setWindow();
    void followNoise(const int16_t *samples, const size_t count);
    bool step(const int16_t sample);
    int16_t takeTime(const uint32_t length);

    static constexpr size_t BINS = 128;      ///< Of the histogram.
    static constexpr uint32_t BIN_SIZE = 65536 / BINS;
    static constexpr float ON_SCORE = 1.0f;     ///< Evidence for a carrier.
    static constexpr float ON_WIDTH = 4.0f;     ///< More, by the window.
    static constexpr float OFF_SCORE = 2.0f;    ///< For the end of one.
    static constexpr float AGAINST_MAX = 1.5f;  ///< Of one sample.

    std::array<uint16_t, BINS> histogram; ///< Of the steady samples.
    uint32_t rate;                        ///< Samples a second.
    float reach;                          ///< Tolerance, share of the noise.
    float noise;                          ///< See noiseLevel().
    float level;                          ///< See carrierLevel().
    float jitter;                         ///< Mean distance from level.
    float window;                         ///< Distance that says nothing.
    float onScore;                        ///< Evidence for a carrier.
    float score;                          ///< Evidence for a change so far.
    uint32_t length;                      ///< Samples of the present time.
    uint32_t doubt;                       ///< Of these, since score left 0.
    int16_t last;                         ///< Sample before.
    bool on;                              ///< See carrier().
    bool idle;                            ///< The pause was given already.
};

#endif // OOK_READER_H
