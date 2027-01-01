/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "protocols/data/fileshare.h"

/// A file in memory, read by a sender or written by a receiver.
struct File {
    std::vector<uint8_t> data;
    std::string name;
    int opened = 0;
    int kept = 0;
    int dropped = 0;
    int openError = 0;
};

static int readFile(void *ctx, uint32_t offset, void *buf, size_t len)
{
    const File *f = static_cast<File *>(ctx);
    const size_t n = std::min(len, f->data.size() - offset);
    memcpy(buf, f->data.data() + offset, n);
    return n;
}

static int openFile(void *ctx, const filexferOffer *offer)
{
    File *f = static_cast<File *>(ctx);
    if (f->openError != 0)
        return f->openError;
    f->opened++;
    f->name = offer->name;
    f->data.clear();
    return 0;
}

static int writeFile(void *ctx, const void *buf, size_t len)
{
    File *f = static_cast<File *>(ctx);
    const uint8_t *bytes = static_cast<const uint8_t *>(buf);
    f->data.insert(f->data.end(), bytes, bytes + len);
    return 0;
}

static int closeFile(void *ctx, const uint8_t how)
{
    File *f = static_cast<File *>(ctx);
    ((how == FILEXFER_KEEP) ? f->kept : f->dropped)++;
    return 0;
}

static const struct filexferIo io = { readFile, openFile, writeFile,
                                      closeFile };

using Packets = std::vector<std::vector<uint8_t>>;

static File makeFile(const size_t size)
{
    std::mt19937 rng(size);
    File f;
    f.data.resize(size);
    for (uint8_t &byte : f.data)
        byte = rng();
    return f;
}

static Packets send(File &file, const uint8_t percent, const uint16_t xfer = 77,
                    const char *name = "photo.jpg")
{
    struct fileshareTx tx;
    Packets all;
    REQUIRE(fileshareTx_begin(&tx, &io, &file, name, file.data.size(), xfer,
                              percent)
            == 0);
    for (;;) {
        std::vector<uint8_t> pkt(FILEXFER_PACKET_MAX);
        const size_t len = fileshareTx_next(&tx, pkt.data(), pkt.size());
        if (len == 0)
            break;
        pkt.resize(len);
        all.push_back(pkt);
    }
    REQUIRE(tx.state == FILEXFER_DONE);
    REQUIRE(all.size() == tx.total);
    return all;
}

struct Receiver {
    std::unique_ptr<struct fileshareRx> rx{ new struct fileshareRx };
    File file;

    Receiver()
    {
        fileshareRx_init(rx.get(), &io, &file);
    }

    void hear(const std::vector<uint8_t> &pkt, const uint32_t peer = 5)
    {
        fileshareRx_packet(rx.get(), peer, 1000, pkt.data(), pkt.size());
    }
};

TEST_CASE("A file for many arrives whole without losses", "[fileshare]")
{
    const size_t sizes[] = { 0, 1, 222, 223, 240, 3822, 3823, 9000, 65536 };

    for (const size_t size : sizes) {
        File file = makeFile(size);
        Receiver r;
        for (const std::vector<uint8_t> &pkt : send(file, 25))
            r.hear(pkt);
        REQUIRE(r.rx->state == FILEXFER_DONE);
        REQUIRE(r.file.data == file.data);
        REQUIRE(r.file.name == "photo.jpg");
        // The spare pieces after the end do not start it again
        REQUIRE(r.file.opened == 1);
        REQUIRE(r.file.kept == 1);
    }
}

TEST_CASE("Spare pieces replace lost ones, whichever they are", "[fileshare]")
{
    std::mt19937 rng(1);
    File file = makeFile(9000); // 38 pieces: 16, 16 and 6

    for (int run = 0; run < 200; run++) {
        const Packets all = send(file, 50);
        REQUIRE(all.size() == (24 + 24 + 9));
        Receiver r;
        const size_t starts[] = { 0, 24, 48, 57 };
        const size_t losses[] = { 8, 8, 3 };
        for (int b = 0; b < 3; b++) {
            std::vector<size_t> order;
            for (size_t i = starts[b]; i < starts[b + 1]; i++)
                order.push_back(i);
            std::shuffle(order.begin(), order.end(), rng);
            order.resize(order.size() - losses[b]);
            std::sort(order.begin(), order.end());
            for (const size_t i : order)
                r.hear(all[i]);
        }
        REQUIRE(r.rx->state == FILEXFER_DONE);
        REQUIRE(r.file.data == file.data);
    }
}

TEST_CASE("A file for many fails cleanly when too much is lost", "[fileshare]")
{
    File file = makeFile(9000);
    const Packets all = send(file, 25); // 20, 20 and 8 packets
    Receiver r;

    SECTION("of a later block")
    {
        for (size_t i = 0; i < all.size(); i++) {
            if ((i < 20) || (i >= 25))
                r.hear(all[i]);
        }
        REQUIRE(r.rx->error == -EIO);
        REQUIRE(r.file.opened == 1);
        REQUIRE(r.file.dropped == 1);
    }
    SECTION("of the first block: no file was made")
    {
        for (size_t i = 5; i < all.size(); i++)
            r.hear(all[i]);
        REQUIRE(r.rx->error == -EIO);
        REQUIRE(r.file.opened == 0);
        REQUIRE(r.file.dropped == 0);
    }
    SECTION("the sender stops")
    {
        for (size_t i = 0; i < 22; i++)
            r.hear(all[i]);
        fileshareRx_tick(r.rx.get(), 1000 + FILEXFER_IDLE_TIMEOUT_MS - 1);
        REQUIRE(r.rx->state == FILEXFER_ACTIVE);
        fileshareRx_tick(r.rx.get(), 1000 + FILEXFER_IDLE_TIMEOUT_MS);
        REQUIRE(r.rx->error == -ETIMEDOUT);
        REQUIRE(r.file.dropped == 1);
    }
    REQUIRE(r.rx->state == FILEXFER_FAILED);
    REQUIRE(r.file.kept == 0);

    // The next one arrives
    for (const std::vector<uint8_t> &pkt : send(file, 25, 78))
        r.hear(pkt);
    REQUIRE(r.rx->state == FILEXFER_DONE);
    REQUIRE(r.file.data == file.data);
}

TEST_CASE("Files for many of different radios do not mix", "[fileshare]")
{
    File one = makeFile(5000);
    File two = makeFile(6000);
    const Packets first = send(one, 25);
    const Packets second = send(two, 25);
    Receiver r;

    for (size_t i = 0; i < first.size(); i++) {
        r.hear(first[i], 5);
        if (i < (first.size() / 2))
            r.hear(second[i], 6);
    }
    REQUIRE(r.rx->state == FILEXFER_DONE);
    REQUIRE(r.file.data == one.data);

    // Switched on in the middle: nothing starts
    Receiver late;
    for (size_t i = 20; i < second.size(); i++)
        late.hear(second[i]);
    REQUIRE(late.rx->state == FILEXFER_IDLE);
}

TEST_CASE("Strange files for many are refused", "[fileshare]")
{
    File file = makeFile(3000);
    struct fileshareTx tx;
    REQUIRE(fileshareTx_begin(&tx, &io, &file, "", 10, 1, 25) == -EINVAL);
    REQUIRE(
        fileshareTx_begin(&tx, &io, &file, "a", FILEXFER_SIZE_MAX + 1, 1, 25)
        == -EFBIG);

    Receiver r;
    r.file.openError = -ENOSPC;
    for (const std::vector<uint8_t> &pkt : send(file, 25))
        r.hear(pkt);
    REQUIRE(r.rx->error == -ENOSPC);
    REQUIRE(r.file.dropped == 0);

    r.file.openError = 0;
    for (const std::vector<uint8_t> &pkt : send(file, 25, 79, "../x y"))
        r.hear(pkt);
    REQUIRE(r.file.name == "_._x_y");

    // Any header and content, with a right CRC
    std::mt19937 rng(3);
    for (int i = 0; i < 20000; i++) {
        uint8_t body[FILESHARE_PIECE];
        for (uint8_t &byte : body)
            byte = rng() % 4;
        const struct filexferHeader head = { static_cast<uint16_t>(rng() % 3),
                                             static_cast<uint16_t>(rng() % 90),
                                             static_cast<uint16_t>(rng() % 5),
                                             FILESHARE_TYPE };
        std::vector<uint8_t> pkt(FILEXFER_PACKET_MAX);
        filexfer_encode(pkt.data(), pkt.size(), &head, body, sizeof(body));
        r.hear(pkt);
    }
    REQUIRE(
        r.file.opened
        == (r.file.kept + r.file.dropped
            + ((r.rx->state == FILEXFER_ACTIVE) && (r.rx->name[0] != '\0'))));
}
