/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "core/pack.h"
#include "protocols/data/dmr_udp.h"
#include "protocols/data/net_pack.h"

static constexpr uint32_t SRC = 2308092;
static constexpr uint32_t DST = 2308093;

static std::vector<uint8_t> bytesOf(const std::string &text)
{
    return std::vector<uint8_t>(text.begin(), text.end());
}

/**
 * Compress, expand, compare.
 *
 * @return compressed size.
 */
static size_t roundTrip(const std::vector<uint8_t> &data)
{
    std::vector<uint8_t> packed(2 * PACK_INPUT_MAX);
    std::vector<uint8_t> out(data.size());
    const size_t len = pack_compress(data.data(), data.size(), packed.data(),
                                     packed.size());
    REQUIRE((len > 0) == !data.empty());
    REQUIRE(pack_expand(packed.data(), len, out.data(), out.size())
            == static_cast<ssize_t>(data.size()));
    REQUIRE(out == data);
    return len;
}

TEST_CASE("Data is the same after compressing and expanding", "[pack]")
{
    std::mt19937 rng(1);

    for (size_t size = 0; size <= PACK_INPUT_MAX; size++) {
        std::vector<uint8_t> noise(size);
        std::vector<uint8_t> few(size);
        for (size_t i = 0; i < size; i++) {
            noise[i] = rng();
            few[i] = rng() % 3;
        }
        roundTrip(noise);
        roundTrip(few);
        roundTrip(std::vector<uint8_t>(size, 7));
    }

    // 1 byte and copies of up to 130
    REQUIRE(roundTrip(std::vector<uint8_t>(500, 0)) < 15);
    REQUIRE(roundTrip(bytesOf("name,lat,lon\nhome,48.1,17.1\nhut,48.2,17.2\n"
                              "home2,48.1,17.3\nhut2,48.2,17.4\n"))
            < 65);
}

TEST_CASE("Damaged compressed data does no harm", "[pack]")
{
    std::mt19937 rng(2);
    std::vector<uint8_t> out(100);

    for (int i = 0; i < 200000; i++) {
        std::vector<uint8_t> in(rng() % 40);
        for (uint8_t &byte : in)
            byte = rng();
        const ssize_t len = pack_expand(in.data(), in.size(), out.data(),
                                        out.size());
        REQUIRE(
            ((len == -EINVAL) || ((len >= 0) && (len <= (ssize_t)out.size()))));
    }

    // Further back than the start, and the second byte of a copy missing
    const uint8_t back[] = { 0x40, 1, 0x00, 0x80 };
    REQUIRE(pack_expand(back, sizeof(back), out.data(), 100) == -EINVAL);
    REQUIRE(pack_expand(back, 3, out.data(), 100) == -EINVAL);
}

TEST_CASE("Compression stops at the end of the buffer", "[pack]")
{
    std::vector<uint8_t> noise(100);
    std::mt19937 rng(3);
    for (uint8_t &byte : noise)
        byte = rng();

    for (size_t size = 0; size < 100; size++) {
        std::vector<uint8_t> out(size);
        REQUIRE(pack_compress(noise.data(), 100, out.data(), size) == 0);
    }
    REQUIRE(pack_compress(noise.data(), PACK_INPUT_MAX + 1, nullptr, 0) == 0);
}

static struct dmrDataPacket datagram(const std::vector<uint8_t> &payload)
{
    struct dmrDataPacket pkt = {};
    pkt.src = SRC;
    pkt.dst = DST;
    memcpy(pkt.data + DMR_UDP_HEADER_BYTES, payload.data(), payload.size());
    dmrUdp_wrap(&pkt, payload.size(), SRC, DST, 50711, 77);
    return pkt;
}

TEST_CASE("Shorter IP packets are the same after the link", "[netpack]")
{
    std::mt19937 rng(4);
    std::vector<uint8_t> noise(300);
    for (uint8_t &byte : noise)
        byte = rng();

    const std::vector<uint8_t> payloads[] = {
        bytesOf("x"),
        bytesOf(std::string(200, 'a')),
        noise,
    };
    for (const std::vector<uint8_t> &payload : payloads) {
        const struct dmrDataPacket sent = datagram(payload);
        struct dmrDataPacket pkt = sent;
        struct dmrDataPacket got;
        uint8_t out[NET_PACK_MAX];

        const size_t len = netPack_make(&pkt, DMR_UDP_COMPRESS_AUTO, out);
        REQUIRE(len > 0);
        REQUIRE(len < sent.len);
        REQUIRE(netPack_read(&got, out, len));
        REQUIRE(got.src == SRC);
        REQUIRE(got.dst == DST);
        REQUIRE(got.sap == DMR_SAP_IP);
        REQUIRE(got.len == sent.len);
        REQUIRE(memcmp(got.data, sent.data, sent.len) == 0);
    }
}

TEST_CASE("IP packets that cannot be shorter stay as they are", "[netpack]")
{
    std::mt19937 rng(5);
    std::vector<uint8_t> noise(100);
    for (uint8_t &byte : noise)
        byte = rng();

    uint8_t out[NET_PACK_MAX];
    const struct dmrDataPacket sent = datagram(noise);
    struct dmrDataPacket pkt = sent;
    REQUIRE(netPack_make(&pkt, DMR_UDP_COMPRESS_OFF, out) == 0);
    REQUIRE(memcmp(&pkt, &sent, sizeof(pkt)) == 0);

    // Not UDP: only the contents could be shorter
    pkt.data[9] = 6;
    const struct dmrDataPacket tcp = pkt;
    REQUIRE(netPack_make(&pkt, DMR_UDP_COMPRESS_ALL, out) == 0);
    REQUIRE(memcmp(&pkt, &tcp, sizeof(pkt)) == 0);
}

TEST_CASE("Damaged shorter IP packets do no harm", "[netpack]")
{
    std::mt19937 rng(6);
    struct dmrDataPacket pkt = datagram(bytesOf(std::string(200, 'b')));
    struct dmrDataPacket got;
    uint8_t good[NET_PACK_MAX];
    const size_t len = netPack_make(&pkt, DMR_UDP_COMPRESS_AUTO, good);

    REQUIRE_FALSE(netPack_read(&got, good, NET_PACK_HEADER));
    for (int i = 0; i < 100000; i++) {
        // On the heap, for the address sanitizer
        std::vector<uint8_t> bad(good, good + 1 + (rng() % len));
        bad[rng() % bad.size()] = rng();
        if (bad.size() > NET_PACK_HEADER)
            bad[2] = rng() % 4;
        if (netPack_read(&got, bad.data(), bad.size()))
            REQUIRE(got.len <= DMR_DATA_MTU);
    }
}
