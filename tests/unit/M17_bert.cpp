/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <cstddef>

#include "protocols/M17/Bert.hpp"
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/Utils.hpp"

using namespace M17;

static constexpr size_t PRBS9_PERIOD = 511;

static void flip(bert_t &frame, const size_t bit)
{
    setBit(frame, bit, !getBit(frame, bit));
}

static void flip(frame_t &frame, const size_t bit)
{
    setBit(frame, bit, !getBit(frame, bit));
}

TEST_CASE("BERT pattern is a maximal length PRBS9", "[m17][bert]")
{
    Bert bert;
    std::array<bool, 2 * PRBS9_PERIOD> seq;
    size_t n = 0;

    // Enough frames for two periods of the sequence
    while (n < seq.size()) {
        bert_t frame;
        bert.generate(frame);
        for (size_t i = 0; (i < Bert::BITS) && (n < seq.size()); i++)
            seq[n++] = getBit(frame, i);

        // The spare bits of the last byte stay zero
        REQUIRE((frame[frame.size() - 1] & 0x07) == 0);
    }

    size_t ones = 0;
    for (size_t i = 0; i < PRBS9_PERIOD; i++) {
        REQUIRE(seq[i] == seq[i + PRBS9_PERIOD]);
        ones += seq[i] ? 1 : 0;
    }

    // A maximal length sequence of degree 9: 256 ones, 255 zeros
    REQUIRE(ones == 256);
}

TEST_CASE("BERT checker locks and counts no errors", "[m17][bert]")
{
    Bert tx;
    Bert rx;
    bert_t frame;

    tx.generate(frame);
    rx.check(frame, 0);
    REQUIRE(rx.locked());
    REQUIRE(rx.frames() == 1);

    // The first frame partly went into the lock
    uint32_t first = rx.bits();
    REQUIRE(first < Bert::BITS);
    REQUIRE(first > 0);

    for (int i = 0; i < 10; i++) {
        tx.generate(frame);
        rx.check(frame, 3);
    }

    REQUIRE(rx.bits() == first + 10 * Bert::BITS);
    REQUIRE(rx.errors() == 0);
    REQUIRE(rx.corrected() == 3 * 10);
    REQUIRE(rx.frames() == 11);
}

TEST_CASE("BERT checker counts injected errors", "[m17][bert]")
{
    Bert tx;
    Bert rx;
    bert_t frame;

    tx.generate(frame);
    rx.check(frame, 0);
    const uint32_t first = rx.bits();

    tx.generate(frame);
    flip(frame, 0);
    flip(frame, 100);
    flip(frame, Bert::BITS - 1);
    rx.check(frame, 0);

    REQUIRE(rx.locked());
    REQUIRE(rx.errors() == 3);
    REQUIRE(rx.bits() == first + Bert::BITS);
}

TEST_CASE("BERT checker locks again after a lost frame", "[m17][bert]")
{
    Bert tx;
    Bert rx;
    bert_t frame;

    tx.generate(frame);
    rx.check(frame, 0);
    tx.generate(frame);
    rx.check(frame, 0);
    const uint32_t before = rx.bits();

    // One frame never arrives: the next is out of step
    tx.generate(frame);
    tx.generate(frame);
    rx.check(frame, 0);
    REQUIRE_FALSE(rx.locked());
    REQUIRE(rx.bits() == before);
    REQUIRE(rx.errors() == 0);

    // Locked again on the following ones, without errors
    for (int i = 0; i < 3; i++) {
        tx.generate(frame);
        rx.check(frame, 0);
    }
    REQUIRE(rx.locked());
    REQUIRE(rx.errors() == 0);
    REQUIRE(rx.bits() > before);
}

TEST_CASE("BERT reset clears the counters", "[m17][bert]")
{
    Bert bert;
    bert_t frame;

    bert.generate(frame);
    bert.check(frame, 1);
    bert.reset();

    REQUIRE_FALSE(bert.locked());
    REQUIRE(bert.bits() == 0);
    REQUIRE(bert.errors() == 0);
    REQUIRE(bert.corrected() == 0);
    REQUIRE(bert.frames() == 0);
}

TEST_CASE("BERT frame encode and decode round trip", "[m17][bert]")
{
    Bert bert;
    FrameEncoder encoder;
    FrameDecoder decoder;
    bert_t sent;
    frame_t coded;

    decoder.enableBert(true);

    for (int i = 0; i < 5; i++) {
        bert.generate(sent);
        encoder.encodeBertFrame(sent, coded);

        REQUIRE(coded[0] == BERT_SYNC_WORD[0]);
        REQUIRE(coded[1] == BERT_SYNC_WORD[1]);
        REQUIRE(decoder.decodeFrame(coded) == FrameType::BERT);
        REQUIRE(decoder.getBertFrame() == sent);
        REQUIRE(decoder.getBertCorrected() == 0);
    }
}

TEST_CASE("BERT frame survives channel bit errors", "[m17][bert]")
{
    Bert bert;
    FrameEncoder encoder;
    FrameDecoder decoder;
    bert_t sent;
    frame_t coded;

    decoder.enableBert(true);
    bert.generate(sent);
    encoder.encodeBertFrame(sent, coded);

    // Spread out errors in the payload, after the sync word
    for (size_t bit = 30; bit < 8 * coded.size(); bit += 70)
        flip(coded, bit);

    REQUIRE(decoder.decodeFrame(coded) == FrameType::BERT);
    REQUIRE(decoder.getBertFrame() == sent);
    REQUIRE(decoder.getBertCorrected() > 0);
}

TEST_CASE("BERT frames are not recognised unless enabled", "[m17][bert]")
{
    Bert bert;
    FrameEncoder encoder;
    FrameDecoder decoder;
    bert_t sent;
    frame_t coded;

    bert.generate(sent);
    encoder.encodeBertFrame(sent, coded);

    REQUIRE(decoder.decodeFrame(coded) != FrameType::BERT);
}
