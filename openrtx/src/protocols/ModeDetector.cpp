/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/ModeDetector.hpp"

/*
 * Low pass of 2640 Hz at 24 kHz, unity gain at DC. No mode gets its own
 * filter: the sync words are found without it.
 */
static constexpr std::array<float, 21> RX_TAPS = {
    0.00148977f,  -0.00022659f, -0.00455042f, -0.01210669f, -0.01773752f,
    -0.01057347f, 0.01988954f,  0.07499557f,  0.14193356f,  0.19740144f,
    0.21896965f,  0.19740144f,  0.14193356f,  0.07499557f,  0.01988954f,
    -0.01057347f, -0.01773752f, -0.01210669f, -0.00455042f, -0.00022659f,
    0.00148977f,
};

/*
 * A sync word, two bits a symbol: 01 is +3, 00 +1, 10 -1 and 11 -3. One that
 * is another inverted is not listed, as either polarity is found.
 */
struct SyncWord {
    uint64_t bits;
    uint8_t length; ///< Symbols.
    ModeDetector::Signal signal;
};

static constexpr SyncWord WORDS[] = {
    // ETSI TS 102 361-1 table 9.2: base station, mobile station, direct mode
    // timeslot 1 and 2. Those of voice are the ones of data inverted.
    { 0x755FD7DF75F7, 24, ModeDetector::Signal::DMR },
    { 0x7F7D5DD57DFD, 24, ModeDetector::Signal::DMR },
    { 0x5D577F7757FF, 24, ModeDetector::Signal::DMR },
    { 0x7DFFD5F55D5F, 24, ModeDetector::Signal::DMR },
    // docs/specs/p25.md
    { 0x5575F5FF77FF, 24, ModeDetector::Signal::P25 },
    // docs/specs/dstar.md: a start with the end of its bit sync, a data sync
    { 0xDDDDD5D7DDFF, 24, ModeDetector::Signal::DSTAR },
    { 0x777775DFD77F, 24, ModeDetector::Signal::DSTAR },
    // protocols/YSF/Constants.hpp
    { 0xD471C9634D, 20, ModeDetector::Signal::YSF },
    // docs/specs/nxdn.md
    { 0xCDF59, 10, ModeDetector::Signal::NXDN_4800 },
    { 0xCDF59, 10, ModeDetector::Signal::NXDN_9600 },
    // M17 specification: link setup and stream frames, packet and BERT frames
    { 0x55F7, 8, ModeDetector::Signal::M17 },
    { 0x75FF, 8, ModeDetector::Signal::M17 },
};

/*
 * What a signal takes to be believed. The short sync words turn up in noise,
 * several times a second: they have to come again a frame later.
 */
struct Rule {
    float threshold; ///< Least quality.
    uint8_t chain;   ///< Sync words in a row.
    uint16_t period; ///< Samples from one to the next, with a chain.
};

static constexpr Rule RULES[] = {
    { 1.0f, 0, 0 },     // None
    { 0.80f, 1, 0 },    // DMR
    { 0.80f, 1, 0 },    // P25
    { 0.80f, 1, 0 },    // D-STAR
    { 0.84f, 1, 0 },    // YSF
    { 0.80f, 3, 1920 }, // NXDN 4800
    { 0.80f, 3, 960 },  // NXDN 9600
    { 0.85f, 4, 960 },  // M17
};

static constexpr uint32_t TOLERANCE = 3;      ///< Samples, of a period.
static constexpr float LEAST_QUALITY = 0.8f; ///< Lowest threshold of RULES.

ModeDetector::ModeDetector() : filter(RX_TAPS)
{
    static constexpr int8_t LEVELS[] = { 1, 3, -1, -3 };
    static_assert(sizeof(WORDS) / sizeof(WORDS[0]) == PATTERNS, "PATTERNS");
    static_assert(sizeof(RULES) / sizeof(RULES[0]) == SIGNALS, "RULES");

    // The last symbol first
    for (size_t i = 0; i < PATTERNS; i++) {
        uint64_t bits = WORDS[i].bits;
        for (size_t j = 0; j < WORDS[i].length; j++) {
            symbols[i][j] = LEVELS[bits & 3];
            bits >>= 2;
        }
    }

    reset();
}

ModeDetector::~ModeDetector()
{
}

void ModeDetector::reset()
{
    filter.reset();
    fast.fill(0);
    slow.fill(0);
    peaks.fill({ 0.0f, 0 });
    hits.fill({ 0, Signal::NONE, 0 });
    pos = 0;
    nextHit = 0;
    now = 0;
}

ModeDetector::Signal ModeDetector::sample(const int16_t raw)
{
    // Halved, as the filter may overshoot. Kept twice, to be in one piece
    const int16_t value = static_cast<int16_t>(0.5f * filter(raw));
    fast[pos] = value;
    fast[pos + MEMORY] = value;

    int32_t sum = 0;
    for (size_t i = 0; i < SMOOTH; i++)
        sum += fast[pos + MEMORY - i];
    const int16_t smooth = static_cast<int16_t>(sum / 5);
    slow[pos] = smooth;
    slow[pos + MEMORY] = smooth;

    // Half of the places are enough to come close to a peak
    const Signal found = ((now & 1) == 0) ? compare() : Signal::NONE;
    pos = (pos + 1) % MEMORY;
    now++;

    return found;
}

void ModeDetector::sumUp(const int16_t *x, const size_t stride,
                         const size_t count, sums_t &sums)
{
    int32_t sum = 0;
    int64_t power = 0;

    for (size_t i = 0; i < count; i++) {
        const int32_t v = *x;
        sum += v;
        power += v * v;
        sums[i] = { sum, power };
        x -= stride;
    }
}

float ModeDetector::quality(const size_t pattern, const int16_t *x,
                            const size_t stride, const sums_t &sums) const
{
    const int8_t *p = symbols[pattern].data();
    const int32_t n = WORDS[pattern].length;
    const Sum &sum = sums[n - 1];
    int32_t sumP = 0;
    int32_t sumPP = 0;
    int32_t sumXP = 0;

    for (int32_t i = 0; i < n; i++) {
        const int32_t s = p[i];
        sumXP += *x * s;
        sumP += s;
        sumPP += s * s;
        x -= stride;
    }

    // Each n times itself
    const float varP = static_cast<float>((n * sumPP) - (sumP * sumP));
    const float varX = static_cast<float>(
        (n * sum.power) - (static_cast<int64_t>(sum.value) * sum.value));
    const float cov = static_cast<float>(
        (static_cast<int64_t>(n) * sumXP)
        - (static_cast<int64_t>(sum.value) * sumP));
    const float square = cov * cov;
    const float most = varX * varP;

    // Most of them are nothing: without a division
    return (square > (LEAST_QUALITY * most)) ? (square / most) : 0.0f;
}

ModeDetector::Signal ModeDetector::compare()
{
    const int16_t *fastEnd = fast.data() + pos + MEMORY;
    const int16_t *slowEnd = slow.data() + pos + MEMORY;
    std::array<float, SIGNALS> best = {};
    Signal found = Signal::NONE;

    sumUp(fastEnd, STRIDE, MAX_SYMBOLS, fastSums);
    sumUp(slowEnd, STRIDE_SLOW, MAX_SYMBOLS / 2, slowSums);

    for (size_t i = 0; i < PATTERNS; i++) {
        const Signal signal = WORDS[i].signal;
        const float q = (signal == Signal::NXDN_4800) ?
                            quality(i, slowEnd, STRIDE_SLOW, slowSums) :
                            quality(i, fastEnd, STRIDE, fastSums);
        float &b = best[static_cast<size_t>(signal)];
        if (q > b)
            b = q;
    }

    for (size_t i = 1; i < SIGNALS; i++) {
        Peak &peak = peaks[i];
        if (best[i] >= RULES[i].threshold) {
            if (best[i] > peak.best)
                peak = { best[i], now };
            continue;
        }

        if (peak.best > 0.0f) {
            peak.best = 0.0f;
            const Signal seen = takePeak(static_cast<Signal>(i), peak.at);
            if (seen != Signal::NONE)
                found = seen;
        }
    }

    return found;
}

ModeDetector::Signal ModeDetector::takePeak(const Signal signal,
                                            const uint32_t at)
{
    const Rule &rule = RULES[static_cast<size_t>(signal)];
    uint8_t chain = 1;
    bool isChance = false;

    if (rule.chain == 1)
        return signal;

    for (const Hit &hit : hits) {
        const uint32_t age = at - hit.at + TOLERANCE;
        if (hit.signal != signal) {
            // The start of an NXDN frame is much like the one of M17
            isChance = isChance
                    || ((signal == Signal::M17)
                        && (hit.signal == Signal::NXDN_9600) && (hit.chain > 1)
                        && (age < (3U * rule.period)));
            continue;
        }

        const uint32_t half = age / (rule.period / 2);
        if ((age % (rule.period / 2)) > (2 * TOLERANCE))
            continue;

        // Something repeated faster is not a frame: silence of D-STAR
        if ((half < 6) && ((half & 1) != 0))
            isChance = true;
        // One may be missed
        else if (((half == 2) || (half == 4)) && (hit.chain >= chain))
            chain = hit.chain + 1;
    }

    if (isChance)
        chain = 1;

    hits[nextHit] = { at, signal, chain };
    nextHit = (nextHit + 1) % HITS;

    return (chain >= rule.chain) ? signal : Signal::NONE;
}
