/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "core/msg_delivery.h"
#include "protocols/data/aprs.h"

/**
 * Seconds at which a message is sent, and at which it is given up.
 */
struct Run {
    std::vector<int> sent;
    int over = -1;

    Run(const uint8_t repeat, const bool blocked = false)
    {
        struct msgDelivery d;
        msgDelivery_start(&d, 7, repeat);
        msgDelivery_sent(&d, 0);
        sent.push_back(0);
        for (int s = 1; s < 1000; s++) {
            if (msgDelivery_poll(&d, s * 1000LL) == MSG_DELIVERY_OVER) {
                REQUIRE(over == -1);
                over = s;
            }
            if (d.due && !blocked) {
                msgDelivery_sent(&d, s * 1000LL);
                sent.push_back(s);
            }
        }
    }
};

TEST_CASE("A message is sent again with growing pauses", "[sms][delivery]")
{
    Run once(MSG_REPEAT_OFF);
    REQUIRE(once.sent == std::vector<int>{ 0 });
    REQUIRE(once.over == 30);

    Run three(MSG_REPEAT_3);
    REQUIRE(three.sent == std::vector<int>{ 0, 10, 30, 70 });
    REQUIRE(three.over == 150);

    Run five(MSG_REPEAT_5);
    REQUIRE(five.sent.size() == 6);

    Run blocked(MSG_REPEAT_3, true);
    REQUIRE(blocked.sent.size() == 1);
    REQUIRE(blocked.over == 130);
}

TEST_CASE("A message is confirmed once, also late", "[sms][delivery]")
{
    struct msgDelivery d;

    msgDelivery_start(&d, 7, MSG_REPEAT_3);
    REQUIRE(msgDelivery_confirm(&d) == false);
    msgDelivery_sent(&d, 0);
    REQUIRE(msgDelivery_confirm(&d));
    REQUIRE(msgDelivery_confirm(&d) == false);
    msgDelivery_sent(&d, 5);
    REQUIRE(msgDelivery_poll(&d, 60000) == MSG_DELIVERY_IDLE);
    REQUIRE(d.due == false);

    msgDelivery_start(&d, 8, MSG_REPEAT_OFF);
    msgDelivery_sent(&d, 0);
    REQUIRE(msgDelivery_poll(&d, 30000) == MSG_DELIVERY_OVER);
    REQUIRE(msgDelivery_confirm(&d));

    // One without a tag is not followed
    msgDelivery_start(&d, 0, MSG_REPEAT_3);
    msgDelivery_sent(&d, 0);
    REQUIRE(msgDelivery_poll(&d, 60000) == MSG_DELIVERY_IDLE);
    REQUIRE(msgDelivery_confirm(&d) == false);
}

TEST_CASE("APRS messages carry a number", "[aprs][delivery]")
{
    char info[12U + APRS_MESSAGE_MAX_LENGTH + APRS_MESSAGE_NUMBER_SIZE];
    uint32_t number = 0;
    bool rejected = false;

    // The example of APRS 1.0.1 chapter 14, with our three digits
    REQUIRE(aprs_format_message("WU2Z", "Testing", info, sizeof(info)));
    REQUIRE(aprs_add_message_number(info, sizeof(info), 3));
    REQUIRE(std::string(info) == ":WU2Z     :Testing{003");
    REQUIRE(aprs_add_message_number(info, sizeof(info), 0) == false);
    REQUIRE(aprs_add_message_number(info, sizeof(info), 1000) == false);

    // The longest message still has room for it
    const std::string longest(APRS_MESSAGE_MAX_LENGTH, 'x');
    REQUIRE(aprs_format_message("WU2Z", longest.c_str(), info, sizeof(info)));
    REQUIRE(aprs_add_message_number(info, sizeof(info), 999));

    REQUIRE(aprs_decode_ack("ack003", &number, &rejected));
    REQUIRE(number == 3);
    REQUIRE(rejected == false);
    REQUIRE(aprs_decode_ack("rej12345", &number, &rejected));
    REQUIRE(number == 12345);
    REQUIRE(rejected);
    for (const char *text : { "ack", "ack 1", "acknow", "ack123456", "a", "" })
        REQUIRE(aprs_decode_ack(text, &number, &rejected) == false);
}
