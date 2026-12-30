/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/usb_sound.h"

/* On its own: the rings, once allocated by another test, stay */

TEST_CASE("USB sound without memory is silent", "[usb_sound]")
{
    const int16_t samples[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    int16_t out[USB_SOUND_RATE_48K / 1000 + 1];
    for (int i = 0; i < 1000; i++) {
        usbSound_push(samples, 8);
        usbSound_received(samples, 8);
    }

    size_t len = usbSound_packet(out);
    for (size_t i = 0; i < len; i++)
        REQUIRE(out[i] == 0);
    int16_t block[160];
    REQUIRE(usbSound_txSamples(block, 160));
    for (int16_t sample : block)
        REQUIRE(sample == 0);
}
