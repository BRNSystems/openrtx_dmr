/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "core/crc.h"
#include "core/hostlink.h"
#include "core/slip.h"

/*
 * Frames of the host link, as scripts/rtxctl.py builds them: the same
 * vectors are in scripts/test_rtxctl.py, so the two ends stay in step.
 */
static const char PING_FRAME[] = "01012310";         // Ping, sequence 1
static const char PING_SLIP[] = "c001012310c0";
static const char ESCAPE_FRAME[] = "1107c0db00100c"; // END and ESC in data
static const char ESCAPE_SLIP[] = "c01107dbdcdbdd00100cc0";

static std::vector<uint8_t> fromHex(const std::string &hex)
{
    std::vector<uint8_t> out;

    for (size_t i = 0; (i + 1) < hex.size(); i += 2)
        out.push_back(std::stoi(hex.substr(i, 2), nullptr, 16));

    return out;
}

/**
 * Decode a byte stream; return the frames found.
 */
static std::vector<std::vector<uint8_t>>
decodeAll(const std::vector<uint8_t> &stream, const size_t bufSize)
{
    std::vector<uint8_t> buf(bufSize);
    std::vector<std::vector<uint8_t>> frames;
    struct slipDecoder dec;

    slip_initDecoder(&dec, buf.data(), buf.size());
    for (uint8_t byte : stream) {
        size_t len = slip_decode(&dec, byte);
        if (len > 0)
            frames.emplace_back(buf.begin(), buf.begin() + len);
    }

    return frames;
}

TEST_CASE("Host link frame CRC matches the PC tool", "[hostlink]")
{
    static const char CHECK[] = "123456789";
    REQUIRE(crc_ccitt(CHECK, 9) == 0x31C3);

    for (const char *hex : { PING_FRAME, ESCAPE_FRAME }) {
        std::vector<uint8_t> frame = fromHex(hex);
        size_t len = frame.size() - 2;
        uint16_t crc = (frame[len] << 8) | frame[len + 1];
        REQUIRE(crc_ccitt(frame.data(), len) == crc);
    }
}

TEST_CASE("SLIP encodes as the PC tool", "[hostlink][slip]")
{
    for (const auto &pair : { std::make_pair(PING_FRAME, PING_SLIP),
                              std::make_pair(ESCAPE_FRAME, ESCAPE_SLIP) }) {
        std::vector<uint8_t> frame = fromHex(pair.first);
        std::vector<uint8_t> out(SLIP_ENCODED_MAX(frame.size()));
        size_t len = slip_encode(frame.data(), frame.size(), out.data());
        out.resize(len);
        REQUIRE(out == fromHex(pair.second));
    }
}

TEST_CASE("SLIP decodes the PC tool's frames", "[hostlink][slip]")
{
    SECTION("Frames after noise, empty frames ignored")
    {
        std::vector<uint8_t> stream = { 'l', 'o', 'g', 0xC0, 0xC0 };
        std::vector<uint8_t> ping = fromHex(PING_SLIP);
        std::vector<uint8_t> esc = fromHex(ESCAPE_SLIP);
        stream.insert(stream.end(), ping.begin(), ping.end());
        stream.insert(stream.end(), esc.begin(), esc.end());

        auto frames = decodeAll(stream, 64);
        REQUIRE(frames.size() == 3);
        REQUIRE(frames[0] == std::vector<uint8_t>({ 'l', 'o', 'g' }));
        REQUIRE(frames[1] == fromHex(PING_FRAME));
        REQUIRE(frames[2] == fromHex(ESCAPE_FRAME));
    }

    SECTION("An oversized frame is dropped, the next one kept")
    {
        std::vector<uint8_t> stream(20, 0x55);
        stream.push_back(0xC0);
        std::vector<uint8_t> ping = fromHex(PING_SLIP);
        stream.insert(stream.end(), ping.begin(), ping.end());

        auto frames = decodeAll(stream, 8);
        REQUIRE(frames.size() == 1);
        REQUIRE(frames[0] == fromHex(PING_FRAME));
    }
}

TEST_CASE("Host link DMR bursts fit the packet buffer", "[hostlink]")
{
    // The bursts of HOSTLINK_CMD_SEND_DMR_BURSTS are copied into the data
    // of a struct dmrDataPacket; scripts/rtxctl.py has the same limit
    struct dmrDataPacket pkt;

    REQUIRE(HOSTLINK_MAX_BURSTS == 41);
    REQUIRE((HOSTLINK_MAX_BURSTS * DMR_DATA_BLOCK_BYTES) <= sizeof(pkt.data));
}
