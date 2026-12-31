/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/DfmReceiver.hpp"

#include <algorithm>
#include <cstring>

static constexpr uint8_t HEADER_BITS = 16;

DfmReceiver::DfmReceiver()
    : bits({ BIT_SAMPLES, DFM_HEADER, HEADER_BITS, 0, DFM_FRAME_BITS })
{
    reset();
}

DfmReceiver::~DfmReceiver()
{
}

void DfmReceiver::reset()
{
    bits.reset();
    memset(&tracker, 0, sizeof(tracker));
    line.fill(0);
    newSum = 0;
    oldSum = 0;
    quiet = GONE;
    pos = 0;
}

bool DfmReceiver::sample(const int16_t in, struct sondeData *data)
{
    const int32_t half = line[(pos + HALF_BIT) % LINE];

    newSum += in - half;
    oldSum += half - line[pos];
    line[pos] = in;
    pos = (pos + 1) % LINE;

    if (quiet < GONE) {
        quiet++;
        if (quiet == GONE)
            memset(&tracker, 0, sizeof(tracker));
    }

    const int32_t value = (oldSum - newSum) / SCALE;
    const int16_t clipped = static_cast<int16_t>(
        std::max<int32_t>(INT16_MIN, std::min<int32_t>(INT16_MAX, value)));
    if (!bits.update(clipped))
        return false;

    struct dfmFrame frame;
    if (dfm_decode(bits.frame(), &frame) < 0)
        return false;

    quiet = 0;
    return dfm_track(&tracker, &frame, data);
}

bool DfmReceiver::update(const int16_t *samples, const size_t count,
                         struct sondeData *data)
{
    bool found = false;

    for (size_t i = 0; i < count; i++) {
        if (sample(samples[i], data))
            found = true;
    }

    return found;
}
