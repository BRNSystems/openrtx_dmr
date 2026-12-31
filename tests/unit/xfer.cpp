/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/xfer.h"
#include "protocols/data/filexfer.h"

static constexpr uint32_t OWN = 2308094;
static constexpr uint32_t PEER = 2308001;

/*
 * What the radio does between tests: the last packets go out, the session
 * ends, the buffers are freed.
 */
static void settle()
{
    xfer_cancel();
    for (int i = 0; i < 3; i++) {
        dmrDataPacket out;
        while (xfer_takeTx(&out)) {
        }
        xfer_poll(0, false);
    }
    xfer_dismiss();
}

static void freshVolume()
{
    settle();
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/xfer_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static std::vector<uint8_t> pattern(size_t n, uint32_t seed = 1)
{
    std::vector<uint8_t> v(n);
    uint32_t x = seed;
    for (auto &b : v) {
        x = x * 1103515245U + 12345U;
        b = static_cast<uint8_t>(x >> 16);
    }
    return v;
}

static void writeFile(const char *path, const std::vector<uint8_t> &data)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);
}

static std::vector<uint8_t> readFile(const char *path)
{
    struct fsFile *f;
    std::vector<uint8_t> data;
    uint8_t buf[256];
    int n;

    REQUIRE(fs_open(&f, path, FS_O_READ) == 0);
    while ((n = fs_read(f, buf, sizeof(buf))) > 0)
        data.insert(data.end(), buf, buf + n);
    REQUIRE(fs_close(f) == 0);

    return data;
}

static bool exists(const char *path)
{
    struct fsInfo info;
    return fs_stat(path, &info) == 0;
}

/*
 * The other radio: engines over memory, joined to the session through the
 * packets the rtx thread would carry.
 */
struct memFile {
    std::vector<uint8_t> data;
    std::string name;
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

static int memOpen(void *ctx, const char *name, uint32_t)
{
    auto *f = static_cast<memFile *>(ctx);
    f->name = name;
    f->data.clear();
    return 0;
}

static int memWrite(void *ctx, const void *buf, size_t len)
{
    auto *f = static_cast<memFile *>(ctx);
    const uint8_t *p = static_cast<const uint8_t *>(buf);
    f->data.insert(f->data.end(), p, p + len);
    return 0;
}

static int memClose(void *, bool)
{
    return 0;
}

static const filexferIo MEM_IO = { memRead, memOpen, memWrite, memClose };

static dmrDataPacket packetFrom(uint32_t src, uint32_t dst, const uint8_t *data,
                                size_t len)
{
    dmrDataPacket pkt = {};
    pkt.src = src;
    pkt.dst = dst;
    pkt.sap = DMR_SAP_PROPRIETARY;
    pkt.len = static_cast<uint16_t>(len);
    memcpy(pkt.data, data, len);
    return pkt;
}

TEST_CASE("Transfer: the session sends a file to another radio", "[xfer]")
{
    freshVolume();
    std::vector<uint8_t> body = pattern(1000);
    writeFile("/photo.bin", body);

    memFile dst;
    filexferRx rx;
    filexferRx_init(&rx, &MEM_IO, &dst);

    uint32_t now = 1000;
    REQUIRE(xfer_send("/photo.bin", PEER, now) == 0);
    REQUIRE(xfer_send("/photo.bin", PEER, now) == -EBUSY);

    for (int step = 0; step < 100; step++) {
        now += 100;
        xfer_poll(now, false);
        dmrDataPacket pkt;
        if (!xfer_takeTx(&pkt))
            continue;
        REQUIRE(pkt.dst == PEER);
        REQUIRE(pkt.sap == DMR_SAP_PROPRIETARY);
        REQUIRE_FALSE(pkt.group);

        uint8_t reply[FILEXFER_PACKET_MAX];
        size_t n = filexferRx_packet(&rx, OWN, now, pkt.data, pkt.len, reply,
                                     sizeof(reply));
        if (n > 0) {
            dmrDataPacket back = packetFrom(PEER, OWN, reply, n);
            xfer_rxPacket(&back, OWN);
        }
    }

    xferStatus st;
    xfer_status(&st);
    REQUIRE(st.state == FILEXFER_DONE);
    REQUIRE(st.direction == XFER_SEND);
    REQUIRE(st.chunk == st.count);
    REQUIRE(std::string(st.name) == "photo.bin");
    REQUIRE(dst.name == "photo.bin");
    REQUIRE(dst.data == body);

    xfer_dismiss();
    xfer_status(&st);
    REQUIRE(st.state == FILEXFER_IDLE);
    // Nothing left to do: the buffers are gone
    dmrDataPacket none;
    REQUIRE_FALSE(xfer_takeTx(&none));
}

TEST_CASE("Transfer: refusals before and while sending", "[xfer]")
{
    freshVolume();
    writeFile("/a.txt", pattern(10));

    REQUIRE(xfer_send("/missing", PEER, 0) == -ENOENT);
    REQUIRE(xfer_send("/a.txt", 0, 0) == -EINVAL);
    writeFile("/big.bin", pattern(FILEXFER_SIZE_MAX + 1));
    REQUIRE(xfer_send("/big.bin", PEER, 0) == -EFBIG);

    SECTION("The radio cannot send")
    {
        REQUIRE(xfer_send("/a.txt", PEER, 0) == 0);
        xfer_poll(1, false);
        dmrDataPacket pkt;
        REQUIRE(xfer_takeTx(&pkt));
        xfer_txFailed(-EPERM);
        xfer_poll(2, false);
        xferStatus st;
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_FAILED);
        REQUIRE(st.error == -EPERM);
        xfer_dismiss();
    }

    SECTION("Cancel")
    {
        REQUIRE(xfer_send("/a.txt", PEER, 0) == 0);
        xfer_poll(1, false);
        xfer_cancel();
        xfer_poll(2, false);
        xferStatus st;
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_FAILED);
        REQUIRE(st.error == -ECANCELED);
        xfer_dismiss();
    }
}

/*
 * The other radio sends a file to the session; returns the number of
 * packets the session answered.
 */
static int receive(filexferTx &tx, bool rxEnabled, uint32_t &now,
                   int maxSteps = 200)
{
    int answers = 0;

    for (int step = 0; step < maxSteps; step++) {
        now += 200;
        xfer_poll(now, rxEnabled);
        uint8_t pkt[FILEXFER_PACKET_MAX];
        size_t n = filexferTx_next(&tx, now, pkt, sizeof(pkt));
        if (n > 0) {
            dmrDataPacket in = packetFrom(PEER, OWN, pkt, n);
            xfer_rxPacket(&in, OWN);
        }
        xfer_poll(now, rxEnabled);
        dmrDataPacket out;
        if (xfer_takeTx(&out)) {
            REQUIRE(out.dst == PEER);
            filexferTx_packet(&tx, out.data, out.len);
            answers++;
        }
        if (tx.state != FILEXFER_ACTIVE)
            break;
    }

    return answers;
}

TEST_CASE("Transfer: the session receives into /inbox", "[xfer]")
{
    freshVolume();
    std::vector<uint8_t> body = pattern(2500, 7);
    memFile src;
    src.data = body;
    filexferTx tx;
    uint32_t now = 5000;

    REQUIRE(filexferTx_begin(&tx, &MEM_IO, &src, "My File.txt", body.size(), 4)
            == 0);
    REQUIRE(receive(tx, true, now) > 0);
    REQUIRE(tx.state == FILEXFER_DONE);

    xferStatus st;
    xfer_status(&st);
    REQUIRE(st.state == FILEXFER_DONE);
    REQUIRE(st.direction == XFER_RECEIVE);
    REQUIRE(st.peer == PEER);
    REQUIRE(std::string(st.name) == "My_File.txt");
    REQUIRE(readFile("/inbox/My_File.txt") == body);
    REQUIRE_FALSE(exists("/inbox/My_File.txt.part"));
    xfer_dismiss();

    SECTION("The same name gets a number before the extension")
    {
        filexferTx again;
        REQUIRE(filexferTx_begin(&again, &MEM_IO, &src, "My File.txt",
                                 body.size(), 5) == 0);
        REQUIRE(receive(again, true, now) > 0);
        REQUIRE(again.state == FILEXFER_DONE);
        xfer_status(&st);
        REQUIRE(std::string(st.name) == "My_File-1.txt");
        REQUIRE(readFile("/inbox/My_File-1.txt") == body);
        xfer_dismiss();
    }

    // Receiving off: the buffers go
    xfer_poll(now + 1, false);
}

TEST_CASE("Transfer: the last ACK is lost", "[xfer]")
{
    freshVolume();
    memFile src;
    src.data = pattern(500, 3);
    filexferTx tx;
    uint32_t now = 5000;
    unsigned lost = 0;

    REQUIRE(filexferTx_begin(&tx, &MEM_IO, &src, "b.bin", 500, 6) == 0);
    while (tx.state == FILEXFER_ACTIVE) {
        uint8_t pkt[FILEXFER_PACKET_MAX];
        now += 200;
        const size_t n = filexferTx_next(&tx, now, pkt, sizeof(pkt));
        if (n > 0) {
            dmrDataPacket in = packetFrom(PEER, OWN, pkt, n);
            xfer_rxPacket(&in, OWN);
        }
        xfer_poll(now, true);
        dmrDataPacket out;
        if (xfer_takeTx(&out) == false)
            continue;
        xferStatus st;
        xfer_status(&st);
        if ((st.state == FILEXFER_DONE) && (lost++ == 0))
            continue;
        filexferTx_packet(&tx, out.data, out.len);
    }

    REQUIRE(lost == 2);
    REQUIRE(tx.state == FILEXFER_DONE);
    REQUIRE(readFile("/inbox/b.bin") == src.data);
    REQUIRE_FALSE(exists("/inbox/b-1.bin"));
    xfer_dismiss();
}

TEST_CASE("Transfer: nothing is answered while receiving is off", "[xfer]")
{
    freshVolume();
    memFile src;
    src.data = pattern(100);
    filexferTx tx;
    uint32_t now = 0;

    REQUIRE(filexferTx_begin(&tx, &MEM_IO, &src, "a.bin", 100, 4) == 0);
    REQUIRE(receive(tx, false, now, 30) == 0);
    REQUIRE_FALSE(exists("/inbox/a.bin"));

    // Packets sent to a radio without a session are dropped
    uint8_t pkt[FILEXFER_PACKET_MAX];
    size_t n = filexferTx_next(&tx, now + 100000, pkt, sizeof(pkt));
    dmrDataPacket in = packetFrom(PEER, OWN, pkt, n);
    xfer_rxPacket(&in, OWN);
    dmrDataPacket out;
    REQUIRE_FALSE(xfer_takeTx(&out));
}

TEST_CASE("Transfer: only private packets for this radio count", "[xfer]")
{
    freshVolume();
    memFile src;
    src.data = pattern(100);
    filexferTx tx;
    REQUIRE(filexferTx_begin(&tx, &MEM_IO, &src, "a.bin", 100, 4) == 0);
    uint8_t pkt[FILEXFER_PACKET_MAX];
    size_t n = filexferTx_next(&tx, 0, pkt, sizeof(pkt));

    xfer_poll(0, true); // Receiving on: the buffers exist
    dmrDataPacket other = packetFrom(PEER, OWN + 1, pkt, n);
    xfer_rxPacket(&other, OWN);
    dmrDataPacket group = packetFrom(PEER, OWN, pkt, n);
    group.group = true;
    xfer_rxPacket(&group, OWN);
    dmrDataPacket wrongSap = packetFrom(PEER, OWN, pkt, n);
    wrongSap.sap = DMR_SAP_IP;
    xfer_rxPacket(&wrongSap, OWN);
    dmrDataPacket mine = packetFrom(OWN, OWN, pkt, n); // Repeated back
    xfer_rxPacket(&mine, OWN);

    xfer_poll(1, true);
    dmrDataPacket out;
    REQUIRE_FALSE(xfer_takeTx(&out));

    dmrDataPacket good = packetFrom(PEER, OWN, pkt, n);
    xfer_rxPacket(&good, OWN);
    xfer_poll(2, true);
    REQUIRE(xfer_takeTx(&out)); // The ACK of the start
    xfer_cancel();
    xfer_poll(3, true);
    xferStatus st;
    xfer_status(&st);
    REQUIRE(st.state == FILEXFER_FAILED);
    REQUIRE_FALSE(exists("/inbox/a.bin.part"));
    xfer_dismiss();
    xfer_poll(4, false);
}

TEST_CASE("Transfer: a receive that stalls is dropped", "[xfer]")
{
    freshVolume();
    memFile src;
    src.data = pattern(1000);
    filexferTx tx;
    REQUIRE(filexferTx_begin(&tx, &MEM_IO, &src, "a.bin", 1000, 4) == 0);
    uint8_t pkt[FILEXFER_PACKET_MAX];
    size_t n = filexferTx_next(&tx, 0, pkt, sizeof(pkt));

    xfer_poll(0, true);
    dmrDataPacket in = packetFrom(PEER, OWN, pkt, n);
    xfer_rxPacket(&in, OWN);
    xfer_poll(10, true);
    REQUIRE(exists("/inbox/a.bin.part"));

    xfer_poll(10 + FILEXFER_IDLE_TIMEOUT_MS, true);
    xferStatus st;
    xfer_status(&st);
    REQUIRE(st.state == FILEXFER_FAILED);
    REQUIRE(st.error == -ETIMEDOUT);
    REQUIRE_FALSE(exists("/inbox/a.bin.part"));
    xfer_dismiss();
    xfer_poll(20 + FILEXFER_IDLE_TIMEOUT_MS, false);
}

/// The packets of a file sent to a talkgroup by the session.
static std::vector<dmrDataPacket> shared(const char *path, uint32_t &now)
{
    std::vector<dmrDataPacket> all;
    REQUIRE(xfer_share(path, 91, 50, now) == 0);
    REQUIRE(xfer_share(path, 91, 50, now) == -EBUSY);
    xferStatus st;
    do {
        now += 100;
        xfer_poll(now, false);
        dmrDataPacket pkt = {};
        if (xfer_takeTx(&pkt)) {
            REQUIRE(pkt.dst == 91);
            REQUIRE(pkt.group);
            pkt.src = PEER;
            all.push_back(pkt);
        }
        xfer_status(&st);
    } while (st.state == FILEXFER_ACTIVE);
    REQUIRE(st.state == FILEXFER_DONE);
    REQUIRE(st.group);
    REQUIRE(st.chunk == st.count);
    REQUIRE(st.count == all.size());
    xfer_dismiss();
    return all;
}

TEST_CASE("Transfer: a file for a talkgroup, some packets lost", "[xfer]")
{
    freshVolume();
    const std::vector<uint8_t> body = pattern(6000);
    writeFile("/photo.bin", body);
    uint32_t now = 1000;
    const std::vector<dmrDataPacket> packets = shared("/photo.bin", now);

    // As a radio of its own, on the same volume
    dmrDataPacket none;
    xferStatus st;
    SECTION("received without an answer")
    {
        xfer_poll(now, true);
        for (size_t i = 0; i < packets.size(); i++) {
            if ((i % 4) == 1)
                continue;
            xfer_rxPacket(&packets[i], OWN);
            xfer_poll(++now, true);
            REQUIRE_FALSE(xfer_takeTx(&none));
        }
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_DONE);
        REQUIRE(st.direction == XFER_RECEIVE);
        REQUIRE(st.group);
        REQUIRE(st.peer == PEER);
        REQUIRE(std::string(st.name) == "photo.bin");
        REQUIRE(st.generation > 0);
        REQUIRE(readFile("/inbox/photo.bin") == body);
        REQUIRE_FALSE(exists("/inbox/photo-1.bin"));
    }
    SECTION("cancelled")
    {
        xfer_poll(now, true);
        for (size_t i = 0; i < 26; i++) {
            xfer_rxPacket(&packets[i], OWN);
            xfer_poll(++now, true);
        }
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_ACTIVE);
        REQUIRE(exists("/inbox/photo.bin.part"));
        REQUIRE(xfer_send("/photo.bin", PEER, now) == -EBUSY);
        xfer_cancel();
        xfer_poll(++now, true);
        xfer_status(&st);
        REQUIRE(st.error == -ECANCELED);
        REQUIRE_FALSE(exists("/inbox/photo.bin.part"));
    }
    SECTION("ignored while receiving is off")
    {
        for (const dmrDataPacket &pkt : packets) {
            xfer_rxPacket(&pkt, OWN);
            xfer_poll(++now, false);
        }
        REQUIRE_FALSE(exists("/inbox"));
    }
    xfer_dismiss();
    xfer_poll(++now, false);
}
