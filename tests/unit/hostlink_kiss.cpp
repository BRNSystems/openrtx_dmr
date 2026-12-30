/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <vector>

#include "core/hostlink_kiss.h"

static struct ax25_address address(const char *call, const uint8_t ssid,
                                   const bool repeated = false)
{
    struct ax25_address a = {};
    std::strcpy(a.callsign, call);
    a.ssid = ssid;
    a.repeated = repeated;
    return a;
}

static const uint8_t INFO[] = { '!', '4', '9', '0', '3', '.', '5', '0' };

/** KISS port 0 frame of OM1ABC-7 to APRS via WIDE1-1, from the wire layout. */
static const std::vector<uint8_t> WIRE = {
    0x82, 0xA0, 0xA4, 0xA6, 0x40, 0x40, 0x60, // APRS, SSID 0
    0x9E, 0x9A, 0x62, 0x82, 0x84, 0x86, 0x6E, // OM1ABC, SSID 7
    0xAE, 0x92, 0x88, 0x8A, 0x62, 0x40, 0xE3, // WIDE1-1, H set, last
    0x03, 0xF0, '!',  '4',  '9',  '0',  '3',  '.', '5', '0',
};

static std::vector<uint8_t> frame()
{
    return WIRE;
}

TEST_CASE("KISS frame packs as AX.25 puts it on the wire", "[hostlink][kiss]")
{
    const struct ax25_address destination = address("APRS", 0);
    const struct ax25_address source = address("OM1ABC", 7);
    struct ax25_path path = {};
    path.address[0] = address("WIDE1", 1, true);
    path.length = 1;

    uint8_t out[HOSTLINK_KISS_FRAME_MAX];
    const size_t n = hostlink_kissPack(&destination, &source, &path, INFO,
                                       sizeof(INFO), out, sizeof(out));
    REQUIRE(n == WIRE.size());
    REQUIRE(std::vector<uint8_t>(out, out + n) == WIRE);
}

TEST_CASE("KISS frame without a path ends at the source", "[hostlink][kiss]")
{
    const struct ax25_address destination = address("APRS", 0);
    const struct ax25_address source = address("N0CALL", 0);
    uint8_t out[HOSTLINK_KISS_FRAME_MAX];

    const size_t n = hostlink_kissPack(&destination, &source, nullptr, INFO,
                                       sizeof(INFO), out, sizeof(out));
    REQUIRE(n == 16 + sizeof(INFO));
    REQUIRE((out[6] & 1) == 0);
    REQUIRE((out[13] & 1) == 1);
}

TEST_CASE("KISS frame unpacks to the same addresses", "[hostlink][kiss]")
{
    const std::vector<uint8_t> in = frame();
    struct ax25_address destination, source;
    struct ax25_path path;
    uint8_t info[HOSTLINK_KISS_INFO_MAX];
    size_t infoLength = 0;

    REQUIRE(hostlink_kissUnpack(in.data(), in.size(), &destination, &source,
                                &path, info, sizeof(info), &infoLength));
    REQUIRE(std::strcmp(destination.callsign, "APRS") == 0);
    REQUIRE(std::strcmp(source.callsign, "OM1ABC") == 0);
    REQUIRE(source.ssid == 7);
    REQUIRE(path.length == 1);
    REQUIRE(std::strcmp(path.address[0].callsign, "WIDE1") == 0);
    REQUIRE(path.address[0].ssid == 1);
    REQUIRE(path.address[0].repeated);
    REQUIRE(infoLength == sizeof(INFO));
    REQUIRE(std::memcmp(info, INFO, sizeof(INFO)) == 0);
}

TEST_CASE("KISS information may hold any byte, 256 at most", "[hostlink][kiss]")
{
    const struct ax25_address destination = address("APRS", 0);
    const struct ax25_address source = address("N0CALL", 0);
    std::vector<uint8_t> info(HOSTLINK_KISS_INFO_MAX);
    for (size_t i = 0; i < info.size(); i++)
        info[i] = (uint8_t)i; // includes 0xC0, 0xDB and 0x7E

    uint8_t out[HOSTLINK_KISS_FRAME_MAX];
    size_t n = hostlink_kissPack(&destination, &source, nullptr, info.data(),
                                 info.size(), out, sizeof(out));
    REQUIRE(n == 16 + 256);

    struct ax25_address d, s;
    struct ax25_path path;
    uint8_t back[HOSTLINK_KISS_INFO_MAX];
    size_t backLength;
    REQUIRE(hostlink_kissUnpack(out, n, &d, &s, &path, back, sizeof(back),
                                &backLength));
    REQUIRE(backLength == 256);
    REQUIRE(std::memcmp(back, info.data(), 256) == 0);

    info.push_back(0);
    REQUIRE(hostlink_kissPack(&destination, &source, nullptr, info.data(),
                              info.size(), out, sizeof(out))
            == 0);
}

TEST_CASE("KISS rejects what is not a well formed UI frame", "[hostlink][kiss]")
{
    struct ax25_address d, s;
    struct ax25_path path;
    uint8_t info[HOSTLINK_KISS_INFO_MAX];
    size_t infoLength;
    auto unpack = [&](const std::vector<uint8_t> &f) {
        return hostlink_kissUnpack(f.data(), f.size(), &d, &s, &path, info,
                                   sizeof(info), &infoLength);
    };

    REQUIRE(unpack(frame()));

    std::vector<uint8_t> f = frame();
    f[21] = 0x13; // I frame control, connected mode
    REQUIRE_FALSE(unpack(f));

    f = frame();
    f[22] = 0xCF; // another PID
    REQUIRE_FALSE(unpack(f));

    f = frame();
    f[6] |= 1; // destination marked last
    REQUIRE_FALSE(unpack(f));

    f = frame();
    f[20] &= ~1; // path never ends
    REQUIRE_FALSE(unpack(f));

    f = frame();
    f[0] = 'a' << 1; // lower case callsign
    REQUIRE_FALSE(unpack(f));

    f = frame();
    f[0] = 0x40; // blank callsign: space in front
    REQUIRE_FALSE(unpack(f));

    f = frame();
    f[2] = 0x40; // letter after a space
    f[1] = 0x40;
    REQUIRE_FALSE(unpack(f));

    f = frame();
    f.resize(15); // short
    REQUIRE_FALSE(unpack(f));

    f = frame();
    f.resize(22); // no PID
    REQUIRE_FALSE(unpack(f));

    // Nine digipeaters
    f.assign(WIRE.begin(), WIRE.begin() + 13);
    f.push_back(0x60);
    for (int i = 0; i < 9; i++) {
        const uint8_t hop[] = {
            0xAE, 0x92, 0x88, 0x8A, 0x62, 0x40, (uint8_t)(i == 8 ? 0x63 : 0x62)
        };
        f.insert(f.end(), hop, hop + sizeof(hop));
    }
    f.push_back(0x03);
    f.push_back(0xF0);
    REQUIRE_FALSE(unpack(f));
}

TEST_CASE("KISS information too large for the buffer is refused",
          "[hostlink][kiss]")
{
    const std::vector<uint8_t> in = frame();
    struct ax25_address d, s;
    struct ax25_path path;
    uint8_t info[4];
    size_t infoLength;

    REQUIRE_FALSE(hostlink_kissUnpack(in.data(), in.size(), &d, &s, &path, info,
                                      sizeof(info), &infoLength));
}

TEST_CASE("KISS transmit needs the setting, APRS mode and TX enabled",
          "[hostlink][kiss]")
{
    REQUIRE(hostlink_kissTxAllowed(true, true, false));
    REQUIRE_FALSE(hostlink_kissTxAllowed(false, true, false));
    REQUIRE_FALSE(hostlink_kissTxAllowed(true, false, false));
    REQUIRE_FALSE(hostlink_kissTxAllowed(true, true, true));
}

static int run(std::vector<uint8_t> arg, uint8_t *resp = nullptr,
               size_t *respLen = nullptr)
{
    uint8_t buf[HOSTLINK_KISS_STATUS_BYTES];
    size_t n = 0;
    return hostlink_kissCommand(arg.data(), arg.size(), resp ? resp : buf,
                                respLen ? respLen : &n);
}

TEST_CASE("KISS bridge queues received frames and drops past two",
          "[hostlink][kiss]")
{
    const struct ax25_address destination = address("APRS", 0);
    const struct ax25_address source = address("N0CALL", 0);
    struct ax25_path path = {};
    uint8_t out[HOSTLINK_KISS_FRAME_MAX];
    uint8_t status[HOSTLINK_KISS_STATUS_BYTES];
    size_t statusLength;

    // Nothing is kept before START
    hostlink_kissRx(&destination, &source, &path, INFO, sizeof(INFO));
    REQUIRE(hostlink_kissEvent(out) == 0);

    REQUIRE(run({ HOSTLINK_KISS_START }) == 0);
    for (int i = 0; i < 3; i++)
        hostlink_kissRx(&destination, &source, &path, INFO, sizeof(INFO) - i);

    REQUIRE(run({ HOSTLINK_KISS_STATUS }, status, &statusLength) == 0);
    REQUIRE(statusLength == HOSTLINK_KISS_STATUS_BYTES);
    REQUIRE((status[0] & HOSTLINK_KISS_STARTED) != 0);
    REQUIRE(status[1] == 2); // received
    REQUIRE(status[5] == 1); // dropped

    REQUIRE(hostlink_kissEvent(out) == 16 + sizeof(INFO));
    REQUIRE(hostlink_kissEvent(out) == 16 + sizeof(INFO) - 1);
    REQUIRE(hostlink_kissEvent(out) == 0);

    // The queue has room again
    hostlink_kissRx(&destination, &source, &path, INFO, 1);
    REQUIRE(hostlink_kissEvent(out) == 17);

    REQUIRE(run({ HOSTLINK_KISS_STOP }) == 0);
    hostlink_kissRx(&destination, &source, &path, INFO, sizeof(INFO));
    REQUIRE(hostlink_kissEvent(out) == 0);
}

TEST_CASE("KISS commands check their payload", "[hostlink][kiss]")
{
    REQUIRE(run({}) == -EINVAL);
    REQUIRE(run({ 0x7F }) == -ENOTSUP);
    REQUIRE(run({ HOSTLINK_KISS_START, 0 }) == -EINVAL);
    REQUIRE(run({ HOSTLINK_KISS_STATUS, 0 }) == -EINVAL);

    // A frame that is no UI frame is invalid, started or not
    REQUIRE(run({ HOSTLINK_KISS_SEND, 1, 2, 3 }) == -EINVAL);
}

TEST_CASE("KISS send is refused while the setting is off", "[hostlink][kiss]")
{
    // kiss_tx defaults to off, and the mode is not APRS in the test
    std::vector<uint8_t> arg = frame();
    arg.insert(arg.begin(), HOSTLINK_KISS_SEND);

    REQUIRE(run({ HOSTLINK_KISS_START }) == 0);
    REQUIRE(run(arg) == -EPERM);
    REQUIRE_FALSE(hostlink_kissTxPending());
    REQUIRE(run({ HOSTLINK_KISS_STOP }) == 0);
}

TEST_CASE("KISS serial keeps the queues without the bridge",
          "[hostlink][kiss]")
{
    const struct ax25_address destination = address("APRS", 0);
    const struct ax25_address source = address("N0CALL", 0);
    struct ax25_path path = {};
    uint8_t out[HOSTLINK_KISS_FRAME_MAX];
    uint8_t status[HOSTLINK_KISS_STATUS_BYTES];
    size_t statusLength;

    hostlink_kissPoll(false);
    REQUIRE_FALSE(hostlink_kissRaw());

    hostlink_kissPoll(true);
    REQUIRE(hostlink_kissRaw());
    hostlink_kissRx(&destination, &source, &path, INFO, sizeof(INFO));
    hostlink_kissPoll(true);
    REQUIRE(hostlink_kissEvent(out) == 16 + sizeof(INFO));
    REQUIRE(run({ HOSTLINK_KISS_STATUS }, status, &statusLength) == 0);
    REQUIRE((status[0] & HOSTLINK_KISS_STARTED) == 0);
    REQUIRE(status[1] == 1);

    // The bridge takes the frames as events until it stops
    REQUIRE(run({ HOSTLINK_KISS_START }) == 0);
    hostlink_kissPoll(true);
    REQUIRE_FALSE(hostlink_kissRaw());
    hostlink_kissPoll(false);
    hostlink_kissRx(&destination, &source, &path, INFO, sizeof(INFO));
    REQUIRE(hostlink_kissEvent(out) == 16 + sizeof(INFO));
    REQUIRE(run({ HOSTLINK_KISS_STOP }) == 0);
    REQUIRE_FALSE(hostlink_kissRaw());
    hostlink_kissPoll(true);
    REQUIRE(hostlink_kissRaw());

    hostlink_kissPoll(false);
    REQUIRE_FALSE(hostlink_kissRaw());
    hostlink_kissRx(&destination, &source, &path, INFO, sizeof(INFO));
    REQUIRE(hostlink_kissEvent(out) == 0);
}
