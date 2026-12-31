/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <malloc.h>
#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/allocator_interface.h>
#endif

#include "rtx/OpMode_APRS.hpp"
#include "rtx/OpMode_Sonde.hpp"

static constexpr int CYCLES = 3;

/**
 * Bytes currently allocated on the heap. Under the address sanitizer the
 * libc counters do not see the allocations, so ask the sanitizer.
 */
static size_t heapInUse()
{
#if defined(__SANITIZE_ADDRESS__)
    return __sanitizer_get_current_allocated_bytes();
#else
    return mallinfo2().uordblks;
#endif
}

TEST_CASE("APRS decoder state is not inside the static OpMode",
          "[rtx][aprs][heap]")
{
    REQUIRE(sizeof(OpMode_APRS) < sizeof(struct ax25_afsk_decoder));
}

TEST_CASE("APRS decoder state is allocated on enable, freed on disable",
          "[rtx][aprs][heap]")
{
    OpMode_APRS mode;

    for (int i = 0; i < CYCLES; i++) {
        const size_t before = heapInUse();

        mode.enable();
        REQUIRE(heapInUse() >= before + sizeof(struct ax25_afsk_decoder));

        mode.disable();
        REQUIRE(heapInUse() == before);
    }
}

TEST_CASE("Sonde receiver is allocated on enable, freed on disable",
          "[rtx][sonde][heap]")
{
    REQUIRE(sizeof(OpMode_Sonde) < 64);
    OpMode_Sonde mode;

    // The libc counts the small freed blocks in its cache as in use, up to
    // seven of a size, and calloc() takes none from there: fill it first
    for (int i = 0; i < 8; i++) {
        mode.enable();
        mode.disable();
    }

    const size_t before = heapInUse();
    mode.enable();
    const size_t during = heapInUse();
    mode.disable();
    const size_t after = heapInUse();

    REQUIRE(during >= before + sizeof(Rs41Demodulator));
    REQUIRE(after == before);
}
