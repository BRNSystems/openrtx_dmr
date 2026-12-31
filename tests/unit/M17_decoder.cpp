/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <random>
#include <vector>

#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"

using namespace M17;

/**
 * Frames of a stream whose META field changes at every superframe, as it does
 * with a meta text of several blocks or with position updates.
 *
 * @param superframes: number of superframes.
 * @param frames: stream frames, without the LSF frame.
 * @param lsfs: LSF of each superframe.
 */
static void changingMetaStream(const size_t superframes,
                               std::vector<frame_t> &frames,
                               std::vector<LinkSetupFrame> &lsfs)
{
    FrameEncoder enc;
    LinkSetupFrame lsf;
    lsf.clear();
    lsf.setSource("N0CALL");
    lsf.setDestination("ALL");

    frame_t frame;
    enc.encodeLsf(lsf, frame);
    lsfs.push_back(enc.getCurrentLsf());

    for (size_t sf = 0; sf < superframes; sf++) {
        for (size_t f = 0; f < 6; f++) {
            payload_t payload;
            payload.fill(static_cast<uint8_t>(sf * 6 + f));
            enc.encodeStreamFrame(payload, frame, false);
            frames.push_back(frame);
        }

        // Next superframe: another META block
        LinkSetupFrame next = enc.getCurrentLsf();
        memset(next.metadata().raw_data, static_cast<int>(0x10 + sf),
               sizeof(next.metadata().raw_data));
        enc.updateLsfData(next);
        next.updateCrc();
        lsfs.push_back(next);
    }
}

/**
 * Index of the superframe LSF equal to the given one.
 *
 * @param lsf: assembled LSF.
 * @param lsfs: LSF of each superframe.
 * @return its index, or lsfs.size() if none is equal.
 */
static size_t lsfIndex(const LinkSetupFrame &lsf,
                       std::vector<LinkSetupFrame> &lsfs)
{
    LinkSetupFrame copy = lsf;
    for (size_t k = 0; k < lsfs.size(); k++) {
        if (memcmp(copy.getData(), lsfs[k].getData(), sizeof(copy)) == 0)
            return k;
    }

    return lsfs.size();
}

TEST_CASE("Decoder assembles the LSF of a late entry while META changes",
          "[m17][decoder][lich]")
{
    // META changes at each superframe boundary, LICH segments 2 to 5. A
    // receiver joining at any segment must still assemble a valid LSF, that
    // of one superframe, within two superframes.
    std::vector<frame_t> frames;
    std::vector<LinkSetupFrame> lsfs;
    changingMetaStream(10, frames, lsfs);

    // From the third superframe on, every superframe has its own META
    for (size_t start = 12; start < 18; start++) {
        CAPTURE(start);
        FrameDecoder dec;
        dec.reset();

        size_t got = 0;
        for (size_t i = start; i < frames.size(); i++) {
            dec.decodeFrame(frames[i]);
            if (dec.getLsf().valid()) {
                got = i;
                break;
            }
        }

        REQUIRE(got != 0);
        REQUIRE(got - start < 12);

        // The LSF of one superframe, not a mix of two
        REQUIRE(lsfIndex(dec.getLsf(), lsfs) < lsfs.size());
    }
}

TEST_CASE("Decoder follows META changes after a lost LICH segment",
          "[m17][decoder][lich]")
{
    std::vector<frame_t> frames;
    std::vector<LinkSetupFrame> lsfs;
    changingMetaStream(8, frames, lsfs);

    // Lost frames: one LICH segment of the second superframe goes missing
    for (size_t lost = 6; lost < 12; lost++) {
        CAPTURE(lost);
        FrameDecoder dec;
        dec.reset();

        for (size_t i = 0; i < frames.size(); i++) {
            if (i != lost)
                dec.decodeFrame(frames[i]);
        }

        // Still updated: the LSF of one of the last two superframes. The
        // encoder sends an update from the superframe after the next one.
        size_t last = (frames.size() - 1) / 6 - 1;
        size_t k = lsfIndex(dec.getLsf(), lsfs);
        REQUIRE(dec.getLsf().valid());
        REQUIRE(k <= last);
        REQUIRE(k + 1 >= last);
    }
}

TEST_CASE("Decoder takes no LICH segments of a previous transmission",
          "[m17][decoder][lich]")
{
    // Station A leaves segments 1 to 5 behind, then the LSF frame of station B
    // arrives corrupted. Both call the same destination, so segment 0 of B
    // completes the LSF of A: it must not be taken for the one of B.
    std::vector<frame_t> first;
    std::vector<LinkSetupFrame> firstLsfs;
    changingMetaStream(1, first, firstLsfs);

    FrameEncoder enc;
    LinkSetupFrame other;
    other.clear();
    other.setSource("OTHER");
    other.setDestination("ALL");
    frame_t lsfFrame;
    enc.encodeLsf(other, lsfFrame);

    // Damage the payload only, the frame is still detected as an LSF
    for (size_t i = 2; i < lsfFrame.size(); i += 2)
        lsfFrame[i] ^= 0xFF;

    FrameDecoder dec;
    dec.reset();
    for (size_t i = 1; i < 6; i++)
        dec.decodeFrame(first[i]);

    REQUIRE(dec.decodeFrame(lsfFrame) == FrameType::LINK_SETUP);
    REQUIRE_FALSE(dec.getLsf().valid());

    // The LSF gets valid with the last segment of B, not before
    for (size_t i = 0; i < 6; i++) {
        CAPTURE(i);
        payload_t payload;
        payload.fill(0x55);
        frame_t frame;
        enc.encodeStreamFrame(payload, frame, false);
        dec.decodeFrame(frame);
        REQUIRE(dec.getLsf().valid() == (i == 5));
    }

    LinkSetupFrame lsf = dec.getLsf();
    LinkSetupFrame want = enc.getCurrentLsf();
    REQUIRE(memcmp(lsf.getData(), want.getData(), sizeof(lsf)) == 0);
}

TEST_CASE("Decoder reports whether the last stream payload was accepted",
          "[m17][decoder]")
{
    FrameEncoder enc;
    LinkSetupFrame lsf;
    lsf.clear();
    lsf.setSource("N0CALL");
    lsf.setDestination("ALL");
    frame_t good;
    enc.encodeLsf(lsf, good);

    payload_t payload;
    payload.fill(0x5A);
    enc.encodeStreamFrame(payload, good, false);

    FrameDecoder dec;
    dec.reset();
    REQUIRE(dec.streamFrameValid() == false);

    // First stream frame of the transmission undecodable: the frame read back
    // is the cleared one, and is reported as not accepted
    std::mt19937 rng(11);
    frame_t bad = good;
    for (size_t i = 2; i < bad.size(); i++)
        bad[i] = static_cast<uint8_t>(rng());
    REQUIRE(dec.decodeFrame(bad) == FrameType::STREAM);
    REQUIRE(dec.streamFrameValid() == false);

    REQUIRE(dec.decodeFrame(good) == FrameType::STREAM);
    REQUIRE(dec.streamFrameValid() == true);
    StreamFrame got = dec.getStreamFrame();
    REQUIRE(memcmp(got.data(), payload.data(), payload.size()) == 0);

    // A later rejected frame keeps the previous payload, not accepted
    REQUIRE(dec.decodeFrame(bad) == FrameType::STREAM);
    REQUIRE(dec.streamFrameValid() == false);
    got = dec.getStreamFrame();
    REQUIRE(memcmp(got.data(), payload.data(), payload.size()) == 0);

    dec.decodeFrame(good);
    dec.reset();
    REQUIRE(dec.streamFrameValid() == false);
}
