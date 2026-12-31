/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>

#include "core/dmr_call.h"

static constexpr uint32_t OWN_ID = 2308092;
static constexpr uint32_t PEER_ID = 2308094;

TEST_CASE("The call heard last can be answered for a while", "[dmr][call]")
{
    struct dmrReply reply = {};
    REQUIRE_FALSE(dmrCall_replying(&reply, 0));

    dmrCall_heard(&reply, PEER_ID, OWN_ID, true, OWN_ID, DMR_REPLY_3S, 1000);
    REQUIRE(dmrCall_replying(&reply, 3999));
    REQUIRE_FALSE(dmrCall_replying(&reply, 4000));
    REQUIRE(reply.target.id == PEER_ID);
    REQUIRE(reply.target.privateCall);

    dmrCall_extend(&reply, DMR_REPLY_10S, 5000);
    REQUIRE(dmrCall_replying(&reply, 14999));

    dmrCall_heard(&reply, PEER_ID, 91, false, OWN_ID, DMR_REPLY_5S, 5000);
    REQUIRE(reply.target.id == 91);
    REQUIRE_FALSE(reply.target.privateCall);
}

TEST_CASE("Calls that are not answered", "[dmr][call]")
{
    struct dmrReply reply = {};

    // Between others, switched off, unknown caller, setting out of range
    dmrCall_heard(&reply, PEER_ID, 5, true, OWN_ID, DMR_REPLY_5S, 1000);
    REQUIRE_FALSE(dmrCall_replying(&reply, 1000));
    dmrCall_heard(&reply, PEER_ID, 91, false, OWN_ID, DMR_REPLY_OFF, 1000);
    REQUIRE_FALSE(dmrCall_replying(&reply, 1000));
    dmrCall_heard(&reply, 0, 91, false, OWN_ID, DMR_REPLY_5S, 1000);
    REQUIRE_FALSE(dmrCall_replying(&reply, 1000));
    dmrCall_heard(&reply, PEER_ID, 91, false, OWN_ID, 7, 1000);
    REQUIRE_FALSE(dmrCall_replying(&reply, 1000));
}

TEST_CASE("Target typed in for a channel", "[dmr][call]")
{
    channel_t ch = {};
    ch.rx_frequency = 433500000;
    ch.dmr.contact_index = 3;
    struct dmrCallTarget target = { 91, false, 0 };
    struct dmrCallTarget got = {};

    dmrCall_clearQuick();
    REQUIRE_FALSE(dmrCall_getQuick(&ch, &got));
    REQUIRE(dmrCall_setQuick(&ch, &target) == 0);
    REQUIRE(dmrCall_getQuick(&ch, &got));
    REQUIRE(got.id == 91);

    target.id = 0;
    REQUIRE(dmrCall_setQuick(&ch, &target) == -EINVAL);
    target.id = DMR_CALL_ID_MAX + 1;
    REQUIRE(dmrCall_setQuick(&ch, &target) == -EINVAL);

    // Not for another channel or contact, but still there after a look at it
    channel_t other = ch;
    other.dmr.contact_index = 4;
    REQUIRE_FALSE(dmrCall_getQuick(&other, &got));
    other = ch;
    other.rx_frequency = 433600000;
    REQUIRE_FALSE(dmrCall_getQuick(&other, &got));
    REQUIRE(dmrCall_getQuick(&ch, &got));
    dmrCall_clearQuick();
    REQUIRE_FALSE(dmrCall_getQuick(&ch, &got));
}

TEST_CASE("The timeslot of a target comes before the channel's", "[dmr][call]")
{
    channel_t ch = {};
    ch.rx_frequency = 433500000;
    ch.dmr.dmr_timeslot = 1;
    const struct dmrCallTarget target = { 91, false, 2 };

    dmrCall_clearQuick();
    REQUIRE(dmrCall_slot(&ch) == 1);
    REQUIRE(dmrCall_setQuick(&ch, &target) == 0);
    REQUIRE(dmrCall_slot(&ch) == 2);

    channel_t other = ch;
    other.rx_frequency = 433600000;
    REQUIRE(dmrCall_slot(&other) == 1);

    // The user changes the slot: the target stays, without its own
    struct dmrCallTarget got = {};
    dmrCall_clearSlot();
    REQUIRE(dmrCall_slot(&ch) == 1);
    REQUIRE(dmrCall_getQuick(&ch, &got));
    REQUIRE(got.id == 91);

    const struct dmrCallTarget plain = { 92, false, 0 };
    REQUIRE(dmrCall_setQuick(&ch, &plain) == 0);
    ch.dmr.dmr_timeslot = 2;
    REQUIRE(dmrCall_slot(&ch) == 2);
    dmrCall_clearQuick();
}

TEST_CASE("Tones wanted by the setting", "[dmr][call]")
{
    dmrCall_takeTone();
    dmrCall_postTone(DMR_CALL_TONE_END, DMR_TONES_OFF);
    REQUIRE(dmrCall_takeTone() == DMR_CALL_TONE_NONE);
    dmrCall_postTone(DMR_CALL_TONE_PERMIT, DMR_TONES_RX);
    REQUIRE(dmrCall_takeTone() == DMR_CALL_TONE_NONE);
    dmrCall_postTone(DMR_CALL_TONE_DENIED, DMR_TONES_RX);
    REQUIRE(dmrCall_takeTone() == DMR_CALL_TONE_DENIED);
    REQUIRE(dmrCall_takeTone() == DMR_CALL_TONE_NONE);
    dmrCall_postTone(DMR_CALL_TONE_PERMIT, DMR_TONES_ALL);
    REQUIRE(dmrCall_takeTone() == DMR_CALL_TONE_PERMIT);
}
