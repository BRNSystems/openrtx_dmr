/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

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
#include "core/state.h"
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

/// The files of the inbox that are parts.
static std::vector<std::string> parts()
{
    std::vector<std::string> found;
    struct fsInfo info;
    struct fsDir *dir;

    if (fs_dirOpen(&dir, "/inbox") < 0)
        return found;
    while (fs_dirRead(dir, &info) > 0) {
        const std::string name = info.name;
        if ((name.size() > 5) && (name.substr(name.size() - 5) == ".part"))
            found.push_back(name);
    }
    fs_dirClose(dir);
    return found;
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

static int memOpen(void *ctx, const filexferOffer *offer)
{
    auto *f = static_cast<memFile *>(ctx);
    f->name = offer->name;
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

static int memClose(void *, const uint8_t)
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
    REQUIRE(parts().empty());
    xfer_dismiss();

    SECTION("The same file is there already")
    {
        filexferTx again;
        REQUIRE(filexferTx_begin(&again, &MEM_IO, &src, "My File.txt",
                                 body.size(), 5) == 0);
        REQUIRE(receive(again, true, now) == 1);
        REQUIRE(again.state == FILEXFER_DONE);
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_DONE);
        REQUIRE(std::string(st.name) == "My_File.txt");
        REQUIRE_FALSE(exists("/inbox/My_File-1.txt"));
        xfer_dismiss();
    }

    SECTION("The same name gets a number before the extension")
    {
        filexferTx again;
        body[0] ^= 1;
        src.data = body;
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
    REQUIRE(parts().empty());
    xfer_dismiss();
    xfer_poll(4, false);
}

TEST_CASE("Transfer: a receive that stalls leaves its part", "[xfer]")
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
    REQUIRE(parts().size() == 1);

    xfer_poll(10 + FILEXFER_IDLE_TIMEOUT_MS, true);
    xferStatus st;
    xfer_status(&st);
    REQUIRE(st.state == FILEXFER_FAILED);
    REQUIRE(st.error == -ETIMEDOUT);
    REQUIRE(parts().size() == 1); // To go on with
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
        REQUIRE(parts().size() == 1);
        REQUIRE(xfer_send("/photo.bin", PEER, now) == -EBUSY);
        xfer_cancel();
        xfer_poll(++now, true);
        xfer_status(&st);
        REQUIRE(st.error == -ECANCELED);
        REQUIRE(parts().empty());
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

/*
 * Another radio in memory that receives what the session sends; out of reach
 * from packet lostFrom to lostTo of those sent.
 */
struct Other {
    memFile file;
    filexferRx rx = {};
    std::vector<std::string> names;
    std::string refuse; ///< Name of a file it does not want.
    int packets = 0;
    int lostFrom = -1;
    int lostTo = -1;
};

static int otherOpen(void *ctx, const filexferOffer *offer)
{
    auto *o = static_cast<Other *>(ctx);

    if (o->refuse == offer->name)
        return -ENOSPC;
    o->names.push_back(offer->name);
    return memOpen(&o->file, offer);
}

static int otherRead(void *ctx, uint32_t off, void *buf, size_t len)
{
    return memRead(&static_cast<Other *>(ctx)->file, off, buf, len);
}

static int otherWrite(void *ctx, const void *buf, size_t len)
{
    return memWrite(&static_cast<Other *>(ctx)->file, buf, len);
}

static const filexferIo OTHER_IO = { otherRead, otherOpen, otherWrite,
                                     memClose };

static void sendTo(Other &o, uint32_t &now, const int steps = 20000)
{
    xferStatus st;

    o.rx.io = &OTHER_IO;
    o.rx.ctx = &o;
    for (int step = 0; step < steps; step++) {
        now += 100;
        xfer_poll(now, false);
        xfer_status(&st);
        if (st.state != FILEXFER_ACTIVE)
            return;

        dmrDataPacket pkt;
        if (!xfer_takeTx(&pkt))
            continue;
        const int n = o.packets++;
        if ((n >= o.lostFrom) && (n < o.lostTo))
            continue;
        uint8_t reply[FILEXFER_PACKET_MAX];
        const size_t len = filexferRx_packet(&o.rx, OWN, now, pkt.data, pkt.len,
                                             reply, sizeof(reply));
        if (len > 0) {
            dmrDataPacket back = packetFrom(PEER, OWN, reply, len);
            xfer_rxPacket(&back, OWN);
        }
    }
}

TEST_CASE("Transfer: a broken link is asked again", "[xfer]")
{
    freshVolume();
    const std::vector<uint8_t> body = pattern(4000);
    writeFile("/a.bin", body);
    uint32_t now = 1000;
    xferStatus st;
    Other o;
    o.lostFrom = 6;

    SECTION("not as delivered")
    {
        o.lostTo = 100;
        REQUIRE(xfer_send("/a.bin", PEER, now) == 0);
        sendTo(o, now);
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_FAILED);
        REQUIRE(st.error == -ETIMEDOUT);
        REQUIRE(o.packets == 6 + 1 + FILEXFER_RETRIES);
    }
    SECTION("for some minutes, until it is back")
    {
        state.settings.fileRetry = FILE_RETRY_5M;
        o.lostTo = 14;
        REQUIRE(xfer_send("/a.bin", PEER, now) == 0);
        sendTo(o, now, 900);
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_ACTIVE);
        REQUIRE(st.waiting);
        sendTo(o, now);
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_DONE);
        REQUIRE_FALSE(st.waiting);
        REQUIRE(o.file.data == body);
    }
    SECTION("but not for ever")
    {
        state.settings.fileRetry = FILE_RETRY_5M;
        o.lostTo = 10000;
        REQUIRE(xfer_send("/a.bin", PEER, now) == 0);
        sendTo(o, now);
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_FAILED);
        REQUIRE(now > 5 * 60000);
        REQUIRE(now < 8 * 60000);
        // One question each 40 s
        REQUIRE(o.packets < 24);
    }
    SECTION("and Esc ends it")
    {
        state.settings.fileRetry = FILE_RETRY_60M;
        o.lostTo = 10000;
        REQUIRE(xfer_send("/a.bin", PEER, now) == 0);
        sendTo(o, now, 900);
        xfer_cancel();
        sendTo(o, now, 2);
        xfer_status(&st);
        REQUIRE(st.error == -ECANCELED);
    }

    state.settings.fileRetry = FILE_RETRY_OFF;
    filexferRx_cancel(&o.rx);
    xfer_dismiss();
}

TEST_CASE("Transfer: the files of a folder", "[xfer]")
{
    freshVolume();
    uint32_t now = 1000;
    xferStatus st;
    Other o;

    REQUIRE(fs_mkdir("/out") == 0);
    REQUIRE(xfer_send("/out", PEER, now) == -ENOENT);
    REQUIRE(fs_mkdir("/out/deeper") == 0);
    writeFile("/out/.hidden", pattern(10));
    writeFile("/out/old.part", pattern(10));
    writeFile("/out/big.bin", pattern(FILEXFER_SIZE_MAX + 1));
    REQUIRE(xfer_send("/out", PEER, now) == -ENOENT);
    writeFile("/out/a.bin", pattern(600, 1));
    writeFile("/out/b.bin", pattern(900, 2));
    writeFile("/out/c.bin", {});

    SECTION("all go")
    {
        REQUIRE(xfer_send("/out", PEER, now) == 0);
        REQUIRE(xfer_send("/out/a.bin", PEER, now) == -EBUSY);
        xfer_status(&st);
        REQUIRE(st.file == 1);
        REQUIRE(st.files == 3);
        const uint32_t ended = st.generation;
        sendTo(o, now);
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_DONE);
        REQUIRE(st.generation == ended + 1);
        REQUIRE(st.file == 3);
        REQUIRE(st.refused == 0);
        REQUIRE(o.names.size() == 3);
    }
    SECTION("but the one refused")
    {
        o.refuse = "b.bin";
        REQUIRE(xfer_send("/out", PEER, now) == 0);
        sendTo(o, now);
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_DONE);
        REQUIRE(st.refused == 1);
        REQUIRE(o.names.size() == 2);
    }
    SECTION("until the link breaks")
    {
        o.lostFrom = 5;
        o.lostTo = 1000;
        REQUIRE(xfer_send("/out", PEER, now) == 0);
        sendTo(o, now);
        xfer_status(&st);
        REQUIRE(st.state == FILEXFER_FAILED);
        REQUIRE(st.error == -ETIMEDOUT);
        REQUIRE(st.file == 2);
        filexferRx_cancel(&o.rx);
    }
    SECTION("to a talkgroup")
    {
        REQUIRE(xfer_share("/out", 91, 50, now) == 0);
        std::vector<dmrDataPacket> all;
        do {
            now += 100;
            xfer_poll(now, false);
            dmrDataPacket pkt = {};
            if (xfer_takeTx(&pkt)) {
                pkt.src = PEER;
                all.push_back(pkt);
            }
            xfer_status(&st);
        } while (st.state == FILEXFER_ACTIVE);
        REQUIRE(st.state == FILEXFER_DONE);

        xfer_poll(now, true);
        for (const dmrDataPacket &pkt : all) {
            xfer_rxPacket(&pkt, OWN);
            xfer_poll(++now, true);
        }
        REQUIRE(readFile("/inbox/a.bin") == pattern(600, 1));
        REQUIRE(readFile("/inbox/b.bin") == pattern(900, 2));
        REQUIRE(readFile("/inbox/c.bin").empty());
    }
    xfer_dismiss();
    xfer_poll(++now, false);
}

TEST_CASE("Transfer: a part outlives the power", "[xfer]")
{
    freshVolume();
    memFile src;
    src.data = pattern(20000, 5);
    filexferTx tx;
    uint32_t now = 5000;

    REQUIRE(filexferTx_begin(&tx, &MEM_IO, &src, "map.bin", 20000, 4) == 0);
    receive(tx, true, now, 50);
    REQUIRE(tx.state == FILEXFER_ACTIVE);
    filexferTx_fail(&tx, -ECANCELED);
    const std::vector<std::string> left = parts();
    REQUIRE(left.size() == 1);

    const bool off = GENERATE(true, false);
    if (off) {
        // Switched off: what the flash has without the end of the file
        const std::vector<uint8_t> there =
            readFile(("/inbox/" + left[0]).c_str());
        REQUIRE(there.size() >= XFER_SYNC_BYTES);
        xfer_cancel();
        xfer_poll(++now, true);
        REQUIRE(parts().empty());
        writeFile(("/inbox/" + left[0]).c_str(), there);
    } else {
        now += FILEXFER_IDLE_TIMEOUT_MS;
        xfer_poll(now, true);
        REQUIRE(parts() == left);
    }
    xfer_dismiss();

    SECTION("then the same file goes on")
    {
        REQUIRE(filexferTx_begin(&tx, &MEM_IO, &src, "map.bin", 20000, 5) == 0);
        // Fewer answers than chunks: the start tells where to go on
        REQUIRE(receive(tx, true, now) < filexfer_chunkCount(20000) - 16);
        REQUIRE(tx.state == FILEXFER_DONE);
        REQUIRE(readFile("/inbox/map.bin") == src.data);
    }
    SECTION("then another file of that name starts at its beginning")
    {
        src.data[100] ^= 1;
        REQUIRE(filexferTx_begin(&tx, &MEM_IO, &src, "map.bin", 20000, 5) == 0);
        REQUIRE(receive(tx, true, now) == filexfer_chunkCount(20000));
        REQUIRE(tx.state == FILEXFER_DONE);
        REQUIRE(readFile("/inbox/map.bin") == src.data);
    }
    REQUIRE(parts().empty());
    xfer_dismiss();
    xfer_poll(++now, false);
}
