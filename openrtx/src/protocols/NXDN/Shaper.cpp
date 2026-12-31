/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/NXDN/Shaper.hpp"

using namespace NXDN;

/*
 * Transmit filter at 10 samples per symbol, 3.4 of TS 1-A: root raised
 * cosine of roll-off 0.2 times a sinc, 8 symbols long, a steady level of one.
 */
static constexpr std::array<float, 81> TX_TAPS = {
    0.01235224f,  0.00622369f,  -0.00165233f, -0.01048602f, -0.01925814f,
    -0.02682301f, -0.03203958f, -0.03391687f, -0.03175765f, -0.02528215f,
    -0.01471488f, -0.00081995f, 0.01512476f,  0.03141810f,  0.04608713f,
    0.05708858f,  0.06254258f,  0.06097579f,  0.05154791f,  0.03423541f,
    0.00994826f,  -0.01943865f, -0.05115087f, -0.08167798f, -0.10702747f,
    -0.12305052f, -0.12581332f, -0.11198085f, -0.07917701f, -0.02628537f,
    0.04634171f,  0.13679019f,  0.24162241f,  0.35604927f,  0.47422658f,
    0.58965426f,  0.69564634f,  0.78583247f,  0.85464796f,  0.89776914f,
    0.91245569f,  0.89776914f,  0.85464796f,  0.78583247f,  0.69564634f,
    0.58965426f,  0.47422658f,  0.35604927f,  0.24162241f,  0.13679019f,
    0.04634171f,  -0.02628537f, -0.07917701f, -0.11198085f, -0.12581332f,
    -0.12305052f, -0.10702747f, -0.08167798f, -0.05115087f, -0.01943865f,
    0.00994826f,  0.03423541f,  0.05154791f,  0.06097579f,  0.06254258f,
    0.05708858f,  0.04608713f,  0.03141810f,  0.01512476f,  -0.00081995f,
    -0.01471488f, -0.02528215f, -0.03175765f, -0.03391687f, -0.03203958f,
    -0.02682301f, -0.01925814f, -0.01048602f, -0.00165233f, 0.00622369f,
    0.01235224f,
};

/*
 * Deviation of the symbol 1, table 3.3-1.
 */
static constexpr float DEVIATION_4800 = 350.0f;
static constexpr float DEVIATION_9600 = 800.0f;

Shaper::Shaper(const Rate rate)
    : filter(TX_TAPS)
    , hzPerUnit((rate == Rate::BPS_4800) ? DEVIATION_4800 : DEVIATION_9600)
    , previous(0.0f)
    , value(0.0f)
    , phase(0)
    , twice(rate == Rate::BPS_4800)
    , between(true)
{
}

Shaper::~Shaper()
{
}

size_t Shaper::samplesPerSymbol() const
{
    return twice ? (2 * SPS) : SPS;
}

void Shaper::input(const int8_t symbol)
{
    filter.input(symbol * hzPerUnit);
    phase = 0;
}

float Shaper::output()
{
    if (twice && (between == false)) {
        between = true;
        return value;
    }

    previous = value;
    value = filter.output(phase);
    phase++;
    between = false;
    return twice ? (0.5f * (previous + value)) : value;
}
