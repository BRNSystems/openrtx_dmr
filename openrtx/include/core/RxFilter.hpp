/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RX_FILTER_CLASS_H
#define RX_FILTER_CLASS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "core/ToneFinder.hpp"
#include "core/iir.hpp"
#include "core/rx_filter.h"

/**
 * Equalizer and tone notch for received voice at 8 kHz
 * (docs/specs/rx-filter.md).
 */
class RxFilter
{
public:
    /**
     * Constructor.
     */
    RxFilter();

    /**
     * Destructor.
     */
    ~RxFilter();

    /**
     * Take the settings; those already in use are not computed again.
     *
     * @param cfg: the settings.
     */
    void configure(const struct rxFilterConfig &cfg);

    /**
     * The input is the discriminator, not voice audio: give it the low cut
     * and the de-emphasis the radio chip gives FM voice.
     */
    void takeDiscriminator();

    /**
     * Filter audio in place.
     *
     * @param samples: samples at 8 kHz.
     * @param count: their number.
     */
    void process(int16_t *samples, const size_t count);

    /**
     * @return frequency the notch takes out in Hz, 0 for none.
     */
    float notchFrequency() const;

private:
    /**
     * One second order filter with its coefficients.
     */
    struct Section {
        std::array<float, 3> num; ///< Numerator.
        std::array<float, 3> den; ///< Denominator, its first one is 1.
        Iir<3> filter;            ///< Refers to both.
        bool on;                  ///< In use.

        Section() : num(), den(), filter(num, den), on(false)
        {
        }

        /**
         * Set the coefficients, divided by a0.
         */
        void set(const std::array<float, 3> &b, const std::array<float, 3> &a);
    };

    /**
     * Set a shelf.
     *
     * @param section: the filter.
     * @param step: gain in steps of RX_EQ_STEP_DB.
     * @param freq: middle of its slope, Hz.
     * @param side: 1 for what is below it, -1 for what is above.
     */
    static void setShelf(Section &section, const int8_t step, const float freq,
                         const float side);

    /**
     * Set the filter of the middle.
     *
     * @param section: the filter.
     * @param step: gain in steps of RX_EQ_STEP_DB.
     */
    static void setPeak(Section &section, const int8_t step);

    /**
     * Move the notch.
     *
     * @param freq: frequency in Hz, 0 for none.
     */
    void setNotch(const float freq);

    /**
     * Follow a tone found, or not found.
     */
    void followTone();

    enum SectionId {
        LOW_CUT,
        DE_EMPHASIS,
        NOTCH,
        BASS,
        MID,
        TREBLE,
        SECTIONS, ///< Number of filters, not a filter.
    };

    std::unique_ptr<ToneFinder> finder;     ///< With the automatic notch.
    std::array<Section, SECTIONS> sections; ///< The filters.
    struct rxFilterConfig config;           ///< Settings in use.
    float notchHz;                          ///< Of the notch, 0 for none.
    float gain;                             ///< Below 1 after a peak.
    uint8_t without;                        ///< Seconds without a tone.
};

#endif // RX_FILTER_CLASS_H
