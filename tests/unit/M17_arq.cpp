/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <vector>

#include "protocols/M17/PacketArq.hpp"

using namespace M17;

static constexpr uint32_t A = 0x123456;
static constexpr uint32_t B = 0xABCDEF;
static constexpr size_t FRAMES = 21;

/**
 * Send what the sender has to a receiver, but for the frames lost.
 *
 * @return numbers of the frames sent.
 */
static std::vector<size_t> transmit(ArqSender &sender, ArqReceiver &receiver,
                                    const std::vector<size_t> &lost)
{
    meta_t meta;
    sender.begin().store(meta);
    ArqInfo info;
    REQUIRE(info.load(meta));
    receiver.begin(info);

    std::vector<size_t> sent;
    size_t frame;
    while (sender.next(frame)) {
        sent.push_back(frame);
        bool gone = false;
        for (size_t l : lost)
            gone |= (l == frame);
        const bool last = (frame == (FRAMES - 1));
        size_t index;
        if (!gone && receiver.place(last ? 7 : frame, last, index)) {
            REQUIRE(index == frame);
            receiver.add(index, 0);
        }
    }

    sender.sent(0);
    return sent;
}

static void answer(ArqSender &sender, ArqReceiver &receiver)
{
    ArqInfo info;
    REQUIRE(receiver.takeAnswer(B, info));
    meta_t meta;
    info.store(meta);
    REQUIRE(info.load(meta));
    sender.answer(info);
}

TEST_CASE("Only lost M17 frames are sent again", "[m17][arq]")
{
    ArqSender sender;
    ArqReceiver receiver;
    int result = 1;

    sender.start(A, B, FRAMES, ArqSender::TRIES, 1000);
    REQUIRE(sender.ready());
    REQUIRE(transmit(sender, receiver, { 3, 20 }).size() == FRAMES);
    REQUIRE_FALSE(receiver.full());
    answer(sender, receiver);

    REQUIRE(sender.ready());
    REQUIRE(transmit(sender, receiver, {}) == std::vector<size_t>({ 3, 20 }));
    REQUIRE(receiver.full());
    receiver.checked(true);
    REQUIRE_FALSE(receiver.full());
    answer(sender, receiver);

    REQUIRE(sender.poll(1, result));
    REQUIRE(result == 0);
    REQUIRE_FALSE(sender.busy());
    REQUIRE(sender.firstLost() == 2);
}

TEST_CASE("A packet is not taken twice when its answer is lost", "[m17][arq]")
{
    ArqSender sender;
    ArqReceiver receiver;
    int result = 1;

    sender.start(A, B, FRAMES, ArqSender::TRIES, 1000);
    transmit(sender, receiver, {});
    REQUIRE(receiver.full());
    receiver.checked(true);

    REQUIRE_FALSE(sender.poll(ArqSender::ANSWER_MS - 1, result));
    REQUIRE_FALSE(sender.poll(ArqSender::ANSWER_MS, result));
    REQUIRE(sender.ready());
    transmit(sender, receiver, {});
    REQUIRE_FALSE(receiver.full());
    answer(sender, receiver);
    REQUIRE(sender.poll(1, result));
    REQUIRE(result == 0);

    // The next packet is a new one
    sender.start(A, B, FRAMES, ArqSender::TRIES, 1000);
    transmit(sender, receiver, {});
    REQUIRE(receiver.full());
}

TEST_CASE("A silent radio ends the tries", "[m17][arq]")
{
    ArqSender sender;
    int result = 0;
    int tries = 0;

    sender.start(A, B, FRAMES, ArqSender::TRIES, 1000);
    while (!sender.poll(ArqSender::ANSWER_MS, result)) {
        REQUIRE(sender.ready());
        sender.begin();
        sender.sent(0);
        tries++;
    }

    REQUIRE(tries == ArqSender::TRIES);
    REQUIRE(result == -ETIMEDOUT);
    REQUIRE(sender.firstLost() == FRAMES);
}

TEST_CASE("After a wrong CRC all frames are asked for", "[m17][arq]")
{
    ArqSender sender;
    ArqReceiver receiver;

    sender.start(A, B, FRAMES, ArqSender::TRIES, 1000);
    transmit(sender, receiver, {});
    receiver.checked(false);
    answer(sender, receiver);
    REQUIRE(transmit(sender, receiver, {}).size() == FRAMES);
    REQUIRE(receiver.full());
}

TEST_CASE("After a wrong CRC the worst frames are asked for", "[m17][arq]")
{
    ArqSender sender;
    ArqReceiver receiver;

    sender.start(A, B, FRAMES, ArqSender::TRIES, 1000);
    transmit(sender, receiver, {});
    receiver.add(4, 20);
    receiver.add(5, 9);
    receiver.add(6, 10);
    receiver.checked(false);
    answer(sender, receiver);
    REQUIRE(transmit(sender, receiver, {}) == std::vector<size_t>({ 4, 6 }));
    REQUIRE(receiver.full());
}

TEST_CASE("Blocks and answers for others are ignored", "[m17][arq]")
{
    ArqSender sender;
    ArqReceiver receiver;
    ArqInfo info;
    meta_t meta = {};

    REQUIRE_FALSE(info.load(meta));
    sender.start(A, B, FRAMES, ArqSender::TRIES, 1000);
    transmit(sender, receiver, { 1 });
    REQUIRE_FALSE(receiver.takeAnswer(A, info));
    REQUIRE(receiver.takeAnswer(B, info));
    REQUIRE_FALSE(receiver.takeAnswer(B, info));

    info.seq++;
    sender.answer(info);
    REQUIRE_FALSE(sender.ready());

    // Frames that cannot be in the packet
    info.frames = UINT64_C(1) << FRAMES;
    info.store(meta);
    REQUIRE_FALSE(info.load(meta));
}
