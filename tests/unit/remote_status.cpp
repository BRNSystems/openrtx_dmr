/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "core/cps.h"
#include "core/ip_packet.h"
#include "core/netcard.h"
#include "core/remote_status.h"
#include "core/settings.h"
#include "core/sha256.h"
#include "interfaces/cps_io.h"

#include "air_channel.hpp"

static constexpr uint32_t OWN = 2308093;
static constexpr uint32_t OTHER = 2308094;
static constexpr size_t HEADERS = 28;
static constexpr int32_t LATITUDE = 49123456;
static constexpr int32_t LONGITUDE = -16654321;

using Bytes = std::vector<uint8_t>;

static AirChannel *channel = nullptr;

extern "C" bool __wrap_rtx_channelQuiet()
{
    return !channel->busy();
}

static Bytes hmac(const Bytes &key, const Bytes &data)
{
    struct hmacSha256 ctx;
    Bytes mac(SHA256_BYTES);

    hmacSha256_init(&ctx, key.data(), key.size());
    hmacSha256_update(&ctx, data.data(), data.size());
    hmacSha256_final(&ctx, mac.data());
    return mac;
}

static Bytes operator+(Bytes a, const Bytes &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

static Bytes text(const std::string &s)
{
    return Bytes(s.begin(), s.end());
}

static Bytes part(const Bytes &b, const size_t from, const size_t len)
{
    return Bytes(b.begin() + from, b.begin() + from + len);
}

/// The key as the specification says, for the asked radio.
static Bytes keyOf(const std::string &password, const uint32_t asked,
                   const Bytes &nonces)
{
    const Bytes id = { (uint8_t)asked, (uint8_t)(asked >> 8),
                       (uint8_t)(asked >> 16), (uint8_t)(asked >> 24) };
    return hmac(text(password), text("OpenRTX remote status") + id + nonces);
}

static const Bytes ASK = { 'R', 'S', 1, 1, 2, 3, 4, 5, 6, 7, 8 };

static Bytes prove(const std::string &password, const uint32_t asked,
                   const Bytes &nonces)
{
    return Bytes{ 'R', 'S', 3 } + nonces
         + part(hmac(keyOf(password, asked, nonces), text("ask")), 0, 16);
}

/*
 * A codeplug for the contacts, never the emulator's own state.
 */
static void openCodeplug()
{
    static bool opened = false;
    char dir[] = "/tmp/remote_XXXXXX";

    if (opened)
        return;
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    std::string cps = std::string(dir) + "/test.rtxc";
    REQUIRE(cps_create(&cps[0]) == 0);
    REQUIRE(cps_open(&cps[0]) == 0);
    opened = true;
}

/// The radio of the tests, on a quiet channel; the settings are the user's.
struct Radio {
    AirChannel air;
    std::vector<Bytes> got; ///< Payloads the other station hears.

    Radio()
    {
        channel = &air;
        memset(&state.settings, 0, sizeof(state.settings));
        state.settings.dmr_id = OWN;
        state.settings.remoteStatus = REMOTE_STATUS_ALL;
        state.settings.netAirShare = SCRIPT_TX_50_PERCENT;
        state.settings.netAirTime = SCRIPT_TX_10S;
        strcpy(state.settings.netPassword, "secret words");
        state.channel.mode = OPMODE_DMR;
        state.channel.rx_only = false;
        state.txDisable = false;
        state.v_bat = 7812;
        state.charge = 83;
        memset(&state.gps_data, 0, sizeof(state.gps_data));
        state.gps_data.fix_quality = 1;
        state.gps_data.fix_type = 3;
        state.gps_data.latitude = LATITUDE;
        state.gps_data.longitude = LONGITUDE;
        state.gps_data.altitude = -12;
        AirChannel::jammed = false;
        AirChannel::transmitting = false;
        AirChannel::now += 600000;
        air.heard = [this](const struct dmrDataPacket &pkt) { hear(pkt); };
        run(100);
    }

    ~Radio()
    {
        remoteStatus_close();
        dmrNet_close();
        state.settings.remoteStatus = REMOTE_STATUS_OFF;
        run(100);
        channel = nullptr;
    }

    void hear(const struct dmrDataPacket &pkt)
    {
        REQUIRE(pkt.src == OWN);
        REQUIRE(pkt.dst == OTHER);
        const size_t size = ipPacket_length(&pkt, OTHER);
        const uint8_t *data;
        REQUIRE(size != 0);
        const int len = ipPacket_udp(pkt.data, size, &data);
        REQUIRE(len > 0);
        got.push_back(Bytes(data, data + len));
    }

    void run(const uint32_t ms)
    {
        for (uint32_t i = 0; i < ms; i += AirChannel::STEP_MS) {
            air.step();
            remoteStatus_poll(AirChannel::now);
        }
    }

    void send(const Bytes &data, const uint16_t port = REMOTE_STATUS_PORT)
    {
        struct dmrDataPacket pkt = {};
        memcpy(pkt.data + HEADERS, data.data(), data.size());
        ipPacket_finishUdp(&pkt, OTHER, NETCARD_IP(OWN), port,
                           REMOTE_STATUS_PORT, data.size());
        REQUIRE(air.send(pkt));
    }

    /// Send a datagram and return the answer, empty for none.
    Bytes ask(const Bytes &data, const uint32_t ms = 12000)
    {
        got.clear();
        send(data);
        run(ms);
        REQUIRE(got.size() <= 1);
        return got.empty() ? Bytes() : got[0];
    }
};

TEST_CASE("A radio tells its status to anyone", "[remote]")
{
    Radio r;
    state.settings.remoteStatus = REMOTE_STATUS_PLAIN;

    const Bytes answer = r.ask(ASK);
    REQUIRE(answer.size() == 25);
    REQUIRE(part(answer, 0, 3) == Bytes{ 'R', 'S', 2 });
    REQUIRE(part(answer, 3, 8) == part(ASK, 3, 8));
    REQUIRE(answer[19] == 0);
    REQUIRE(answer[20] == OPMODE_DMR);

    // No more than that, also with the password
    REQUIRE(r.ask(prove("secret words", OWN, part(answer, 3, 16))).empty());
}

TEST_CASE("With the password it tells all, once for a proof", "[remote]")
{
    Radio r;
    const Bytes first = r.ask(ASK);
    REQUIRE(first[19] == 1);
    const Bytes nonces = part(first, 3, 16);
    const Bytes proof = prove("secret words", OWN, nonces);

    const Bytes all = r.ask(proof);
    REQUIRE(all.size() == 48);
    REQUIRE(all[2] == 4);
    REQUIRE(all[11] == NET_AUTH_ACCEPTED);
    REQUIRE(all[13] == OPMODE_DMR);
    REQUIRE((all[18] | (all[19] << 8)) == 7812);
    REQUIRE(all[20] == 83);
    REQUIRE(all[21] == 1);
    REQUIRE((int32_t)(all[22] | (all[23] << 8) | (all[24] << 16)
                      | ((uint32_t)all[25] << 24))
            == LATITUDE);
    REQUIRE(part(all, 32, 16)
            == part(hmac(keyOf("secret words", OWN, nonces), part(all, 0, 32)),
                    0, 16));

    // Recorded and sent again it only gets another challenge
    const Bytes again = r.ask(proof);
    REQUIRE(again.size() == 25);
    REQUIRE(part(again, 11, 8) != part(first, 11, 8));
}

TEST_CASE("Without the right password it tells nothing more", "[remote]")
{
    Radio r;
    const Bytes nonces = part(r.ask(ASK), 3, 16);

    SECTION("Wrong passwords are slowed down")
    {
        for (int i = 0; i < 3; i++) {
            const Bytes no = r.ask(prove("guess", OWN, nonces), 4000);
            REQUIRE(no.size() == 13);
            REQUIRE(no[11] == NET_AUTH_REFUSED);
        }
        // From the fourth on it takes longer and longer
        r.ask(prove("guess", OWN, nonces), 4000);
        r.ask(prove("guess", OWN, nonces), 4000);
        r.ask(prove("guess", OWN, nonces), 2000);
        const Bytes no = r.ask(prove("guess", OWN, nonces), 4000);
        REQUIRE(no.size() == 13);
        REQUIRE(no[12] > 0);
    }
    SECTION("A proof for another radio")
    {
        const Bytes no = r.ask(prove("secret words", OTHER, nonces));
        REQUIRE(no.size() == 13);
    }
    SECTION("A nonce that is too old")
    {
        r.run(70000);
        const Bytes no = r.ask(prove("secret words", OWN, nonces));
        REQUIRE(no.size() == 25);
    }
    SECTION("No password set")
    {
        state.settings.netPassword[0] = '\0';
        REQUIRE(r.ask(prove("", OWN, nonces)).empty());
        REQUIRE(r.ask(ASK)[19] == 0);
    }
}

TEST_CASE("The status is only sent when allowed", "[remote]")
{
    Radio r;
    const int why = GENERATE(0, 1, 2, 3, 4, 5);
    CAPTURE(why);

    switch (why) {
        case 0:
            state.settings.remoteStatus = REMOTE_STATUS_OFF;
            r.run(100);
            break;
        case 1:
            state.txDisable = true;
            break;
        case 2:
            state.channel.rx_only = true;
            break;
        case 3:
            r.air.txDisable = true;
            break;
        case 4:
            openCodeplug();
            state.settings.netAirKnown = 1; // It is no contact
            break;
        default:
            state.channel.mode = OPMODE_FM;
            break;
    }
    REQUIRE(r.ask(ASK).empty());
    REQUIRE(r.air.sent == 0);
}

TEST_CASE("The status opens none of the other services", "[remote]")
{
    Radio r;
    state.settings.netServices = NET_SERVICES_TEST;
    state.settings.netAirErrors = 1;

    struct dmrDataPacket pkt = {};
    memcpy(pkt.data + HEADERS, "hello", 5);
    ipPacket_finishUdp(&pkt, OTHER, NETCARD_IP(OWN), 7, 5000, 5);
    REQUIRE(r.air.send(pkt));
    r.run(12000);
    REQUIRE(r.air.sent == 0);
}

TEST_CASE("The answers keep to the share of time", "[remote]")
{
    Radio r;
    state.settings.netAirShare = SCRIPT_TX_1_PERCENT;

    uint32_t answers = 0;
    for (int i = 0; i < 30; i++)
        answers += r.ask(ASK, 4000).empty() ? 0 : 1;
    REQUIRE(answers > 0);
    // 1 % of five minutes, and the one that began within it
    REQUIRE(r.air.sentMs < 4500);
}

TEST_CASE("Garbage gets no answer", "[remote]")
{
    Radio r;

    REQUIRE(r.ask({ 'R' }, 3000).empty());
    REQUIRE(r.ask({ 'R', 'S', 1 }, 3000).empty());
    REQUIRE(r.ask(ASK + Bytes{ 0 }, 3000).empty());
    REQUIRE(r.ask(Bytes(400, 'R'), 6000).empty());
}

/// The other radio, answered for by the same code under its ID.
static Bytes other(struct remoteServer &s, const Bytes &data,
                   const std::string &password = "secret words")
{
    const settings_t mine = state.settings;
    uint8_t out[REMOTE_STATUS_MAX];

    state.settings.dmr_id = OTHER;
    state.settings.remoteStatus = REMOTE_STATUS_ALL;
    strcpy(state.settings.netPassword, password.c_str());
    const int len = remoteStatus_serve(&s, data.data(), data.size(),
                                       AirChannel::now, out);
    state.settings = mine;
    return Bytes(out, out + len);
}

TEST_CASE("Ask another radio", "[remote]")
{
    Radio r;
    struct remoteServer server = {};
    struct remoteAnswer a;

    REQUIRE(dmrNet_open() == 0);
    REQUIRE(remoteStatus_open() == 0);
    r.run(100);

    SECTION("For the plain status")
    {
        REQUIRE(remoteStatus_ask(OTHER, false, AirChannel::now) == 0);
        r.run(3000);
        REQUIRE(r.got.size() == 1);
        r.send(other(server, r.got[0]));
        r.run(3000);
        remoteStatus_get(&a);
        REQUIRE(a.state == REMOTE_DONE);
        REQUIRE(a.error == 0);
        REQUIRE(a.hasStatus);
        REQUIRE_FALSE(a.hasDetails);
        REQUIRE(r.got.size() == 1);
    }
    SECTION("For all")
    {
        REQUIRE(remoteStatus_ask(OTHER, true, AirChannel::now) == 0);
        r.run(3000);
        r.send(other(server, r.got[0]));
        r.run(4000);
        REQUIRE(r.got.size() == 2);
        Bytes answer = other(server, r.got[1]);

        SECTION("As it was sent")
        {
            r.send(answer);
            r.run(3000);
            remoteStatus_get(&a);
            REQUIRE(a.error == 0);
            REQUIRE(a.hasDetails);
            REQUIRE(a.hasPosition);
            REQUIRE(a.latitude == LATITUDE);
            REQUIRE(a.longitude == LONGITUDE);
            REQUIRE(a.altitude == -12);
            REQUIRE(a.battery == 7812);
            REQUIRE(a.percent == 83);
        }
        SECTION("Changed on the way")
        {
            answer[20] ^= 1;
            r.send(answer);
            r.run(20000);
            remoteStatus_get(&a);
            REQUIRE(a.error == -ETIMEDOUT);
            REQUIRE_FALSE(a.hasDetails);
        }
    }
    SECTION("With another password")
    {
        REQUIRE(remoteStatus_ask(OTHER, true, AirChannel::now) == 0);
        r.run(3000);
        r.send(other(server, r.got[0], "another one"));
        r.run(4000);
        r.send(other(server, r.got[1], "another one"));
        r.run(3000);
        remoteStatus_get(&a);
        REQUIRE(a.error == -EACCES);
    }
    SECTION("That is not there")
    {
        REQUIRE(remoteStatus_ask(OTHER, false, AirChannel::now) == 0);
        r.run(20000);
        remoteStatus_get(&a);
        REQUIRE(a.error == -ETIMEDOUT);
        REQUIRE(r.got.size() == 1);
    }
    SECTION("Where nothing may be sent")
    {
        state.txDisable = true;
        REQUIRE(remoteStatus_ask(OTHER, false, AirChannel::now) == -EPERM);
        state.txDisable = false;
        AirChannel::jammed = true;
        REQUIRE(remoteStatus_ask(OTHER, false, AirChannel::now) == 0);
        r.run(1000);
        state.txDisable = true;
        AirChannel::jammed = false;
        r.run(3000);
        REQUIRE(r.got.empty());
        REQUIRE(remoteStatus_ask(0, false, AirChannel::now) != 0);
    }
    SECTION("Without a password of its own")
    {
        state.settings.netPassword[0] = '\0';
        REQUIRE(remoteStatus_ask(OTHER, true, AirChannel::now) == -ENODATA);
    }
}
