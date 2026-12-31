/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "core/data_heard.h"

TEST_CASE("Data heard keeps the start of the last packet", "[script][data]")
{
    uint8_t packet[40];
    struct dataHeard heard = {};
    char text[2 * DATA_HEARD_BYTES + 1];

    dataHeard_last(&heard);
    REQUIRE(heard.generation == 0);

    for (size_t i = 0; i < sizeof(packet); i++)
        packet[i] = 0xA0 + i;
    heard.kind = "dmr";
    heard.from = 1234;
    heard.len = sizeof(packet);
    dataHeard_note(&heard, packet);

    struct dataHeard last;
    dataHeard_last(&last);
    REQUIRE(last.generation == 1);
    REQUIRE(last.from == 1234);
    REQUIRE(last.len == 40);
    dataHeard_hex(&last, text, sizeof(text));
    REQUIRE(strlen(text) == 66);
    REQUIRE(strncmp(text, "a0a1a2", 6) == 0);

    // A short one, and an empty one
    heard.len = 2;
    dataHeard_note(&heard, packet);
    dataHeard_last(&last);
    dataHeard_hex(&last, text, sizeof(text));
    REQUIRE(strcmp(text, "a0a1") == 0);
    dataHeard_hex(&last, text, 4);
    REQUIRE(strcmp(text, "a0") == 0);

    heard.len = 0;
    dataHeard_note(&heard, packet);
    dataHeard_last(&last);
    dataHeard_hex(&last, text, sizeof(text));
    REQUIRE(last.generation == 3);
    REQUIRE(text[0] == '\0');
}
