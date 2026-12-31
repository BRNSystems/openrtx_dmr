/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/DSTAR/Shaper.hpp"

using namespace DSTAR;

/*
 * Minimum shift keying: a quarter of the bit rate to either side.
 */
static constexpr float DEVIATION_HZ = 1200.0f;

/*
 * A bit through a Gaussian filter of BT 0.5, at 10 samples per bit. The
 * document of JARL asks for GMSK in 6 kHz but does not say which BT.
 */
static constexpr std::array<float, 30> TX_TAPS = {
    0.00016870f, 0.00066966f, 0.00232684f, 0.00708875f, 0.01897518f,
    0.04474944f, 0.09330004f, 0.17274758f, 0.28568649f, 0.42515365f,
    0.57467765f, 0.71364386f, 0.82492559f, 0.89961121f, 0.93627538f,
    0.93627538f, 0.89961121f, 0.82492559f, 0.71364386f, 0.57467765f,
    0.42515365f, 0.28568649f, 0.17274758f, 0.09330004f, 0.04474944f,
    0.01897518f, 0.00708875f, 0.00232684f, 0.00066966f, 0.00016870f,
};

Shaper::Shaper() : filter(TX_TAPS), phase(0)
{
}

Shaper::~Shaper()
{
}

void Shaper::input(const int8_t level)
{
    filter.input(level * DEVIATION_HZ);
    phase = 0;
}

float Shaper::output()
{
    const float value = filter.output(phase);
    phase++;
    return value;
}
