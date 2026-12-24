/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/NVM/block_flags.h"

size_t blockFlags_count(const uint32_t *flags, const size_t words)
{
    size_t used = 0;

    for (size_t i = 0; i < words; i++) {
        if (flags[i] != 0) {
            // Cleared bits below the lowest set one
            used += __builtin_ctz(flags[i]);
            break;
        }

        used += BLOCK_FLAGS_PER_WORD;
    }

    return used;
}
