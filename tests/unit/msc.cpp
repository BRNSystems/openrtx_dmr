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
#include <vector>

#include "core/fs.h"
#include "core/msc.h"
#include "core/nvmem_access.h"
#include "interfaces/nvmem.h"

/*
 * The USB disk on the Linux NVM backend, driven the way a PC drives it: a
 * CBW, the data phase in 64-byte packets, the CSW.
 */
static constexpr size_t PACKET = 64;
static constexpr uint32_t SECTORS = 256; // 128 KB, 32 chunks

struct Result {
    std::vector<uint8_t> data;
    uint32_t residue;
    uint8_t status;
};

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/msc_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static std::vector<uint8_t> cbw(const std::vector<uint8_t> &cb, uint32_t length,
                                bool in, uint32_t tag = 7)
{
    std::vector<uint8_t> w(MSC_CBW_SIZE, 0);
    const uint32_t fields[3] = { 0x43425355u, tag, length };

    for (size_t f = 0; f < 3; f++) {
        for (size_t i = 0; i < 4; i++)
            w[f * 4 + i] = fields[f] >> (8 * i);
    }
    w[12] = in ? 0x80 : 0x00;
    w[14] = cb.size();
    std::copy(cb.begin(), cb.end(), w.begin() + 15);
    return w;
}

static std::vector<uint8_t> rw10(uint8_t op, uint32_t lba, uint16_t count)
{
    return { op,
             0,
             uint8_t(lba >> 24),
             uint8_t(lba >> 16),
             uint8_t(lba >> 8),
             uint8_t(lba),
             0,
             uint8_t(count >> 8),
             uint8_t(count),
             0 };
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24);
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

// One command, its data out in packets, the data in collected, the CSW
static Result run(const std::vector<uint8_t> &cb, uint32_t length, bool in,
                  const std::vector<uint8_t> &out = {})
{
    Result r;
    uint8_t packet[PACKET];
    uint8_t csw[MSC_CSW_SIZE];

    std::vector<uint8_t> w = cbw(cb, length, in);
    REQUIRE(msc_command(w.data(), w.size()) == 0);

    size_t sent = 0;
    while (msc_phase() == MSC_PHASE_DATA_OUT) {
        size_t n = std::min(PACKET, out.size() - sent);
        REQUIRE(n > 0);
        REQUIRE(msc_dataLeft() == out.size() - sent);
        msc_dataOut(&out[sent], n);
        sent += n;
    }
    while (msc_phase() == MSC_PHASE_DATA_IN) {
        size_t n = msc_dataIn(packet, PACKET);
        r.data.insert(r.data.end(), packet, packet + n);
    }

    REQUIRE(msc_phase() == MSC_PHASE_STATUS);
    msc_status(csw);
    REQUIRE(le32(csw) == 0x53425355u);
    REQUIRE(le32(&csw[4]) == 7);
    r.residue = le32(&csw[8]);
    r.status = csw[12];
    REQUIRE(msc_phase() == MSC_PHASE_COMMAND);
    return r;
}

static std::vector<uint8_t> pattern(size_t sectors, uint8_t seed)
{
    std::vector<uint8_t> v(sectors * MSC_SECTOR_SIZE);

    for (size_t i = 0; i < v.size(); i++)
        v[i] = uint8_t(i * 31 + seed + (i >> 9));
    return v;
}

static uint8_t senseKey()
{
    Result r = run({ 0x03, 0, 0, 0, 18, 0 }, 18, true);
    REQUIRE(r.data.size() == 18);
    return r.data[2];
}

static uint8_t senseAsc()
{
    Result r = run({ 0x03, 0, 0, 0, 18, 0 }, 18, true);
    return r.data[12];
}

TEST_CASE("USB disk: identity and size", "[msc]")
{
    freshVolume();
    REQUIRE(msc_diskSectors(1) == 4096); // 2 MB, the default
    REQUIRE(msc_diskSectors(3) == 16384);
    REQUIRE(msc_open(SECTORS) == 0);
    REQUIRE(msc_sectors() == SECTORS);

    Result r = run({ 0x12, 0, 0, 0, 36, 0 }, 36, true);
    REQUIRE(r.status == 0);
    REQUIRE(r.data.size() == 36);
    REQUIRE(r.data[1] == 0x80);
    REQUIRE(memcmp(&r.data[8], "OpenRTX ", 8) == 0);

    r = run({ 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 8, true);
    REQUIRE(be32(&r.data[0]) == SECTORS - 1);
    REQUIRE(be32(&r.data[4]) == MSC_SECTOR_SIZE);

    r = run({ 0x23, 0, 0, 0, 0, 0, 0, 0, 252, 0 }, 252, true);
    REQUIRE(r.data.size() == 12);
    REQUIRE(r.residue == 240);
    REQUIRE(be32(&r.data[4]) == SECTORS);

    r = run({ 0x1A, 0, 0x3F, 0, 192, 0 }, 192, true);
    REQUIRE(r.data.size() == 4);
    REQUIRE((r.data[2] & 0x80) == 0); // Not write protected

    REQUIRE(run({ 0x00, 0, 0, 0, 0, 0 }, 0, false).status == 0);
    msc_close();

    // An existing disk keeps its size
    REQUIRE(msc_open(SECTORS * 4) == 0);
    REQUIRE(msc_sectors() == SECTORS);
    msc_close();
}

TEST_CASE("USB disk: sectors written read back, across a reopen", "[msc]")
{
    freshVolume();
    REQUIRE(msc_open(SECTORS) == 0);

    // A new disk reads as zeros
    Result r = run(rw10(0x28, 0, 2), 1024, true);
    REQUIRE(r.status == 0);
    REQUIRE(r.data == std::vector<uint8_t>(1024, 0));

    // Unaligned, across chunk boundaries: sectors 5 to 21
    std::vector<uint8_t> a = pattern(17, 1);
    r = run(rw10(0x2A, 5, 17), a.size(), false, a);
    REQUIRE(r.status == 0);
    REQUIRE(r.residue == 0);

    // One sector inside, then the last sector of the disk
    std::vector<uint8_t> b = pattern(1, 99);
    REQUIRE(run(rw10(0x2A, 9, 1), 512, false, b).status == 0);
    std::vector<uint8_t> c = pattern(1, 7);
    REQUIRE(run(rw10(0x2A, SECTORS - 1, 1), 512, false, c).status == 0);

    std::vector<uint8_t> expect(SECTORS * MSC_SECTOR_SIZE, 0);
    std::copy(a.begin(), a.end(), expect.begin() + 5 * 512);
    std::copy(b.begin(), b.end(), expect.begin() + 9 * 512);
    std::copy(c.begin(), c.end(), expect.end() - 512);

    msc_close();
    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_mount() == 0);
    REQUIRE(msc_open(SECTORS) == 0);

    r = run(rw10(0x28, 0, SECTORS), SECTORS * 512, true);
    REQUIRE(r.status == 0);
    REQUIRE(r.data == expect);
    msc_close();
}

TEST_CASE("USB disk: chunks of zeros take no space", "[msc]")
{
    freshVolume();
    REQUIRE(msc_open(SECTORS) == 0);

    struct fsUsage before, after, cleared;
    REQUIRE(fs_usage(&before) == 0);
    std::vector<uint8_t> a = pattern(32, 3);
    REQUIRE(run(rw10(0x2A, 32, 32), a.size(), false, a).status == 0);
    REQUIRE(fs_usage(&after) == 0);
    REQUIRE(after.blocksUsed > before.blocksUsed + 3);

    std::vector<uint8_t> zero(a.size(), 0);
    REQUIRE(run(rw10(0x2A, 32, 32), zero.size(), false, zero).status == 0);
    REQUIRE(fs_usage(&cleared) == 0);
    REQUIRE(cleared.blocksUsed + 2 <= after.blocksUsed); // metadata may grow

    struct fsInfo info;
    REQUIRE(fs_stat(MSC_DISK_DIR "/00/04", &info) == -ENOENT);
    msc_close();
}

TEST_CASE("USB disk: refusals", "[msc]")
{
    freshVolume();
    REQUIRE(fs_unmount() == 0);
    REQUIRE(msc_open(SECTORS) == -ENODEV);
    REQUIRE(fs_mount() == 0);
    REQUIRE(msc_open(SECTORS) == 0);

    // Not a CBW: the driver stalls until the reset
    std::vector<uint8_t> w = cbw({ 0x00 }, 0, false);
    REQUIRE(msc_command(w.data(), 30) == -EINVAL);
    w[0] = 'X';
    REQUIRE(msc_command(w.data(), w.size()) == -EINVAL);
    w = cbw({ 0x00 }, 0, false);
    w[13] = 1; // LUN 1
    REQUIRE(msc_command(w.data(), w.size()) == -EINVAL);
    msc_reset();

    // Unknown command
    Result r = run({ 0xFF, 0, 0, 0, 0, 0 }, 0, false);
    REQUIRE(r.status == 1);
    REQUIRE(senseKey() == 0x05);
    REQUIRE(senseKey() == 0x00); // The sense is read once

    // Past the end: a READ sends nothing, a WRITE's data is dropped
    r = run(rw10(0x28, SECTORS - 1, 2), 1024, true);
    REQUIRE(r.status == 1);
    REQUIRE(r.data.empty());
    REQUIRE(r.residue == 1024);
    REQUIRE(senseAsc() == 0x21);

    std::vector<uint8_t> a = pattern(2, 5);
    r = run(rw10(0x2A, SECTORS, 2), a.size(), false, a);
    REQUIRE(r.status == 1);
    REQUIRE(r.residue == 1024);
    REQUIRE(senseAsc() == 0x21);

    // The PC expects less than the command moves, or the other direction
    REQUIRE(run(rw10(0x28, 0, 2), 512, true).status == 2);
    REQUIRE(run(rw10(0x28, 0, 1), 512, false, pattern(1, 0)).status == 2);

    // Eject: then not ready
    REQUIRE(run({ 0x1B, 0, 0, 0, 0x02, 0 }, 0, false).status == 0);
    REQUIRE(msc_ejected());
    REQUIRE(run({ 0x00, 0, 0, 0, 0, 0 }, 0, false).status == 1);
    REQUIRE(senseKey() == 0x02);
    msc_close();
}

TEST_CASE("USB disk: the PC reaches only its own files", "[msc]")
{
    freshVolume();
    struct fsFile *f;
    REQUIRE(fs_open(&f, "/keep.txt", FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(f, "radio file", 10) == 10);
    REQUIRE(fs_close(f) == 0);

    REQUIRE(msc_open(SECTORS) == 0);
    std::vector<uint8_t> all = pattern(SECTORS, 9);
    REQUIRE(run(rw10(0x2A, 0, SECTORS), all.size(), false, all).status == 0);
    msc_close();

    char text[16] = {};
    REQUIRE(fs_open(&f, "/keep.txt", FS_O_READ) == 0);
    REQUIRE(fs_read(f, text, sizeof(text)) == 10);
    REQUIRE(fs_close(f) == 0);
    REQUIRE(strcmp(text, "radio file") == 0);
}
