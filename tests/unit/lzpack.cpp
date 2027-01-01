/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "core/lzpack.h"

static constexpr size_t PACKET = 240;

/*
 * Pack all of data in packets, each unpacked after the ones before it, as the
 * transfer does. Returns the number of packets.
 */
static size_t roundTrip(const std::vector<uint8_t> &data)
{
    std::vector<uint8_t> there;
    size_t packets = 0;

    while (there.size() < data.size()) {
        const size_t pos = there.size();
        const size_t known = (pos < LZPACK_WINDOW) ? pos : LZPACK_WINDOW;
        const size_t left = data.size() - pos;
        const size_t more = (left < LZPACK_BLOCK) ? left : LZPACK_BLOCK;
        uint8_t out[PACKET];
        size_t outLen = 0;

        const size_t used = lzpack_pack(data.data() + pos - known, known,
                                        known + more, out, sizeof(out),
                                        &outLen);
        REQUIRE(used > 0);
        REQUIRE(used <= more);
        REQUIRE(outLen <= sizeof(out));

        std::vector<uint8_t> buf(known + used);
        memcpy(buf.data(), there.data() + pos - known, known);
        REQUIRE(lzpack_unpack(out, outLen, buf.data(), known, buf.size())
                == (ssize_t)used);
        there.insert(there.end(), buf.begin() + known, buf.end());
        packets++;
    }

    REQUIRE(there == data);
    return packets;
}

static std::vector<uint8_t> noise(const size_t n)
{
    std::vector<uint8_t> v(n);
    uint32_t x = 99;

    for (auto &b : v) {
        x = (x * 1103515245U) + 12345U;
        b = (uint8_t)(x >> 16);
    }
    return v;
}

TEST_CASE("What is packed comes out as it was", "[lzpack]")
{
    REQUIRE(roundTrip({}) == 0);
    REQUIRE(roundTrip({ 7 }) == 1);
    REQUIRE(roundTrip(std::vector<uint8_t>(40960, 0)) == 20);
    REQUIRE(roundTrip(noise(5000)) > 5000 / PACKET);

    std::string table;
    for (int i = 0; i < 200; i++)
        table += std::to_string(i) + ",Channel " + std::to_string(i)
               + ",FM,145." + std::to_string(500 + i) + ",145.000,High,25\n";
    const std::vector<uint8_t> bytes(table.begin(), table.end());
    REQUIRE(roundTrip(bytes) * 2 < bytes.size() / PACKET);
}

TEST_CASE("Damaged packets do no harm", "[lzpack]")
{
    std::vector<uint8_t> buf(64);

    // A copy from before the beginning, one cut short, one too long
    const uint8_t before[] = { 0x01, 0x00, 0x00 };
    const uint8_t cut[] = { 0x02, 'a', 0x00 };
    const uint8_t longer[] = { 0x02, 'a', 0x00, 0xF8, 0x00 };
    REQUIRE(lzpack_unpack(before, 3, buf.data(), 0, 64) == -EBADMSG);
    REQUIRE(lzpack_unpack(cut, 3, buf.data(), 0, 64) == -EBADMSG);
    REQUIRE(lzpack_unpack(longer, 4, buf.data(), 0, 8) == -EBADMSG);

    for (int seed = 0; seed < 500; seed++) {
        const std::vector<uint8_t> in = noise(40 + (seed % 200));
        std::vector<uint8_t> out(256);
        lzpack_unpack(in.data() + (seed % 37), 3 + (seed % 200) / 8,
                      out.data(), seed % 256, out.size());
    }
}
