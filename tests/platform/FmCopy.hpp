/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FMCOPY_H
#define FMCOPY_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>
#include <vector>

namespace FmCopy
{

/**
 * Baseband as the radio's own FM demodulator gives it: a 24 kHz baseband
 * low-passed to 2.75 kHz, the band of the HR_C6000 FM copy
 * (docs/hardware-facts.md section 4a), and taken at 8 kHz.
 *
 * @param baseband: 24 kHz baseband.
 * @return 8 kHz baseband.
 */
std::vector<int16_t> baseband8k(const std::vector<int16_t> &baseband);

} // namespace FmCopy

#endif // FMCOPY_H
