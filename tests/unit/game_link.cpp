/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/base64.h"
#include "core/game_link.h"
#include "core/game_session.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "protocols/data/dmr_udp.h"
#include "rtx/rtx.h"

static constexpr struct gameOffer OFFER = { 0x12345678, 3, 1 };

/**
 * Two radios and the air between them, which loses packets.
 */
struct Air {
    struct gameSession host = {};
    struct gameSession guest = {};
    uint32_t now = 1000;
    int lossPercent = 0;
    int packets = 0;

    void carry(struct gameSession *from, struct gameSession *to,
               const char *name)
    {
        uint8_t pkt[GAME_PACKET_MAX];
        const size_t len = gameSession_next(from, pkt, now);
        if (len == 0)
            return;
        packets++;
        // The sender hears itself from a repeater
        gameSession_packet(from, name, pkt, len, now);
        if ((rand() % 100) >= lossPercent)
            gameSession_packet(to, name, pkt, len, now);
    }

    void run(uint32_t ms)
    {
        for (uint32_t end = now + ms; now < end; now += 100) {
            carry(&host, &guest, "HOST");
            carry(&guest, &host, "GUEST-1");
        }
    }

    void join()
    {
        gameSession_host(&host, &OFFER, 77, now);
        gameSession_listen(&guest, 88);
        run(500);
        REQUIRE(guest.state == GAME_SESSION_OFFERED);
        gameSession_join(&guest, now);
        run(60000);
        REQUIRE(host.state == GAME_SESSION_PLAYING);
        REQUIRE(guest.state == GAME_SESSION_PLAYING);
    }
};

TEST_CASE("Game session: invitation, join, messages, end", "[games]")
{
    Air air;
    uint8_t data[GAME_MESSAGE_MAX];
    size_t len;

    air.join();
    REQUIRE(std::string(air.guest.peer) == "HOST");
    REQUIRE(std::string(air.host.peer) == "GUEST-1");
    REQUIRE(air.guest.offer.seed == OFFER.seed);
    REQUIRE(air.guest.offer.game == 3);
    REQUIRE(air.guest.offer.level == 1);
    // Invitation, join, acknowledgement, then silence
    REQUIRE(air.packets == 3);

    const uint8_t move[] = { 1, 2, 3 };
    REQUIRE(gameSession_send(&air.host, move, 3, air.now) == 0);
    REQUIRE(gameSession_send(&air.host, move, 3, air.now) == -EBUSY);
    air.run(20000);
    REQUIRE(air.packets == 5);
    REQUIRE(gameSession_take(&air.guest, data, &len));
    REQUIRE(len == 3);
    REQUIRE(memcmp(data, move, 3) == 0);
    REQUIRE_FALSE(gameSession_take(&air.guest, data, &len));

    gameSession_leave(&air.guest);
    air.run(500);
    REQUIRE(air.host.state == GAME_SESSION_ENDED);
    REQUIRE(air.host.error == 0);
    REQUIRE(gameSession_send(&air.host, move, 3, air.now) == -ENOTCONN);
}

TEST_CASE("Game session: an answer carries the acknowledgement", "[games]")
{
    Air air;
    uint8_t data[GAME_MESSAGE_MAX];
    size_t len;

    air.join();
    air.packets = 0;
    uint8_t n = 0;
    gameSession_send(&air.host, &n, 1, air.now);
    while (n < 20) {
        air.run(100);
        for (auto s : { &air.host, &air.guest }) {
            if (gameSession_take(s, data, &len)) {
                REQUIRE(data[0] == n);
                n++;
                REQUIRE(gameSession_send(s, &n, 1, air.now) == 0);
            }
        }
    }
    REQUIRE(air.packets <= 21);
}

TEST_CASE("Game session: every message arrives once over a bad link", "[games]")
{
    srand(5);
    for (int round = 0; round < 40; round++) {
        Air air;
        uint8_t data[GAME_MESSAGE_MAX];
        size_t len;
        air.join();
        air.lossPercent = 30;

        uint8_t sent = 0, got = 0;
        for (int i = 0; (i < 4000) && (got < 20); i++) {
            const uint8_t next = sent + 1;
            if ((sent < 20)
                && (gameSession_send(&air.host, &next, 1, air.now) == 0))
                sent++;
            air.run(100);
            // Not taken at once
            if (((i % 7) == 0) && gameSession_take(&air.guest, data, &len)) {
                got++;
                REQUIRE(data[0] == got);
            }
            if (air.host.state != GAME_SESSION_PLAYING)
                break;
        }
        // Eight tries may all be lost, seldom
        if (air.host.state == GAME_SESSION_PLAYING)
            REQUIRE(got == 20);
        else
            REQUIRE(air.host.error == -ETIMEDOUT);
    }
}

TEST_CASE("Game session: gives up, and stays silent without a player",
          "[games]")
{
    Air air;
    gameSession_host(&air.host, &OFFER, 1, air.now);
    air.run(300000);
    REQUIRE(air.packets == GAME_INVITES);
    REQUIRE(air.host.state == GAME_SESSION_ENDED);
    REQUIRE(air.host.error == -ETIMEDOUT);

    // A guest never sends before the user joins
    Air silent;
    gameSession_listen(&silent.guest, 2);
    gameSession_host(&silent.host, &OFFER, 1, silent.now);
    silent.run(5000);
    REQUIRE(silent.packets == 1);

    // The other radio went away in the game
    Air gone;
    gone.join();
    gone.packets = 0;
    gone.lossPercent = 100;
    const uint8_t n = 1;
    gameSession_send(&gone.host, &n, 1, gone.now);
    gone.run(200000);
    REQUIRE(gone.packets == GAME_TRIES);
    REQUIRE(gone.host.error == -ETIMEDOUT);
}

TEST_CASE("Game session: takes no other's and no broken packets", "[games]")
{
    Air air;
    air.join();
    const struct gameSession before = air.host;
    uint8_t pkt[GAME_PACKET_MAX];

    // Another radio, another game
    struct gameSession other = air.guest;
    const uint8_t n = 9;
    gameSession_send(&other, &n, 1, air.now);
    const size_t len = gameSession_next(&other, pkt, air.now);
    gameSession_packet(&air.host, "OTHER", pkt, len, air.now);
    pkt[2] ^= 1;
    gameSession_packet(&air.host, "GUEST-1", pkt, len, air.now);
    REQUIRE(memcmp(&before, &air.host, sizeof(before)) == 0);
    pkt[2] ^= 1;
    for (size_t cut = 0; cut < len; cut++)
        gameSession_packet(&air.host, "GUEST-1", pkt, cut, air.now);
    REQUIRE(memcmp(&before, &air.host, sizeof(before)) == 0);
    pkt[6] = 200;
    gameSession_packet(&air.host, "GUEST-1", pkt, len, air.now);
    REQUIRE(memcmp(&before, &air.host, sizeof(before)) == 0);

    for (int i = 0; i < 20000; i++) {
        for (auto &b : pkt)
            b = rand();
        pkt[0] = 'G';
        gameSession_packet(&air.host, "GUEST-1", pkt, rand() % sizeof(pkt),
                           air.now);
    }
    REQUIRE(air.host.inLen <= GAME_MESSAGE_MAX);
}

TEST_CASE("Base64 without padding", "[base64]")
{
    char text[BASE64_SIZE(30)];
    uint8_t data[30], back[30];
    for (size_t len = 0; len <= 30; len++) {
        for (auto &b : data)
            b = rand();
        const size_t written = base64_encode(data, len, text);
        REQUIRE(written == strlen(text));
        REQUIRE(strlen(text) + 1 == BASE64_SIZE(len));
        REQUIRE(base64_decode(text, back, sizeof(back)) == (int)len);
        REQUIRE(memcmp(data, back, len) == 0);
    }
    REQUIRE(base64_encode((const uint8_t *)"foobar", 5, text) == 7);
    REQUIRE(std::string(text) == "Zm9vYmE");
    REQUIRE(base64_decode("Zm9v", back, 2) == -EINVAL);
    REQUIRE(base64_decode("Zm=v", back, 30) == -EINVAL);
}

TEST_CASE("Game link needs its setting, a mode and an address", "[games]")
{
    state.channel.rx_only = false;
    state.txDisable = false;
    state.settings.gamesRadio = 1;
    state.settings.dmr_id = 0;
    strcpy(state.settings.callsign, "AB1CDE");

    state.channel.mode = OPMODE_FM;
    REQUIRE(gameLink_check() == -ENOTSUP);
    state.channel.mode = OPMODE_APRS;
    REQUIRE(gameLink_check() == 0);
    state.channel.mode = OPMODE_DMR;
    REQUIRE(gameLink_check() == -EADDRNOTAVAIL);
    state.settings.dmr_id = 1234567;
    REQUIRE(gameLink_check() == 0);
    state.settings.gamesRadio = 0;
    REQUIRE(gameLink_check() == -EPERM);
    state.settings.gamesRadio = 1;
    state.txDisable = true;
    REQUIRE(gameLink_check() == -EPERM);
    state.txDisable = false;
    state.channel.mode = OPMODE_M17;
    state.settings.callsign[0] = 0;
    REQUIRE(gameLink_check() == -EADDRNOTAVAIL);
}

/**
 * Let the link see a quiet channel twice.
 */
static void quietPolls(uint32_t &now)
{
    for (int i = 0; i < 4; i++, now += 100)
        gameLink_poll(now);
}

/**
 * The other radio's session answers the packet of the link; its answer.
 */
static size_t answer(struct gameSession *guest, const uint8_t *data, size_t len,
                     uint8_t *pkt, uint32_t now)
{
    gameSession_listen(guest, 5);
    gameSession_packet(guest, "2000001", data, len, now);
    REQUIRE(guest->state == GAME_SESSION_OFFERED);
    REQUIRE(guest->offer.seed == OFFER.seed);
    gameSession_join(guest, now);
    return gameSession_next(guest, pkt, now);
}

TEST_CASE("Game link in each mode", "[games]")
{
    uint32_t now = 5000;
    struct gameLinkStatus st;
    struct gameSession guest;
    uint8_t reply[GAME_PACKET_MAX];
    state.settings.sqlDbm = 10; // The level is 0 without a radio

    REQUIRE(gameLink_host(&OFFER, now) == 0);
    quietPolls(now);
    gameLink_status(&st);
    REQUIRE(st.state == GAME_SESSION_INVITING);
    REQUIRE(st.host);

    SECTION("AX.25")
    {
        struct ax25_address to;
        uint8_t info[32];
        const size_t len = gameLink_takeAx25(&to, info, sizeof(info));
        REQUIRE(len > 3);
        REQUIRE(std::string(to.callsign) == "GAMES");
        REQUIRE(memcmp(info, "{{G", 3) == 0);
        REQUIRE(gameLink_takeAx25(&to, info, sizeof(info)) == 0);

        const size_t n = answer(&guest, info + 3, len - 3, reply, now);
        memcpy(info + 3, reply, n);
        struct ax25_address from = { "AB1CDE", 7, false };
        gameLink_rxAx25(&to, &from, info, n + 3);
        now += 1000;
        quietPolls(now);
        gameLink_status(&st);
        REQUIRE(st.state == GAME_SESSION_PLAYING);
        REQUIRE(std::string(st.peer) == "AB1CDE-7");
        // The acknowledgement goes to that radio
        now += 1000;
        quietPolls(now);
        REQUIRE(gameLink_takeAx25(&to, info, sizeof(info)) > 0);
        REQUIRE(std::string(to.callsign) == "AB1CDE");
        REQUIRE(to.ssid == 7);
    }
    SECTION("M17")
    {
        char to[GAME_PEER_SIZE];
        char text[GAME_LINK_TEXT_SIZE];
        uint8_t data[GAME_PACKET_MAX];
        REQUIRE(gameLink_textPending());
        REQUIRE(gameLink_takeText(to, text));
        REQUIRE_FALSE(gameLink_textPending());
        REQUIRE(to[0] == 0);
        REQUIRE(strlen(text) < sizeof(text));
        const int len = base64_decode(text + 2, data, sizeof(data));
        const size_t n = answer(&guest, data, len, reply, now);
        strcpy(text, "~G");
        base64_encode(reply, n, text + 2);
        REQUIRE(gameLink_rxText("AB1CDE", text));
        REQUIRE_FALSE(gameLink_rxText("AB1CDE", "Hello"));
        now += 1000;
        quietPolls(now);
        gameLink_status(&st);
        REQUIRE(st.state == GAME_SESSION_PLAYING);
        REQUIRE(std::string(st.peer) == "AB1CDE");
    }
    SECTION("IP over DMR")
    {
        static struct dmrDataPacket pkt;
        uint16_t port;
        const uint8_t *data;
        size_t len;
        REQUIRE(gameLink_takeDmr(&pkt, 2000001, 91, false));
        REQUIRE(pkt.group);
        REQUIRE(pkt.dst == 91);
        REQUIRE(pkt.data[16] == 225);
        REQUIRE(dmrUdp_unwrap(&pkt, &port, &data, &len));
        REQUIRE(port == GAME_LINK_UDP_PORT);
        const size_t n = answer(&guest, data, len, reply, now);

        // Not for us, then for us
        memcpy(pkt.data + DMR_UDP_HEADER_BYTES, reply, n);
        dmrUdp_wrap(&pkt, n, 2000002, 2000003, GAME_LINK_UDP_PORT, 1);
        gameLink_rxDmr(&pkt, 2000001);
        now += 1000;
        quietPolls(now);
        gameLink_status(&st);
        REQUIRE(st.state == GAME_SESSION_INVITING);
        memcpy(pkt.data + DMR_UDP_HEADER_BYTES, reply, n);
        dmrUdp_wrap(&pkt, n, 2000002, 2000001, GAME_LINK_UDP_PORT, 1);
        gameLink_rxDmr(&pkt, 2000001);
        now += 1000;
        quietPolls(now);
        gameLink_status(&st);
        REQUIRE(st.state == GAME_SESSION_PLAYING);
        REQUIRE(std::string(st.peer) == "2000002");
        now += 1000;
        quietPolls(now);
        REQUIRE(gameLink_takeDmr(&pkt, 2000001, 91, false));
        REQUIRE_FALSE(pkt.group);
        REQUIRE(pkt.dst == 2000002);
        REQUIRE(pkt.data[16] == 12);
    }

    // Leaving tells the other, then the memory goes
    gameLink_leave();
    gameLink_status(&st);
    REQUIRE(st.state == GAME_SESSION_CLOSED);
    now = (uint32_t)getTick() + 60000;
    quietPolls(now);
    quietPolls(now);
    REQUIRE(gameLink_send(reply, 1, now) == -ENOTCONN);
    REQUIRE_FALSE(gameLink_textPending());
}
