/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <vector>

#include "core/mesh.h"

namespace
{
struct Harness {
    std::vector<std::vector<uint8_t>> sent;
    std::vector<struct mesh_frame> delivered;
    uint32_t rnd = 0;
    bool allowed = true;
};

int opSend(void *c, const uint8_t *d, size_t n)
{
    static_cast<Harness *>(c)->sent.emplace_back(d, d + n);
    return 0;
}

uint32_t opRandom(void *c)
{
    return static_cast<Harness *>(c)->rnd;
}

bool opAllowed(void *c)
{
    return static_cast<Harness *>(c)->allowed;
}

void opDeliver(void *c, const struct mesh_frame *f)
{
    static_cast<Harness *>(c)->delivered.push_back(*f);
}

const struct mesh_ops OPS = { opSend, opRandom, opAllowed, opDeliver };
constexpr uint32_t OWN = 1000;
constexpr uint32_t PEER = 2000;

struct mesh_config cfg(bool relay, bool ack)
{
    return { OWN, relay, ack, 3 };
}

std::vector<uint8_t> frameBytes(uint32_t src, uint32_t dst, uint16_t seq,
                                uint8_t ttl, uint8_t flags = 0,
                                uint8_t hops = 0)
{
    struct mesh_frame f = {};
    f.source = src;
    f.destination = dst;
    f.sequence = seq;
    f.ttl = ttl;
    f.hops = hops;
    f.flags = flags;
    f.length = 2;
    f.text[0] = 'h';
    f.text[1] = 'i';
    uint8_t out[MESH_FRAME_MAX];
    int n = mesh_encode(&f, out);
    REQUIRE(n > 0);
    return std::vector<uint8_t>(out, out + n);
}
} // namespace

TEST_CASE("Mesh frame round trip and CRC", "[mesh]")
{
    auto b = frameBytes(PEER, OWN, 513, 5, MESH_FLAG_ACK_REQ, 1);
    struct mesh_frame f;
    REQUIRE(mesh_decode(b.data(), b.size(), &f) == 0);
    REQUIRE(f.source == PEER);
    REQUIRE(f.destination == OWN);
    REQUIRE(f.sequence == 513);
    REQUIRE(f.ttl == 5);
    REQUIRE(f.hops == 1);
    REQUIRE(f.length == 2);

    b[11] ^= 1;
    REQUIRE(mesh_decode(b.data(), b.size(), &f) == -EINVAL);
    b[11] ^= 1;
    REQUIRE(mesh_decode(b.data(), b.size() - 1, &f) == -EINVAL);
    b[0] = 0x20;
    REQUIRE(mesh_decode(b.data(), b.size(), &f) == -EINVAL);
}

TEST_CASE("Mesh duplicates are dropped and the cache wraps", "[mesh]")
{
    Harness h;
    struct mesh m;
    mesh_init(&m, &OPS, &h, &(const struct mesh_config &)cfg(false, false));

    auto b = frameBytes(PEER, OWN, 1, 3);
    REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
    REQUIRE(mesh_receive(&m, b.data(), b.size(), 10) == -EEXIST);
    REQUIRE(h.delivered.size() == 1);

    // Fill the cache with other messages: the first one is forgotten.
    for (uint16_t i = 0; i < MESH_SEEN_SIZE; i++) {
        auto o = frameBytes(PEER, OWN, 100 + i, 3);
        REQUIRE(mesh_receive(&m, o.data(), o.size(), 0) == 0);
    }
    REQUIRE(mesh_receive(&m, b.data(), b.size(), 20) == 0);
    REQUIRE(h.delivered.size() == MESH_SEEN_SIZE + 2);
}

TEST_CASE("Mesh relay decisions", "[mesh]")
{
    Harness h;
    struct mesh m;
    h.rnd = 100;

    SECTION("Relay off never transmits")
    {
        auto c = cfg(false, false);
        mesh_init(&m, &OPS, &h, &c);
        auto b = frameBytes(PEER, 3000, 1, 3);
        REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
        REQUIRE(mesh_poll(&m, 100000) == 0);
        REQUIRE(h.sent.empty());
    }

    SECTION("Relay on: TTL and hops change, after the backoff")
    {
        auto c = cfg(true, false);
        mesh_init(&m, &OPS, &h, &c);
        auto b = frameBytes(PEER, 3000, 1, 3, 0, 1);
        REQUIRE(mesh_receive(&m, b.data(), b.size(), 1000) == 0);
        REQUIRE(h.delivered.empty());
        REQUIRE(mesh_poll(&m, 1000 + MESH_BACKOFF_MIN_MS + 99) == 0);
        REQUIRE(mesh_poll(&m, 1000 + MESH_BACKOFF_MIN_MS + 100) == 1);
        struct mesh_frame f;
        REQUIRE(mesh_decode(h.sent[0].data(), h.sent[0].size(), &f) == 0);
        REQUIRE(f.ttl == 2);
        REQUIRE(f.hops == 2);
        REQUIRE(f.source == PEER);
        REQUIRE(mesh_poll(&m, 1000000) == 0);
    }

    SECTION("TTL zero is not relayed, a message to us is not relayed")
    {
        auto c = cfg(true, false);
        mesh_init(&m, &OPS, &h, &c);
        auto a = frameBytes(PEER, 3000, 1, 0);
        auto b = frameBytes(PEER, OWN, 2, 3);
        REQUIRE(mesh_receive(&m, a.data(), a.size(), 0) == 0);
        REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
        REQUIRE(mesh_poll(&m, 100000) == 0);
        REQUIRE(h.delivered.size() == 1);
    }

    SECTION("A broadcast is delivered and relayed")
    {
        auto c = cfg(true, false);
        mesh_init(&m, &OPS, &h, &c);
        auto b = frameBytes(PEER, MESH_BROADCAST, 1, 2);
        REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
        REQUIRE(h.delivered.size() == 1);
        REQUIRE(mesh_poll(&m, 100000) == 1);
    }

    SECTION("Hearing another relay cancels ours")
    {
        auto c = cfg(true, false);
        mesh_init(&m, &OPS, &h, &c);
        auto b = frameBytes(PEER, 3000, 1, 3);
        auto again = frameBytes(PEER, 3000, 1, 2, 0, 1);
        REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
        REQUIRE(mesh_receive(&m, again.data(), again.size(), 50) == -EEXIST);
        REQUIRE(mesh_poll(&m, 100000) == 0);
    }

    SECTION("txDisable holds a relay back and drops it after retries")
    {
        auto c = cfg(true, false);
        mesh_init(&m, &OPS, &h, &c);
        auto b = frameBytes(PEER, 3000, 1, 3);
        REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
        h.allowed = false;
        uint32_t t = 0;
        for (int i = 0; i < 20; i++) {
            t += 5000;
            REQUIRE(mesh_poll(&m, t) == 0);
        }
        h.allowed = true;
        REQUIRE(mesh_poll(&m, t + 100000) == 0);
        REQUIRE(h.sent.empty());
    }

    SECTION("Our own echo is ignored")
    {
        auto c = cfg(true, false);
        mesh_init(&m, &OPS, &h, &c);
        auto b = frameBytes(OWN, 3000, 1, 3);
        REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == -EEXIST);
    }

    SECTION("The relay queue is bounded")
    {
        auto c = cfg(true, false);
        mesh_init(&m, &OPS, &h, &c);
        for (uint16_t i = 0; i < MESH_PENDING_SIZE + 2; i++) {
            auto b = frameBytes(PEER, 3000, i, 3);
            REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
        }
        int sent = 0;
        for (int i = 0; i < 20; i++)
            sent += mesh_poll(&m, 100000);
        REQUIRE(sent == MESH_PENDING_SIZE);
    }
}

TEST_CASE("Mesh acknowledgements", "[mesh]")
{
    Harness h;
    struct mesh m;
    auto c = cfg(false, true);
    mesh_init(&m, &OPS, &h, &c);

    auto b = frameBytes(PEER, OWN, 77, 3, MESH_FLAG_ACK_REQ);
    REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
    REQUIRE(mesh_poll(&m, 100000) == 1);

    struct mesh_frame ack;
    REQUIRE(mesh_decode(h.sent[0].data(), h.sent[0].size(), &ack) == 0);
    REQUIRE(ack.destination == PEER);
    REQUIRE(ack.source == OWN);
    REQUIRE((ack.flags & MESH_FLAG_ACK) != 0);
    REQUIRE(ack.text[0] == 0);
    REQUIRE(ack.text[1] == 77);

    SECTION("An ACK is not acknowledged again")
    {
        auto a = frameBytes(PEER, OWN, 5, 3, MESH_FLAG_ACK | MESH_FLAG_ACK_REQ);
        REQUIRE(mesh_receive(&m, a.data(), a.size(), 0) == 0);
        REQUIRE(mesh_poll(&m, 200000) == 0);
    }

    SECTION("Ack off sends nothing")
    {
        Harness h2;
        struct mesh m2;
        auto c2 = cfg(false, false);
        mesh_init(&m2, &OPS, &h2, &c2);
        REQUIRE(mesh_receive(&m2, b.data(), b.size(), 0) == 0);
        REQUIRE(mesh_poll(&m2, 100000) == 0);
        REQUIRE(h2.delivered.size() == 1);
    }
}

TEST_CASE("Mesh send", "[mesh]")
{
    Harness h;
    struct mesh m;
    auto c = cfg(false, false);
    mesh_init(&m, &OPS, &h, &c);

    REQUIRE(mesh_send(&m, PEER, "hello", 5, true) == 0);
    struct mesh_frame f;
    REQUIRE(mesh_decode(h.sent[0].data(), h.sent[0].size(), &f) == 0);
    REQUIRE(f.ttl == 3);
    REQUIRE(f.sequence == 0);
    REQUIRE((f.flags & MESH_FLAG_ACK_REQ) != 0);

    REQUIRE(mesh_send(&m, PEER, "x", 1, false) == 0);
    REQUIRE(mesh_decode(h.sent[1].data(), h.sent[1].size(), &f) == 0);
    REQUIRE(f.sequence == 1);

    // Our own frame heard back from a relay is dropped.
    REQUIRE(mesh_receive(&m, h.sent[0].data(), h.sent[0].size(), 0) == -EEXIST);

    h.allowed = false;
    REQUIRE(mesh_send(&m, PEER, "x", 1, false) == -EBUSY);
    h.allowed = true;
    char big[MESH_TEXT_MAX + 1] = {};
    REQUIRE(mesh_send(&m, PEER, big, sizeof(big), false) == -EINVAL);
}

TEST_CASE("Mesh frame wrapped as text", "[mesh]")
{
    for (size_t n = 0; n <= MESH_WRAP_FRAME_MAX; n++) {
        uint8_t in[MESH_WRAP_FRAME_MAX];
        for (size_t i = 0; i < n; i++)
            in[i] = (uint8_t)(i * 37 + n);

        char text[MESH_WRAP_SIZE];
        const int wrapped = mesh_wrap(in, n, text);
        REQUIRE(wrapped == (int)strlen(text));
        REQUIRE(strlen(text) < MESH_WRAP_SIZE);

        uint8_t out[MESH_WRAP_FRAME_MAX];
        REQUIRE(mesh_unwrap(text, out) == (int)n);
        REQUIRE(memcmp(in, out, n) == 0);
    }

    uint8_t big[MESH_WRAP_FRAME_MAX + 1] = {};
    char text[MESH_WRAP_SIZE + 8];
    REQUIRE(mesh_wrap(big, sizeof(big), text) == -EINVAL);

    uint8_t out[MESH_WRAP_FRAME_MAX];
    REQUIRE(mesh_unwrap("hello", out) == -EINVAL);
    REQUIRE(mesh_unwrap("~MAB!", out) == -EINVAL);
}

TEST_CASE("Mesh text of the longest wrapped message fits an M17 text", "[mesh]")
{
    Harness h;
    struct mesh m;
    auto c = cfg(false, false);
    mesh_init(&m, &OPS, &h, &c);

    char text[MESH_WRAP_TEXT_MAX];
    memset(text, 'x', sizeof(text));
    REQUIRE(mesh_send(&m, PEER, text, sizeof(text), true) == 0);
    char wrapped[MESH_WRAP_SIZE];
    REQUIRE(mesh_wrap(h.sent[0].data(), h.sent[0].size(), wrapped) <= 63);
}

TEST_CASE("Mesh reconfigured with relay and ACK off drops the queue", "[mesh]")
{
    Harness h;
    struct mesh m;
    auto c = cfg(true, false);
    mesh_init(&m, &OPS, &h, &c);
    auto b = frameBytes(PEER, 3000, 1, 3);
    REQUIRE(mesh_receive(&m, b.data(), b.size(), 0) == 0);
    c = cfg(false, false);
    mesh_configure(&m, &c);
    REQUIRE(mesh_poll(&m, 100000) == 0);
}
