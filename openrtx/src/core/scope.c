/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include "core/scope.h"
#include "core/utils.h"

#define HZ_PER_MHZ 1000000U

/*
 * Bin steps, from a fine look at one channel to a wide look at a band.
 */
static const uint32_t stepsHz[] = {
    5000, 6250, 10000, 12500, 25000, 50000, 100000,
};

static const uint8_t binCounts[] = {
    32,
    64,
    SCOPE_BINS_MAX,
};

// The default first: a settings field added as zero means the default
static const uint16_t settleUs[] = {
    500,
    250,
    1000,
    2000,
};

static const uint8_t decayDb[] = {
    1,
    2,
    4,
    0,
};

static const int8_t topDbm[] = {
    -47,
    -37,
    -57,
    -67,
};

static const uint8_t captureDb[SCOPE_CAPTURE_MAX + 1] = {
    0,
    10,
    15,
    20,
};

/**
 * A span preset: indices into stepsHz and binCounts.
 */
struct scopePreset {
    uint8_t step; ///< Index into stepsHz.
    uint8_t bins; ///< Index into binCounts.
};

// 200 kHz, 800 kHz (the default geometry), 3.2 MHz and 12.8 MHz wide
static const struct scopePreset presets[] = {
    { .step = 1, .bins = 0 },
    { .step = SCOPE_STEP_DEFAULT, .bins = SCOPE_BINS_DEFAULT },
    { .step = 4, .bins = 2 },
    { .step = 6, .bins = 2 },
};

/*
 * A band of the radio, as scope_inBand() tests it: low included, high not.
 */
struct band {
    freq_t low;
    freq_t high;
};

uint8_t scope_stepCount(void)
{
    return ARRAY_SIZE(stepsHz);
}

uint32_t scope_stepHz(const uint8_t index)
{
    if (index >= ARRAY_SIZE(stepsHz))
        return stepsHz[SCOPE_STEP_DEFAULT];

    return stepsHz[index];
}

uint8_t scope_binCountCount(void)
{
    return ARRAY_SIZE(binCounts);
}

uint8_t scope_binCount(const uint8_t index)
{
    if (index >= ARRAY_SIZE(binCounts))
        return binCounts[SCOPE_BINS_DEFAULT];

    return binCounts[index];
}

uint8_t scope_settleCount(void)
{
    return ARRAY_SIZE(settleUs);
}

uint16_t scope_settleUs(const uint8_t index)
{
    if (index >= ARRAY_SIZE(settleUs))
        return settleUs[SCOPE_SETTLE_DEFAULT];

    return settleUs[index];
}

uint8_t scope_decayCount(void)
{
    return ARRAY_SIZE(decayDb);
}

uint8_t scope_decayDb(const uint8_t index)
{
    if (index >= ARRAY_SIZE(decayDb))
        return decayDb[SCOPE_DECAY_DEFAULT];

    return decayDb[index];
}

uint8_t scope_rangeCount(void)
{
    return ARRAY_SIZE(topDbm);
}

int8_t scope_topDbm(const uint8_t index)
{
    if (index >= ARRAY_SIZE(topDbm))
        return topDbm[SCOPE_RANGE_DEFAULT];

    return topDbm[index];
}

freq_t scope_firstFreq(const freq_t center, const uint32_t step,
                       const uint8_t bins)
{
    const uint32_t below = (bins / 2) * step;

    if (center < below)
        return 0;

    return center - below;
}

freq_t scope_binFreq(const struct scopeSweep *sweep, const uint8_t bin)
{
    const freq_t freq = sweep->first + (bin * sweep->step);
    const bool above = (bin >= sweep->wrapBin);

    if ((sweep->wrapHz != 0) && (above != (sweep->wrapBelow != 0)))
        return freq + sweep->wrapHz;

    return freq;
}

/*
 * The bands of the radio, lower first.
 */
static size_t radioBands(const hwInfo_t *hw, struct band *bands)
{
    size_t n = 0;

    if (hw->vhf_band) {
        bands[n].low = hw->vhf_minFreq * HZ_PER_MHZ;
        bands[n].high = hw->vhf_maxFreq * HZ_PER_MHZ;
        n++;
    }
    if (hw->uhf_band) {
        bands[n].low = hw->uhf_minFreq * HZ_PER_MHZ;
        bands[n].high = hw->uhf_maxFreq * HZ_PER_MHZ;
        n++;
    }

    return n;
}

void scope_setWrap(struct scopeSweep *sweep, const hwInfo_t *hw)
{
    struct band bands[2];
    const size_t count = radioBands(hw, bands);
    const freq_t first = sweep->first;
    const uint32_t step = sweep->step;
    const freq_t center = first + ((sweep->bins / 2) * step);
    const freq_t last = first + ((sweep->bins - 1) * step);

    sweep->wrapHz = 0;
    sweep->wrapBin = 0;
    sweep->wrapBelow = 0;

    size_t in = count;
    for (size_t i = 0; i < count; i++) {
        if ((center >= bands[i].low) && (center < bands[i].high))
            in = i;
    }
    if (in == count)
        return;

    const struct band *next = &bands[(in + 1) % count];
    const struct band *prev = &bands[(in + count - 1) % count];

    if (last >= bands[in].high) {
        // Bin k is the first at or past the top: it goes to the next bottom
        const uint32_t k = (bands[in].high - first + step - 1) / step;
        sweep->wrapBin = (uint8_t)k;
        sweep->wrapHz = (int32_t)(next->low - (first + (k * step)));
    } else if (first < bands[in].low) {
        // Bin k is the first in the band: bin k - 1 goes to the previous top
        const uint32_t k = (bands[in].low - first + step - 1) / step;
        sweep->wrapBin = (uint8_t)k;
        sweep->wrapBelow = 1;
        sweep->wrapHz = (int32_t)(prev->high - first - (k * step));
    }
}

bool scope_inBand(const freq_t freq, const hwInfo_t *hw)
{
    const uint32_t mhz = freq / HZ_PER_MHZ;
    const bool vhf = hw->vhf_band && (mhz >= hw->vhf_minFreq)
                  && (mhz < hw->vhf_maxFreq);
    const bool uhf = hw->uhf_band && (mhz >= hw->uhf_minFreq)
                  && (mhz < hw->uhf_maxFreq);

    return vhf || uhf;
}

void scope_updatePeaks(int8_t *peak, const int8_t *level, const size_t bins,
                       const uint8_t decay)
{
    for (size_t i = 0; i < bins; i++) {
        int16_t held = peak[i] - decay;

        if ((level[i] == SCOPE_NO_LEVEL) || (held < level[i]))
            held = level[i];

        peak[i] = (int8_t)held;
    }
}

int scope_strongest(const int8_t *level, const size_t bins)
{
    int best = -ENOENT;

    for (size_t i = 0; i < bins; i++) {
        if (level[i] == SCOPE_NO_LEVEL)
            continue;
        if ((best < 0) || (level[i] > level[best]))
            best = (int)i;
    }

    return best;
}

uint8_t scope_captureDb(const uint8_t index)
{
    if (index >= ARRAY_SIZE(captureDb))
        return 0;

    return captureDb[index];
}

int8_t scope_noise(const int8_t *level, const size_t bins)
{
    uint8_t count[UINT8_MAX + 1] = { 0 };
    size_t valid = 0;

    for (size_t i = 0; i < bins; i++) {
        if (level[i] == SCOPE_NO_LEVEL)
            continue;
        count[level[i] - INT8_MIN]++;
        valid++;
    }

    if (valid == 0)
        return SCOPE_NO_LEVEL;

    size_t below = 0;
    size_t value = 0;
    while (true) {
        below += count[value];
        if ((below * 2) >= valid)
            break;
        value++;
    }

    return (int8_t)((int)value + INT8_MIN);
}

static bool isIgnored(const struct scopeIgnore *ignore, const size_t bin)
{
    return (ignore->bits[bin / 8] & (1U << (bin % 8))) != 0;
}

void scope_ignore(struct scopeIgnore *ignore, const uint8_t bin)
{
    ignore->bits[bin / 8] |= (uint8_t)(1U << (bin % 8));
}

int scope_capture(struct scopeIgnore *ignore, const int8_t *level,
                  const size_t bins, const int16_t threshold)
{
    int best = -ENOENT;

    for (size_t i = 0; i < bins; i++) {
        if (level[i] < (threshold - SCOPE_CAPTURE_HYST))
            ignore->bits[i / 8] &= (uint8_t)~(1U << (i % 8));
    }

    // The rest of an ignored signal, up and down from its bins
    for (size_t i = 1; i < bins; i++) {
        if ((level[i] >= threshold) && isIgnored(ignore, i - 1))
            scope_ignore(ignore, (uint8_t)i);
    }
    for (size_t i = bins; i > 1; i--) {
        if ((level[i - 2] >= threshold) && isIgnored(ignore, i - 1))
            scope_ignore(ignore, (uint8_t)(i - 2));
    }

    for (size_t i = 0; i < bins; i++) {
        if ((level[i] == SCOPE_NO_LEVEL) || (level[i] < threshold)
            || isIgnored(ignore, i))
            continue;
        if ((best < 0) || (level[i] > level[best]))
            best = (int)i;
    }

    return best;
}

freq_t scope_roundToStep(const freq_t freq, const uint32_t step)
{
    return ((freq + (step / 2)) / step) * step;
}

uint16_t scope_barHeight(const int8_t level, const int8_t top,
                         const uint16_t height)
{
    const int16_t span = top - SCOPE_FLOOR_DBM;
    int16_t above = level - SCOPE_FLOOR_DBM;

    if (above <= 0)
        return 0;
    if (above > span)
        above = span;

    return (uint16_t)((above * height + (span / 2)) / span);
}

uint8_t scope_presetCount(void)
{
    return ARRAY_SIZE(presets);
}

uint8_t scope_presetNext(uint8_t *step, uint8_t *bins)
{
    uint8_t next = 0;

    for (size_t i = 0; i < ARRAY_SIZE(presets); i++) {
        if ((presets[i].step == *step) && (presets[i].bins == *bins)) {
            next = (uint8_t)((i + 1) % ARRAY_SIZE(presets));
            break;
        }
    }

    *step = presets[next].step;
    *bins = presets[next].bins;
    return next;
}
