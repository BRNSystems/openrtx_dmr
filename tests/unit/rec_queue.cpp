/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>

#include "core/rec_queue.h"
#include "core/ima_adpcm.h"
#include "rtx/rtx.h"

static constexpr uint32_t HANG_MS = 2000;
static constexpr size_t FRAME_RECORD = REC_FRAME_HEAD_BYTES + 9; ///< AMBE+2.

static struct recCall dmrCall(const uint32_t src)
{
    struct recCall call;
    memset(&call, 0, sizeof(call));
    call.srcId = src;
    call.dstId = 9;
    call.mode = OPMODE_DMR;
    call.flags = REC_FLAG_RX;
    call.format = REC_FORMAT_AMBE;
    return call;
}

static void frameOf(uint8_t *frame, const uint8_t n)
{
    for (size_t i = 0; i < 9; i++)
        frame[i] = (uint8_t)(n + i);
}

/*
 * Pop a start record of a call, then the frame numbered n.
 */
static void requireStart(struct recQueue *q, const uint32_t src)
{
    struct recRecord rec;
    REQUIRE(recQueue_pop(q, &rec));
    REQUIRE(rec.kind == REC_RECORD_START);
    REQUIRE(rec.call.srcId == src);
}

static void requireFrame(struct recQueue *q, const uint8_t n)
{
    struct recRecord rec;
    uint8_t want[9];
    frameOf(want, n);

    REQUIRE(recQueue_pop(q, &rec));
    REQUIRE(rec.kind == REC_RECORD_FRAME);
    REQUIRE(rec.len == 9);
    REQUIRE(memcmp(rec.frame, want, 9) == 0);
}

TEST_CASE("Recorder queue: one call, one start", "[recorder][queue]")
{
    uint8_t buf[256];
    struct recQueue q;
    struct recCall call = dmrCall(100);
    struct recRecord rec;
    uint8_t frame[9];

    recQueue_init(&q, buf, sizeof(buf));
    REQUIRE_FALSE(recQueue_pop(&q, &rec));

    for (uint8_t i = 0; i < 3; i++) {
        frameOf(frame, i);
        REQUIRE(recQueue_frame(&q, &call, frame, 1000 + i * 20, HANG_MS) == 0);
    }

    requireStart(&q, 100);
    requireFrame(&q, 0);
    requireFrame(&q, 1);
    requireFrame(&q, 2);
    REQUIRE_FALSE(recQueue_pop(&q, &rec));
    REQUIRE(q.count == 0);
}

TEST_CASE("Recorder queue: file boundaries", "[recorder][queue]")
{
    uint8_t buf[256];
    struct recQueue q;
    struct recCall a = dmrCall(100);
    struct recCall b = dmrCall(200);
    uint8_t frame[9];

    recQueue_init(&q, buf, sizeof(buf));
    frameOf(frame, 0);
    REQUIRE(recQueue_frame(&q, &a, frame, 0, HANG_MS) == 0);

    SECTION("Another caller")
    {
        frameOf(frame, 1);
        REQUIRE(recQueue_frame(&q, &b, frame, 20, HANG_MS) == 0);
        requireStart(&q, 100);
        requireFrame(&q, 0);
        requireStart(&q, 200);
        requireFrame(&q, 1);
    }

    SECTION("Own TX after RX")
    {
        struct recCall tx = a;
        tx.flags = REC_FLAG_TX;
        frameOf(frame, 1);
        REQUIRE(recQueue_frame(&q, &tx, frame, 20, HANG_MS) == 0);
        requireStart(&q, 100);
        requireFrame(&q, 0);
        requireStart(&q, 100);
        requireFrame(&q, 1);
    }

    SECTION("A gap up to the hang time stays in the file")
    {
        frameOf(frame, 1);
        REQUIRE(recQueue_frame(&q, &a, frame, HANG_MS, HANG_MS) == 0);
        REQUIRE_FALSE(recQueue_expire(&q, 2 * HANG_MS, HANG_MS));
        requireStart(&q, 100);
        requireFrame(&q, 0);
        requireFrame(&q, 1);
    }

    SECTION("A longer gap starts a new file")
    {
        frameOf(frame, 1);
        REQUIRE(recQueue_frame(&q, &a, frame, HANG_MS + 1, HANG_MS) == 0);
        requireStart(&q, 100);
        requireFrame(&q, 0);
        requireStart(&q, 100);
        requireFrame(&q, 1);
    }

    SECTION("Expiry ends the file once")
    {
        REQUIRE(q.open);
        REQUIRE_FALSE(recQueue_expire(&q, HANG_MS, HANG_MS));
        REQUIRE(recQueue_expire(&q, HANG_MS + 1, HANG_MS));
        REQUIRE_FALSE(q.open);
        REQUIRE_FALSE(recQueue_expire(&q, HANG_MS + 2, HANG_MS));
        frameOf(frame, 1);
        REQUIRE(recQueue_frame(&q, &a, frame, HANG_MS + 3, HANG_MS) == 0);
        requireStart(&q, 100);
        requireFrame(&q, 0);
        requireStart(&q, 100);
        requireFrame(&q, 1);
    }

    SECTION("End")
    {
        recQueue_end(&q);
        frameOf(frame, 1);
        REQUIRE(recQueue_frame(&q, &a, frame, 20, HANG_MS) == 0);
        requireStart(&q, 100);
        requireFrame(&q, 0);
        requireStart(&q, 100);
        requireFrame(&q, 1);
    }
}

TEST_CASE("Recorder queue: manual recording", "[recorder][queue]")
{
    uint8_t buf[256];
    struct recQueue q;
    struct recCall a = dmrCall(100);
    struct recCall b = dmrCall(200);
    uint8_t frame[9];

    a.flags |= REC_FLAG_MANUAL;
    b.flags = REC_FLAG_TX | REC_FLAG_MANUAL;
    recQueue_init(&q, buf, sizeof(buf));

    frameOf(frame, 0);
    REQUIRE(recQueue_frame(&q, &a, frame, 0, 0) == 0);
    frameOf(frame, 1);
    REQUIRE(recQueue_frame(&q, &b, frame, 60000, 0) == 0);
    REQUIRE_FALSE(recQueue_expire(&q, 120000, 0));

    requireStart(&q, 100);
    requireFrame(&q, 0);
    requireFrame(&q, 1);

    // Another format still needs another file
    struct recCall c2 = a;
    c2.format = REC_FORMAT_CODEC2;
    uint8_t c2frame[8] = { 0 };
    REQUIRE(recQueue_frame(&q, &c2, c2frame, 60020, 0) == 0);
    struct recRecord rec;
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_START);
    REQUIRE(rec.call.format == REC_FORMAT_CODEC2);
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.len == 8);
}

TEST_CASE("Recorder queue: full and wrap round", "[recorder][queue]")
{
    // Room for a start and 3 frames, and 2 bytes more
    constexpr size_t SIZE = REC_START_BYTES + 3 * FRAME_RECORD + 2;
    uint8_t buf[SIZE];
    struct recQueue q;
    struct recCall a = dmrCall(100);
    struct recCall b = dmrCall(200);
    uint8_t frame[9];

    recQueue_init(&q, buf, sizeof(buf));

    for (uint8_t i = 0; i < 3; i++) {
        frameOf(frame, i);
        REQUIRE(recQueue_frame(&q, &a, frame, i * 20, HANG_MS) == 0);
    }

    frameOf(frame, 3);
    REQUIRE(recQueue_frame(&q, &a, frame, 60, HANG_MS) == -ENOSPC);
    REQUIRE(q.dropped == 1);

    // Room for one frame but not a start with it: neither goes in
    requireStart(&q, 100);
    frameOf(frame, 4);
    REQUIRE(recQueue_frame(&q, &b, frame, 80, HANG_MS) == -ENOSPC);
    REQUIRE(q.dropped == 2);
    REQUIRE(recQueue_sameCall(&q.current, &a));

    // Frames of the same call go on, across the end of the ring
    REQUIRE(recQueue_frame(&q, &a, frame, 80, HANG_MS) == 0);
    REQUIRE(q.head < REC_START_BYTES);
    requireFrame(&q, 0);
    requireFrame(&q, 1);
    requireFrame(&q, 2);
    requireFrame(&q, 4);

    // Now the start fits, wrapped round
    frameOf(frame, 5);
    REQUIRE(recQueue_frame(&q, &b, frame, 100, HANG_MS) == 0);
    requireStart(&q, 200);
    requireFrame(&q, 5);

    struct recRecord rec;
    REQUIRE_FALSE(recQueue_pop(&q, &rec));

    // Unknown format
    struct recCall bad = a;
    bad.format = 0;
    REQUIRE(recQueue_frame(&q, &bad, frame, 120, HANG_MS) == -EINVAL);
}

TEST_CASE("Recorder queue: the sample rate is part of the call",
          "[recorder][queue]")
{
    uint8_t buf[2048];
    struct recQueue q;
    struct recCall call;
    struct recRecord rec;
    uint8_t frame[REC_FRAME_MAX] = { 0 };

    memset(&call, 0, sizeof(call));
    call.mode = OPMODE_FM;
    call.flags = REC_FLAG_RX;
    call.format = REC_FORMAT_PCM;
    call.rate = REC_RATE_16K;

    recQueue_init(&q, buf, sizeof(buf));
    REQUIRE(recQueue_frame(&q, &call, frame, 0, 0) == 0);
    REQUIRE(recQueue_frame(&q, &call, frame, 20, 0) == 0);

    // A frame of another rate starts a file, even of a manual recording
    call.rate = 0;
    REQUIRE(recQueue_frame(&q, &call, frame, 40, 0) == 0);

    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_START);
    REQUIRE(rec.call.rate == REC_RATE_16K);
    // The two 16 kHz frames, then the new file
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind != REC_RECORD_START);
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind != REC_RECORD_START);
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_START);
    REQUIRE(rec.call.rate == 0);
}

TEST_CASE("Recorder queue: start record keeps the call", "[recorder][queue]")
{
    uint8_t buf[128];
    struct recQueue q;
    struct recCall m17;
    struct recRecord rec;
    uint8_t frame[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    memset(&m17, 0, sizeof(m17));
    strcpy(m17.callsign, "OM0ABC");
    m17.mode = OPMODE_M17;
    m17.flags = REC_FLAG_TX;
    m17.format = REC_FORMAT_CODEC2;

    recQueue_init(&q, buf, sizeof(buf));
    REQUIRE(recQueue_frame(&q, &m17, frame, 0, HANG_MS) == 0);
    REQUIRE(q.count == REC_START_BYTES + REC_FRAME_HEAD_BYTES + 8);

    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_START);
    REQUIRE(recQueue_sameCall(&rec.call, &m17));
    REQUIRE(strcmp(rec.call.callsign, "OM0ABC") == 0);
}

TEST_CASE("Recorder queue: interrupted ADPCM ends before the next block",
          "[recorder][queue][adpcm]")
{
    uint8_t buf[512];
    uint8_t frame[IMA_ADPCM_BLOCK_BYTES] = {};
    struct recQueue q;
    struct recCall call = {};
    struct recRecord rec;
    call.format = REC_FORMAT_ADPCM;
    call.flags = REC_FLAG_TX | REC_FLAG_MANUAL;
    recQueue_init(&q, buf, sizeof(buf));

    REQUIRE(recQueue_adpcm(&q, &call, frame, 0, 0, 0) == -EINVAL);
    REQUIRE(recQueue_adpcm(&q, &call, frame, 161, 0, 0) == 0);
    REQUIRE(recQueue_adpcm(&q, &call, frame, 42, 20, 0) == 0);
    REQUIRE(recQueue_adpcm(&q, &call, frame, 161, 40, 0) == 0);
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_START);
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_ADPCM);
    REQUIRE(rec.samples == 161);
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_ADPCM);
    REQUIRE(rec.samples == 42);
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_START);
    REQUIRE(recQueue_pop(&q, &rec));
    REQUIRE(rec.kind == REC_RECORD_ADPCM);
    REQUIRE(rec.samples == 161);
    REQUIRE_FALSE(recQueue_pop(&q, &rec));
}
