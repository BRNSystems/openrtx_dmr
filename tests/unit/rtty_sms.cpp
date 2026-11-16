/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "protocols/data/rtty_sms.h"

TEST_CASE("RTTY SMS envelope round-trips IDs, sequence, and text",
          "[rtty][sms]")
{
    struct rtty_sms_packet sent = {};
    sent.source = 123456U;
    sent.destination = 765432U;
    sent.sequence = 19U;
    sent.text_length = 9U;
    std::strcpy(sent.text, "HELLO 123");
    char frame[RTTY_SMS_FRAME_SIZE + 1U];
    struct rtty_sms_packet received = {};

    REQUIRE(rtty_sms_encode(&sent, frame, sizeof(frame)));
    REQUIRE(std::strlen(frame) == RTTY_SMS_FRAME_SIZE);
    REQUIRE(rtty_sms_decode(frame, RTTY_SMS_FRAME_SIZE, &received));
    REQUIRE(received.source == sent.source);
    REQUIRE(received.destination == sent.destination);
    REQUIRE(received.sequence == sent.sequence);
    REQUIRE(received.text_length == sent.text_length);
    REQUIRE(std::strcmp(received.text, sent.text) == 0);
}

TEST_CASE("RTTY SMS envelope rejects corruption and unsupported text",
          "[rtty][sms]")
{
    struct rtty_sms_packet packet = {};
    packet.source = 1U;
    packet.destination = 2U;
    packet.sequence = 0U;
    packet.text_length = 3U;
    std::strcpy(packet.text, "OK!");
    char frame[RTTY_SMS_FRAME_SIZE + 1U];
    struct rtty_sms_packet received = {};

    REQUIRE(rtty_sms_encode(&packet, frame, sizeof(frame)));
    frame[20] = 'X';
    REQUIRE_FALSE(rtty_sms_decode(frame, RTTY_SMS_FRAME_SIZE, &received));

    packet.text[0] = '@';
    REQUIRE_FALSE(rtty_sms_encode(&packet, frame, sizeof(frame)));
}