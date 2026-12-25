/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/SSTV/Discriminator.hpp"

#include <cmath>

using namespace SSTV;

/*
 * Windowed-sinc low-pass filters (scipy.signal.firwin):
 * - decimator: 24 taps, cutoff 3900 Hz at 24 kHz, Blackman window:
 *   -0.5 dB at 2400 Hz, -25 dB at 5400 Hz, so that nothing folds into the
 *   SSTV band at 8 kHz by more than -25 dB;
 * - channel: 16 taps, cutoff 1400 Hz at 8 kHz, Hamming window: -0.5 dB at
 *   800 Hz (the widest offset from 1700 Hz is 600 Hz), -50 dB at 2800 Hz,
 *   where the mixer image of 1100 Hz falls.
 */
const std::array<float, 24> Discriminator::DECIMATOR_TAPS = {
    0.0f,
    -2.01126868e-04f,
    -2.69108233e-04f,
    1.86193515e-03f,
    5.98579325e-03f,
    4.14992314e-03f,
    -1.34282877e-02f,
    -3.68971600e-02f,
    -2.59442471e-02f,
    5.82835685e-02f,
    1.97835149e-01f,
    3.08623560e-01f,
    3.08623560e-01f,
    1.97835149e-01f,
    5.82835685e-02f,
    -2.59442471e-02f,
    -3.68971600e-02f,
    -1.34282877e-02f,
    4.14992314e-03f,
    5.98579325e-03f,
    1.86193515e-03f,
    -2.69108233e-04f,
    -2.01126868e-04f,
    0.0f,
};

const std::array<float, 16> Discriminator::CHANNEL_TAPS = {
    3.12351892e-03f,  4.44096120e-03f,  -3.12381067e-03f, -2.72483883e-02f,
    -3.45871787e-02f, 3.73585876e-02f,  1.92146812e-01f,  3.27889498e-01f,
    3.27889498e-01f,  1.92146812e-01f,  3.73585876e-02f,  -3.45871787e-02f,
    -2.72483883e-02f, -3.12381067e-03f, 4.44096120e-03f,  3.12351892e-03f,
};

constexpr uint32_t Discriminator::INPUT_RATE;
constexpr uint32_t Discriminator::OUTPUT_RATE;

static constexpr float TWO_PI = 6.28318530717958647692f;

// e^(-j 2 pi 1700 / 8000), one mixer step
static constexpr float ROT_I = 0.233445364f;
static constexpr float ROT_Q = -0.972369920f;

Discriminator::Discriminator()
    : decimator(DECIMATOR_TAPS), channelI(CHANNEL_TAPS), channelQ(CHANNEL_TAPS)
{
    reset();
}

Discriminator::~Discriminator()
{
}

void Discriminator::reset()
{
    dsp_resetState(dc);
    decimator.reset();
    channelI.reset();
    channelQ.reset();
    loI = 1.0f;
    loQ = 0.0f;
    prevI = 0.0f;
    prevQ = 0.0f;
    decimPhase = 0;
    loStep = 0;
}

bool Discriminator::sample(const int16_t input, int16_t &frequency)
{
    const int16_t centred = dsp_dcBlockFilter(&dc, input);
    const float filtered = decimator(static_cast<float>(centred));

    decimPhase++;
    if (decimPhase < DECIMATION)
        return false;

    decimPhase = 0;

    /*
     * Mix down with a rotating phasor. 1700 Hz at 8 kHz returns to phase
     * zero after exactly LO_PERIOD samples: restart it there, so that its
     * rounding error never builds up.
     */
    const float i = channelI(filtered * loI);
    const float q = channelQ(filtered * loQ);

    loStep++;
    if (loStep >= LO_PERIOD) {
        loStep = 0;
        loI = 1.0f;
        loQ = 0.0f;
    } else {
        const float nextI = loI * ROT_I - loQ * ROT_Q;
        loQ = loI * ROT_Q + loQ * ROT_I;
        loI = nextI;
    }

    // Phase step: arg(z[n] * conj(z[n - 1]))
    const float dot = i * prevI + q * prevQ;
    const float cross = q * prevI - i * prevQ;
    prevI = i;
    prevQ = q;

    const float step = std::atan2(cross, dot);
    const float hz = CENTER + step * (OUTPUT_RATE / TWO_PI);
    frequency = static_cast<int16_t>(std::lrint(hz));

    return true;
}
