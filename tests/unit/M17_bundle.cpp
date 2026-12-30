/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <random>
#include <vector>

#include "protocols/M17/Bundle.hpp"

using namespace M17;

static std::vector<uint8_t> bytesOf(const size_t len, const uint8_t seed)
{
    std::vector<uint8_t> data(len);
    for (size_t i = 0; i < len; i++)
        data[i] = seed + (i * 7);
    return data;
}

static bool add(LongPacket &bundle, const std::vector<uint8_t> &data)
{
    Packet packet;
    REQUIRE(packet.build(PacketProtocol::IPV4, data.data(), data.size()));
    return Bundle::add(bundle, packet);
}

/// Read all packets, and compare them with those of bytesOf(lengths, index).
static void check(const LongPacket &bundle, const std::vector<size_t> &lengths)
{
    size_t pos = 0;
    Bundle::Item item;
    REQUIRE(Bundle::is(bundle));
    for (size_t i = 0; i < lengths.size(); i++) {
        REQUIRE(Bundle::next(bundle, pos, item));
        REQUIRE(item.protocol == PacketProtocol::IPV4);
        REQUIRE(std::vector<uint8_t>(item.data, item.data + item.len)
                == bytesOf(lengths[i], i));
    }
    REQUIRE_FALSE(Bundle::next(bundle, pos, item));
}

TEST_CASE("Six long packets fit in a bundle", "[m17][bundle]")
{
    LongPacket bundle;
    Bundle::start(bundle);
    REQUIRE(Bundle::is(bundle));
    for (size_t i = 0; i < 6; i++)
        REQUIRE(add(bundle, bytesOf(500, i)));
    REQUIRE_FALSE(add(bundle, bytesOf(1, 0)));
    check(bundle, { 500, 500, 500, 500, 500, 500 });
}

TEST_CASE("A bundle arrives whole, its frames in any order", "[m17][bundle]")
{
    std::mt19937 rng(1);

    for (const size_t size : { 48, 78, 126 }) {
        LongPacket sent;
        LongPacket received;
        Bundle::start(sent);
        add(sent, bytesOf(500, 0));
        add(sent, bytesOf(1, 1));
        add(sent, bytesOf(333, 2));

        std::vector<size_t> order(sent.frames(size));
        for (size_t i = 0; i < order.size(); i++)
            order[i] = i;
        std::shuffle(order.begin(), order.end(), rng);

        for (const size_t index : order) {
            PacketChunk chunk;
            sent.getChunk(index, size, chunk);
            REQUIRE(received.place(index, chunk, size));
        }
        REQUIRE(received.check());
        check(received, { 500, 1, 333 });
    }
}

TEST_CASE("A bundle too long for the speed loses packets at the end",
          "[m17][bundle]")
{
    LongPacket bundle;
    Bundle::start(bundle);
    for (size_t i = 0; i < 6; i++)
        add(bundle, bytesOf(200, i));

    // Identifier, mark and CRC, and 203 bytes for each
    REQUIRE(Bundle::trim(bundle, 5 + (6 * 203)) == 6);
    REQUIRE(Bundle::trim(bundle, 5 + (6 * 203) - 1) == 5);
    check(bundle, { 200, 200, 200, 200, 200 });
    REQUIRE(Bundle::trim(bundle, 825) == 4);
    check(bundle, { 200, 200, 200, 200 });
    REQUIRE(bundle.frames(25) <= MAX_PACKET_FRAMES);
    REQUIRE(bundle.check());

    // The first stays
    REQUIRE(Bundle::trim(bundle, 0) == 1);
    check(bundle, { 200 });
}

TEST_CASE("Other and damaged packets are no bundles", "[m17][bundle]")
{
    std::mt19937 rng(2);
    LongPacket packet;
    REQUIRE_FALSE(Bundle::is(packet));
    packet.build(PacketProtocol::RAW, "\x4F\xC5", 2);
    REQUIRE_FALSE(Bundle::is(packet));
    packet.build(PacketProtocol::RAW, "\x4F", 1);
    REQUIRE_FALSE(Bundle::is(packet));

    for (int i = 0; i < 20000; i++) {
        std::vector<uint8_t> data(2 + (rng() % 60));
        for (uint8_t &byte : data)
            byte = rng() % 8;
        data[0] = 0x4F;
        data[1] = 0xC6;
        packet.build(PacketProtocol::RAW, data.data(), data.size());

        size_t pos = 0;
        Bundle::Item item;
        while (Bundle::next(packet, pos, item))
            REQUIRE((item.data + item.len) <= (packet.data() + packet.size()));
    }
}
