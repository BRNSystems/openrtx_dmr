/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/crc.h"
#include "protocols/data/filexfer.h"

#include "filexfer_v1.hpp"

/*
 * Files in memory: the sender reads one, the receiver builds one.
 */
struct memFile {
    std::vector<uint8_t> data;
    std::string name;
    bool open = false;
    bool kept = false;
    bool failWrite = false;
    bool part = false;    ///< The file is the part of a transfer that broke.
    uint32_t crc = 0;     ///< Of the whole file offered last.
    size_t written = 0;   ///< Bytes written in all transfers.
};

static int memRead(void *ctx, uint32_t off, void *buf, size_t len)
{
    auto *f = static_cast<memFile *>(ctx);
    if (off >= f->data.size())
        return 0;
    size_t n = std::min(len, f->data.size() - off);
    memcpy(buf, f->data.data() + off, n);
    return static_cast<int>(n);
}

static int memOpen(void *ctx, const filexferOffer *offer)
{
    auto *f = static_cast<memFile *>(ctx);
    const bool same = (f->name == offer->name) && (f->crc == offer->crc);

    if (same && f->kept && (f->data.size() == offer->size))
        return -EEXIST;
    if (!same || !f->part)
        f->data.clear();
    f->data.resize(f->data.size() - (f->data.size() % FILEXFER_CHUNK));
    f->name = offer->name;
    f->crc = offer->crc;
    f->open = true;
    f->kept = false;
    f->part = false;
    return static_cast<int>(f->data.size());
}

static int memWrite(void *ctx, const void *buf, size_t len)
{
    auto *f = static_cast<memFile *>(ctx);
    if (f->failWrite)
        return -ENOSPC;
    const uint8_t *p = static_cast<const uint8_t *>(buf);
    f->data.insert(f->data.end(), p, p + len);
    f->written += len;
    return 0;
}

static int memClose(void *ctx, const uint8_t how)
{
    auto *f = static_cast<memFile *>(ctx);
    f->open = false;
    f->kept = (how == FILEXFER_KEEP);
    f->part = (how == FILEXFER_PAUSE);
    return 0;
}

static const filexferIo IO = { memRead, memOpen, memWrite, memClose };

static std::vector<uint8_t> pattern(size_t n)
{
    std::vector<uint8_t> v(n);
    uint32_t x = 12345;
    for (auto &b : v) {
        x = x * 1103515245U + 12345U;
        b = static_cast<uint8_t>(x >> 16);
    }
    return v;
}

/*
 * What the link does to a packet: nothing, drop, flip a bit or send twice.
 */
enum class Fate { Pass, Drop, Corrupt, Twice };

struct link {
    std::vector<Fate> plan; ///< Fates in order, then Pass.
    size_t used = 0;

    Fate next()
    {
        return (used < plan.size()) ? plan[used++] : Fate::Pass;
    }
};

/*
 * Run a transfer to its end; the clock advances 1 s a step, the sender
 * hears an answer in the same step.
 */
template <typename Tx, typename Rx>
static void run(Tx &tx, Rx &rx, link &lk, uint32_t &now,
                int maxSteps = 5000)
{
    uint8_t pkt[FILEXFER_PACKET_MAX];
    uint8_t reply[FILEXFER_PACKET_MAX];

    for (int step = 0; step < maxSteps; step++) {
        now += 1000;
        filexferRx_tick(&rx, now);
        size_t len = filexferTx_next(&tx, now, pkt, sizeof(pkt));
        if (len == 0) {
            if (tx.state != FILEXFER_ACTIVE)
                return;
            continue;
        }

        Fate fate = lk.next();
        if (fate == Fate::Drop)
            continue;
        if (fate == Fate::Corrupt)
            pkt[len - 1] ^= 0x10;

        int times = (fate == Fate::Twice) ? 2 : 1;
        for (int i = 0; i < times; i++) {
            size_t rlen = filexferRx_packet(&rx, 7, now, pkt, len, reply,
                                            sizeof(reply));
            if (rlen == 0)
                continue;
            Fate back = lk.next();
            if (back == Fate::Drop)
                continue;
            if (back == Fate::Corrupt)
                reply[0] ^= 0x01;
            filexferTx_packet(&tx, reply, rlen);
        }
    }
}

TEST_CASE("File transfer CRC-32 vector", "[filexfer][crc]")
{
    const char *text = "123456789";

    REQUIRE(crc_ieee32Update(0, text, 9) == 0xCBF43926U);
    // In two parts
    uint32_t crc = crc_ieee32Update(0, text, 4);
    REQUIRE(crc_ieee32Update(crc, text + 4, 5) == 0xCBF43926U);
    REQUIRE(crc_ieee32Update(0, text, 0) == 0);
}

TEST_CASE("File transfer packet codec", "[filexfer]")
{
    uint8_t pkt[FILEXFER_PACKET_MAX];
    const uint8_t body[3] = { 1, 2, 3 };
    filexferHeader in = { 0xBEEF, 7, 9, FILEXFER_DATA };
    filexferHeader out = {};
    const uint8_t *payload;
    size_t payloadLen;

    size_t len = filexfer_encode(pkt, sizeof(pkt), &in, body, sizeof(body));
    REQUIRE(len == FILEXFER_HEADER + 3);
    REQUIRE(filexfer_decode(pkt, len, &out, &payload, &payloadLen) == 0);
    REQUIRE(out.xfer == 0xBEEF);
    REQUIRE(out.chunk == 7);
    REQUIRE(out.count == 9);
    REQUIRE(out.type == FILEXFER_DATA);
    REQUIRE(payloadLen == 3);
    REQUIRE(memcmp(payload, body, 3) == 0);

    SECTION("A flipped bit anywhere is caught")
    {
        for (size_t i = 2; i < len; i++) {
            uint8_t bad[FILEXFER_PACKET_MAX];
            memcpy(bad, pkt, len);
            bad[i] ^= 0x04;
            REQUIRE(filexfer_decode(bad, len, &out, &payload, &payloadLen)
                    == -EBADMSG);
        }
    }

    SECTION("Foreign data and short packets")
    {
        uint8_t bad[FILEXFER_PACKET_MAX];
        memcpy(bad, pkt, len);
        bad[0] = 'X';
        REQUIRE(filexfer_decode(bad, len, &out, &payload, &payloadLen)
                == -EINVAL);
        REQUIRE(filexfer_decode(pkt, FILEXFER_HEADER - 1, &out, &payload,
                                &payloadLen) == -EINVAL);
    }

    SECTION("Output too small")
    {
        REQUIRE(filexfer_encode(pkt, FILEXFER_HEADER + 2, &in, body, 3) == 0);
    }
}

TEST_CASE("File transfer name cleaning and chunk count", "[filexfer]")
{
    char out[FILEXFER_NAME_MAX + 1];

    REQUIRE(filexfer_cleanName(out, "a b/../c.txt", 12) == 12);
    REQUIRE(std::string(out) == "a_b_.._c.txt");
    REQUIRE(filexfer_cleanName(out, ".hidden", 7) == 7);
    REQUIRE(std::string(out) == "_hidden");
    REQUIRE(filexfer_cleanName(out, "", 0) == 0);
    std::string longName(100, 'x');
    REQUIRE(filexfer_cleanName(out, longName.data(), 100) == FILEXFER_NAME_MAX);

    REQUIRE(filexfer_chunkCount(0) == 1);
    REQUIRE(filexfer_chunkCount(1) == 2);
    REQUIRE(filexfer_chunkCount(FILEXFER_CHUNK) == 2);
    REQUIRE(filexfer_chunkCount(FILEXFER_CHUNK + 1) == 3);
}

TEST_CASE("File transfer over a clean link", "[filexfer]")
{
    for (size_t size : { size_t(0), size_t(1), size_t(240), size_t(241),
                         size_t(1000), size_t(FILEXFER_SIZE_MAX) }) {
        memFile src, dst;
        src.data = pattern(size);
        filexferTx tx;
        filexferRx rx;
        link lk;
        uint32_t now = 0;

        REQUIRE(filexferTx_begin(&tx, &IO, &src, "photo.bin", size, 77) == 0);
        filexferRx_init(&rx, &IO, &dst);
        run(tx, rx, lk, now);

        REQUIRE(tx.state == FILEXFER_DONE);
        REQUIRE(rx.state == FILEXFER_DONE);
        REQUIRE(dst.kept);
        REQUIRE(dst.name == "photo.bin");
        REQUIRE(dst.data == src.data);
        // No retry was needed
        REQUIRE(now < (filexfer_chunkCount(size) + 2U) * 1000U);
    }
}

TEST_CASE("File transfer survives drops, corruption and duplicates",
          "[filexfer]")
{
    memFile src, dst;
    src.data = pattern(1500);
    filexferTx tx;
    filexferRx rx;
    link lk;
    uint32_t now = 0;

    // Start lost, its ACK lost, a data chunk corrupted, one doubled
    lk.plan = { Fate::Drop,    Fate::Pass,  Fate::Drop, Fate::Pass,
                Fate::Corrupt, Fate::Twice, Fate::Pass, Fate::Corrupt,
                Fate::Pass,    Fate::Drop };

    REQUIRE(filexferTx_begin(&tx, &IO, &src, "x.csv", src.data.size(), 5) == 0);
    filexferRx_init(&rx, &IO, &dst);
    run(tx, rx, lk, now);

    REQUIRE(tx.state == FILEXFER_DONE);
    REQUIRE(rx.state == FILEXFER_DONE);
    REQUIRE(dst.data == src.data);
}

TEST_CASE("File transfer gives up on a dead link", "[filexfer]")
{
    memFile src, dst;
    src.data = pattern(300);
    filexferTx tx;
    filexferRx rx;
    link lk;
    uint32_t now = 0;

    lk.plan.assign(1000, Fate::Drop);
    REQUIRE(filexferTx_begin(&tx, &IO, &src, "a", 300, 1) == 0);
    filexferRx_init(&rx, &IO, &dst);
    run(tx, rx, lk, now);

    REQUIRE(tx.state == FILEXFER_FAILED);
    REQUIRE(tx.error == -ETIMEDOUT);
    // 1 try and 5 more, 10 s each
    REQUIRE(now >= 5U * FILEXFER_ACK_TIMEOUT_MS);
}

TEST_CASE("File transfer aborts on a wrong file CRC", "[filexfer]")
{
    memFile src, dst;
    src.data = pattern(500);
    filexferTx tx;
    filexferRx rx;
    uint8_t pkt[FILEXFER_PACKET_MAX];
    uint8_t reply[FILEXFER_PACKET_MAX];
    uint32_t now = 0;

    REQUIRE(filexferTx_begin(&tx, &IO, &src, "a.bin", 500, 3) == 0);
    tx.crc ^= 1; // The CRC the receiver is told
    filexferRx_init(&rx, &IO, &dst);

    while (tx.state == FILEXFER_ACTIVE) {
        now += 1000;
        size_t len = filexferTx_next(&tx, now, pkt, sizeof(pkt));
        if (len == 0)
            continue;
        size_t rlen = filexferRx_packet(&rx, 1, now, pkt, len, reply,
                                        sizeof(reply));
        REQUIRE(rlen > 0);
        filexferTx_packet(&tx, reply, rlen);
    }

    REQUIRE(tx.state == FILEXFER_FAILED);
    REQUIRE(tx.error == -ECONNABORTED);
    REQUIRE(rx.state == FILEXFER_FAILED);
    REQUIRE(rx.error == -EBADMSG);
    REQUIRE_FALSE(dst.kept);
    REQUIRE_FALSE(dst.open);
}

TEST_CASE("File transfer receiver refusals", "[filexfer]")
{
    memFile src, dst;
    src.data = pattern(600);
    filexferTx tx;
    filexferRx rx;
    uint8_t pkt[FILEXFER_PACKET_MAX];
    uint8_t reply[FILEXFER_PACKET_MAX];

    REQUIRE(filexferTx_begin(&tx, &IO, &src, "a", 600, 9) == 0);
    filexferRx_init(&rx, &IO, &dst);
    size_t len = filexferTx_next(&tx, 0, pkt, sizeof(pkt));

    SECTION("A write error aborts")
    {
        dst.failWrite = true;
        const size_t first = filexferRx_packet(&rx, 1, 0, pkt, len, reply,
                                               sizeof(reply));
        REQUIRE(first > 0);
        filexferTx_packet(&tx, reply, first);
        len = filexferTx_next(&tx, 0, pkt, sizeof(pkt));
        size_t rlen = filexferRx_packet(&rx, 1, 0, pkt, len, reply,
                                        sizeof(reply));
        filexferTx_packet(&tx, reply, rlen);
        REQUIRE(rx.state == FILEXFER_FAILED);
        REQUIRE(rx.error == -ENOSPC);
        REQUIRE(tx.state == FILEXFER_FAILED);
    }

    SECTION("Another peer or transfer is ignored mid-transfer")
    {
        REQUIRE(filexferRx_packet(&rx, 1, 0, pkt, len, reply, sizeof(reply))
                > 0);
        REQUIRE(filexferRx_packet(&rx, 2, 0, pkt, len, reply, sizeof(reply))
                == 0);
        REQUIRE(rx.peer == 1);
    }

    SECTION("A chunk without its start is ignored")
    {
        // Start taken, chunk 1 made, a fresh receiver sees chunk 1 only
        filexferTx_packet(&tx, pkt, 0);
        filexferHeader head = { 9, 1, 3, FILEXFER_DATA };
        uint8_t body[FILEXFER_CHUNK] = {};
        size_t n = filexfer_encode(pkt, sizeof(pkt), &head, body, sizeof(body));
        REQUIRE(filexferRx_packet(&rx, 1, 0, pkt, n, reply, sizeof(reply))
                == 0);
        REQUIRE(rx.state == FILEXFER_IDLE);
    }

    SECTION("An idle transfer ends and its part is kept")
    {
        REQUIRE(filexferRx_packet(&rx, 1, 0, pkt, len, reply, sizeof(reply))
                > 0);
        REQUIRE(dst.open);
        filexferRx_tick(&rx, FILEXFER_IDLE_TIMEOUT_MS - 1);
        REQUIRE(rx.state == FILEXFER_ACTIVE);
        filexferRx_tick(&rx, FILEXFER_IDLE_TIMEOUT_MS);
        REQUIRE(rx.state == FILEXFER_FAILED);
        REQUIRE(rx.error == -ETIMEDOUT);
        REQUIRE_FALSE(dst.open);
        REQUIRE_FALSE(dst.kept);
        REQUIRE(dst.part);
    }

    SECTION("A size above the limit")
    {
        filexferHeader head = { 9, 0, 3, FILEXFER_DATA };
        uint8_t body[FILEXFER_META_BYTES + 1] = { 0, 0, 0, 1, 0, 0, 0, 0, 'a' };
        size_t n = filexfer_encode(pkt, sizeof(pkt), &head, body, sizeof(body));
        size_t rlen = filexferRx_packet(&rx, 1, 0, pkt, n, reply,
                                        sizeof(reply));
        REQUIRE(rlen > 0);
        REQUIRE(rx.state == FILEXFER_FAILED);
        REQUIRE_FALSE(dst.open);
    }

    filexferTx_fail(&tx, -ECANCELED);
    filexferRx_cancel(&rx);
}

TEST_CASE("File transfer refuses a file above the limit", "[filexfer]")
{
    memFile src;
    filexferTx tx;

    REQUIRE(filexferTx_begin(&tx, &IO, &src, "a", FILEXFER_SIZE_MAX + 1, 1)
            == -EFBIG);
}

/*
 * The packets of a whole transfer, all answered.
 */
static std::vector<std::vector<uint8_t>> transfer(filexferRx &rx, memFile &src,
                                                  uint32_t &now)
{
    std::vector<std::vector<uint8_t>> sent;
    filexferTx tx;
    uint8_t pkt[FILEXFER_PACKET_MAX];
    uint8_t reply[FILEXFER_PACKET_MAX];

    REQUIRE(filexferTx_begin(&tx, &IO, &src, "a.bin", src.data.size(), 9) == 0);
    while (tx.state == FILEXFER_ACTIVE) {
        now += 1000;
        const size_t len = filexferTx_next(&tx, now, pkt, sizeof(pkt));
        if (len == 0)
            continue;
        sent.emplace_back(pkt, pkt + len);
        const size_t rlen = filexferRx_packet(&rx, 7, now, pkt, len, reply,
                                              sizeof(reply));
        REQUIRE(rlen > 0);
        filexferTx_packet(&tx, reply, rlen);
    }
    REQUIRE(tx.state == FILEXFER_DONE);

    return sent;
}

TEST_CASE("File transfer confirms the last chunk again", "[filexfer]")
{
    memFile src, dst;
    filexferRx rx;
    uint8_t reply[FILEXFER_PACKET_MAX];
    uint32_t now = 0;
    filexferRx_init(&rx, &IO, &dst);
    const auto again = [&](const std::vector<uint8_t> &pkt,
                           const uint32_t peer = 7) {
        return filexferRx_packet(&rx, peer, now, pkt.data(), pkt.size(), reply,
                                 sizeof(reply));
    };

    SECTION("Its ACK was lost")
    {
        src.data = pattern(500);
        const auto sent = transfer(rx, src, now);
        // The session shows the end and is idle then
        rx.state = GENERATE(FILEXFER_DONE, FILEXFER_IDLE);

        filexferHeader head;
        const uint8_t *body;
        size_t bodyLen;
        const size_t len = again(sent.back());
        REQUIRE(filexfer_decode(reply, len, &head, &body, &bodyLen) == 0);
        REQUIRE(head.type == FILEXFER_ACK);
        REQUIRE(head.xfer == 9);
        REQUIRE(head.chunk == sent.size() - 1);
        REQUIRE(dst.data == src.data);
        REQUIRE_FALSE(dst.open);

        // Of another radio, or much later, it is nothing of ours
        REQUIRE(again(sent.back(), 8) == 0);
        now += FILEXFER_IDLE_TIMEOUT_MS;
        REQUIRE(again(sent.back()) == 0);
    }
    SECTION("An empty file is not saved twice")
    {
        const auto sent = transfer(rx, src, now);
        REQUIRE(sent.size() == 1);
        REQUIRE(dst.kept);
        dst.kept = false;
        REQUIRE(again(sent[0]) > 0);
        REQUIRE_FALSE(dst.kept);
    }
    SECTION("The file is sent once more")
    {
        src.data = pattern(500);
        const auto sent = transfer(rx, src, now);
        REQUIRE(again(sent[0]) > 0);
        REQUIRE(rx.state == FILEXFER_DONE);
        REQUIRE(dst.written == 500);
    }
    SECTION("A transfer that failed is not confirmed")
    {
        src.data = pattern(500);
        const auto sent = transfer(rx, src, now);
        now += FILEXFER_IDLE_TIMEOUT_MS;
        dst.name = "";
        REQUIRE(again(sent[0]) > 0);
        REQUIRE(rx.state == FILEXFER_ACTIVE);
        filexferRx_cancel(&rx);
        REQUIRE(again(sent.back()) == 0);
    }
}

/*
 * A table as the radio exports them: it packs well.
 */
static std::vector<uint8_t> table(const size_t n)
{
    std::string t = "number,name,mode,rx,tx,power\n";

    for (int i = 1; t.size() < n; i++)
        t += std::to_string(i) + ",Channel " + std::to_string(i) + ",FM,145."
           + std::to_string(200 + (i * 7) % 800) + ",145.600,High\n";
    t.resize(n);
    return std::vector<uint8_t>(t.begin(), t.end());
}

static constexpr int BREAK = 1000; ///< Packets lost at once: the link is gone.

TEST_CASE("File transfer packs what gets smaller", "[filexfer]")
{
    memFile src, dst;
    filexferRx rx;
    uint32_t now = 0;
    filexferRx_init(&rx, &IO, &dst);

    SECTION("a table in less than half the packets")
    {
        src.data = table(20000);
        REQUIRE(transfer(rx, src, now).size()
                < filexfer_chunkCount(20000) / 2U);
    }
    SECTION("noise in as many as ever")
    {
        src.data = pattern(20000);
        REQUIRE(transfer(rx, src, now).size() == filexfer_chunkCount(20000));
    }
    SECTION("both in one file, to the largest")
    {
        src.data = pattern(3000);
        const std::vector<uint8_t> text = table(FILEXFER_SIZE_MAX - 6000);
        src.data.insert(src.data.end(), text.begin(), text.end());
        src.data.resize(FILEXFER_SIZE_MAX, 0xFF);
        transfer(rx, src, now);
    }
    REQUIRE(dst.kept);
    REQUIRE(dst.data == src.data);
}

TEST_CASE("File transfer survives a bad link when packing", "[filexfer]")
{
    memFile src, dst;
    src.data = table(9000);
    filexferTx tx;
    filexferRx rx;
    uint32_t now = 0;
    link lk;

    for (int i = 0; i < 200; i++)
        lk.plan.push_back((i % 5 == 1) ? Fate::Drop :
                          (i % 7 == 3) ? Fate::Corrupt :
                          (i % 4 == 2) ? Fate::Twice :
                                         Fate::Pass);
    REQUIRE(filexferTx_begin(&tx, &IO, &src, "t.csv", 9000, 3) == 0);
    filexferRx_init(&rx, &IO, &dst);
    run(tx, rx, lk, now);
    REQUIRE(tx.state == FILEXFER_DONE);
    REQUIRE(dst.data == src.data);
}

TEST_CASE("File transfer goes on after a break", "[filexfer]")
{
    const bool packs = GENERATE(false, true);
    memFile src, dst;
    src.data = packs ? table(12000) : pattern(6000);
    const uint32_t size = (uint32_t)src.data.size();
    filexferTx tx;
    filexferRx rx;
    uint32_t now = 0;
    link lk;

    // Ten good exchanges, then nothing more
    REQUIRE(filexferTx_begin(&tx, &IO, &src, "a.bin", size, 3) == 0);
    filexferRx_init(&rx, &IO, &dst);
    run(tx, rx, lk, now, 10);
    filexferTx_fail(&tx, -ETIMEDOUT);
    const size_t before = dst.written;
    REQUIRE(before >= 9 * FILEXFER_CHUNK);

    SECTION("asking again at once: the receiver still waits")
    {
        REQUIRE(rx.state == FILEXFER_ACTIVE);
        filexferTx_again(&tx, now, 30000);
        uint8_t pkt[FILEXFER_PACKET_MAX];
        REQUIRE(filexferTx_next(&tx, now + 29999, pkt, sizeof(pkt)) == 0);
        run(tx, rx, lk, now);
    }
    SECTION("asking again after the receiver gave up")
    {
        now += FILEXFER_IDLE_TIMEOUT_MS;
        filexferRx_tick(&rx, now);
        REQUIRE(dst.part);
        filexferTx_again(&tx, now, 30000);
        run(tx, rx, lk, now);
    }
    SECTION("begun anew by the user, the receiver still waiting")
    {
        REQUIRE(filexferTx_begin(&tx, &IO, &src, "a.bin", size, 4) == 0);
        run(tx, rx, lk, now);
    }
    SECTION("the ACK of the end was lost, then asked again")
    {
        filexferTx_again(&tx, now, 30000);
        run(tx, rx, lk, now);
        REQUIRE(filexferTx_begin(&tx, &IO, &src, "a.bin", size, 5) == 0);
        run(tx, rx, lk, now);
        REQUIRE(tx.chunk == 1); // There already: nothing but the start
    }

    REQUIRE(tx.state == FILEXFER_DONE);
    REQUIRE(rx.state == FILEXFER_DONE);
    REQUIRE(dst.kept);
    REQUIRE(dst.data == src.data);
    // At most the bytes of a part that are no whole chunk came twice
    REQUIRE(dst.written < size + FILEXFER_CHUNK);
}

TEST_CASE("File transfer asks once and ends again", "[filexfer]")
{
    memFile src, dst;
    src.data = pattern(1000);
    filexferTx tx;
    filexferRx rx;
    uint32_t now = 0;
    link lk;

    lk.plan.assign(BREAK, Fate::Drop);
    REQUIRE(filexferTx_begin(&tx, &IO, &src, "a.bin", 1000, 3) == 0);
    filexferRx_init(&rx, &IO, &dst);
    run(tx, rx, lk, now);
    const size_t packets = lk.used;
    REQUIRE(packets == 1 + FILEXFER_RETRIES);
    filexferTx_again(&tx, now, 30000);
    run(tx, rx, lk, now);
    REQUIRE(tx.state == FILEXFER_FAILED);
    REQUIRE(lk.used == packets + 1);
}

/*
 * The first version, and its files.
 */
static int oldOpen(void *ctx, const char *name, uint32_t)
{
    auto *f = static_cast<memFile *>(ctx);
    f->name = name;
    f->data.clear();
    return 0;
}

static int oldClose(void *ctx, bool keep)
{
    static_cast<memFile *>(ctx)->kept = keep;
    return 0;
}

static const v1::filexferIo OLD_IO = { memRead, oldOpen, memWrite, oldClose };

static void exchange(v1::filexferTx &tx, filexferRx &rx, link &lk,
                     uint32_t &now)
{
    uint8_t pkt[FILEXFER_PACKET_MAX];
    uint8_t reply[FILEXFER_PACKET_MAX];

    while (tx.state == v1::FILEXFER_ACTIVE) {
        now += 1000;
        filexferRx_tick(&rx, now);
        const size_t len = v1::filexferTx_next(&tx, now, pkt, sizeof(pkt));
        if ((len == 0) || (lk.next() == Fate::Drop))
            continue;
        const size_t rlen = filexferRx_packet(&rx, 7, now, pkt, len, reply,
                                              sizeof(reply));
        if (rlen > 0)
            v1::filexferTx_packet(&tx, reply, rlen);
    }
}

TEST_CASE("File transfer with a radio of the first version", "[filexfer]")
{
    memFile src, dst;
    src.data = table(5000);
    uint32_t now = 0;
    link lk;

    SECTION("it receives")
    {
        filexferTx tx;
        v1::filexferRx rx;
        uint8_t pkt[FILEXFER_PACKET_MAX];
        uint8_t reply[FILEXFER_HEADER];

        REQUIRE(filexferTx_begin(&tx, &IO, &src, "t.csv", 5000, 3) == 0);
        v1::filexferRx_init(&rx, &OLD_IO, &dst);
        while (tx.state == FILEXFER_ACTIVE) {
            now += 1000;
            const size_t len = filexferTx_next(&tx, now, pkt, sizeof(pkt));
            const size_t rlen = v1::filexferRx_packet(&rx, 7, now, pkt, len,
                                                      reply, sizeof(reply));
            filexferTx_packet(&tx, reply, rlen);
        }
        REQUIRE(tx.state == FILEXFER_DONE);
        REQUIRE(rx.state == v1::FILEXFER_DONE);
        REQUIRE(dst.name == "t.csv");
    }
    SECTION("it sends, and begins again after a break")
    {
        v1::filexferTx tx;
        filexferRx rx;
        filexferRx_init(&rx, &IO, &dst);

        lk.plan.assign(8, Fate::Pass);
        lk.plan.insert(lk.plan.end(), 6, Fate::Drop);
        REQUIRE(v1::filexferTx_begin(&tx, &OLD_IO, &src, "t.csv", 5000, 3)
                == 0);
        exchange(tx, rx, lk, now);
        REQUIRE(tx.state == v1::FILEXFER_FAILED);

        const uint32_t pause = GENERATE(1000, 100000);
        now += pause;
        REQUIRE(v1::filexferTx_begin(&tx, &OLD_IO, &src, "t.csv", 5000, 4)
                == 0);
        exchange(tx, rx, lk, now);
        REQUIRE(tx.state == v1::FILEXFER_DONE);
        REQUIRE(rx.state == FILEXFER_DONE);
        REQUIRE(dst.written == 5000); // Nothing twice

        // And a file that is there
        now += 100000;
        REQUIRE(v1::filexferTx_begin(&tx, &OLD_IO, &src, "t.csv", 5000, 5)
                == 0);
        exchange(tx, rx, lk, now);
        REQUIRE(tx.state == v1::FILEXFER_DONE);
        REQUIRE(dst.written == 5000);
    }

    REQUIRE(dst.kept);
    REQUIRE(dst.data == src.data);
}
