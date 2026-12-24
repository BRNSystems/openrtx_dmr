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
