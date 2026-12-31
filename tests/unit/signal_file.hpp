/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SIGNAL_FILE_H
#define SIGNAL_FILE_H

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

/**
 * Samples of a signal in tests/unit/assets/signals, a mono 16-bit WAV file
 * written by scripts/gen_signals.py.
 */
static inline std::vector<int16_t> readSignal(const std::string &name)
{
    static constexpr long HEADER = 44;
    std::vector<int16_t> samples;
    const std::string path = std::string(SIGNAL_DIR) + "/" + name;

    FILE *file = fopen(path.c_str(), "rb");
    REQUIRE(file != nullptr);
    REQUIRE(fseek(file, HEADER, SEEK_SET) == 0);
    int16_t sample;
    while (fread(&sample, sizeof(sample), 1, file) == 1)
        samples.push_back(sample);
    fclose(file);

    return samples;
}

#endif // SIGNAL_FILE_H
