/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "core/crc.h"
#include "protocols/data/dmr_arq.h"
#include "protocols/data/dmr_data.h"

/*
 * Rate 3/4 confirmed blocks captured from a Hytera and an AnyTone radio, from
 * ok-dmrlib (https://github.com/OK-DMR/ok-dmrlib, okdmr/tests): used as data
 * only. User data, serial number, CRC-9 with the mask of the rate.
 */
struct crc9Vector {
    const char *data;
    uint8_t serial;
    uint16_t crc;
};

static const struct crc9Vector CRC9_VECTORS[] = {
    { "47004d00500054002e004a0047004100", 17, 459 },
    { "2e00570047005400500044002e004a00", 16, 138 },
    { "4100470054002e00410047002e005400", 2, 2 },
    { "0100000101004d004d00470054002e00", 0, 409 },
    { "0001410048004f004a000000a197ccb4", 0, 447 },
    { "000000000000000000000000f486aed8", 2, 312 },
};
static constexpr uint16_t CRC9_MASK_RATE34 = 0x1FF;

static constexpr uint32_t SRC_ID = 2308094;
static constexpr uint32_t DST_ID = 2308092;
static constexpr uint8_t RATES[] = { DMR_DATA_RATE12, DMR_DATA_RATE34,
                                     DMR_DATA_RATE1 };

static std::vector<uint8_t> fromHex(const std::string &hex)
{
    std::vector<uint8_t> out;

    for (size_t i = 0; (i + 1) < hex.size(); i += 2)
        out.push_back(std::stoi(hex.substr(i, 2), nullptr, 16));

    return out;
}

static struct dmrDataPacket makePacket(const size_t len, const uint8_t rate,
                                       const uint8_t format)
{
    struct dmrDataPacket pkt = {};

    pkt.src = SRC_ID;
    pkt.dst = DST_ID;
    pkt.sap = DMR_SAP_IP;
    pkt.format = format;
    pkt.rate = rate;
    pkt.seq = 5;
    pkt.len = len;
    for (size_t i = 0; i < len; i++)
        pkt.data[i] = (i * 7) + 3;

    return pkt;
}

/**
 * Feed a transmission to a receiver, without some of its blocks.
 *
 * @param lost: positions in the transmission of the blocks not received.
 * @param damaged: position of a block received with a wrong bit, or -1.
 * @return true if it completed a packet.
 */
static bool feed(struct dmrDataRx *rx, const uint8_t *bursts, const int blocks,
                 const uint8_t rate, struct dmrDataPacket *pkt,
                 const std::set<int> &lost = {}, const int damaged = -1)
{
    struct dmrDataBlock block = {};
    bool done = false;

    block.type = DMR_DATA_HEADER;
    memcpy(block.data, bursts, DMR_DATA_BLOCK_BYTES);
    done = dmrData_rxBlock(rx, &block, pkt);

    const uint8_t *pos = bursts + DMR_DATA_BLOCK_BYTES;
    for (int i = 0; i < blocks; i++) {
        block.type = rate;
        memcpy(block.data, pos, dmr_blockBytes(rate));
        pos += dmr_blockBytes(rate);
        if (i == damaged)
            block.data[5] ^= 0x10;
        if (lost.count(i) == 0)
            done = dmrData_rxBlock(rx, &block, pkt) || done;
    }

    // Nothing more comes
    return dmrData_rxTimeout(rx, pkt) || done;
}

static bool samePacket(const struct dmrDataPacket &a,
                       const struct dmrDataPacket &b)
{
    return (a.src == b.src) && (a.dst == b.dst) && (a.sap == b.sap)
        && (a.group == b.group) && (a.format == b.format) && (a.rate == b.rate)
        && (a.len == b.len) && (memcmp(a.data, b.data, a.len) == 0);
}

TEST_CASE("DMR CRC-9 matches captured traffic", "[dmr][crc]")
{
    for (const auto &vector : CRC9_VECTORS) {
        std::vector<uint8_t> data = fromHex(vector.data);
        uint16_t crc = crc_dmr9(data.data(), data.size(), vector.serial);
        REQUIRE((crc ^ CRC9_MASK_RATE34) == vector.crc);
    }
}

TEST_CASE("DMR confirmed blocks are laid out as captured ones", "[dmr]")
{
    // The block a radio sent alone in its packet: 12 octets and the CRC-32
    std::vector<uint8_t> user = fromHex(CRC9_VECTORS[4].data);
    struct dmrDataPacket pkt = makePacket(12, DMR_DATA_RATE34,
                                          DMR_DATA_CONFIRMED);
    uint8_t bursts[DMR_DATA_TX_BYTES];
    memcpy(pkt.data, user.data(), pkt.len);

    REQUIRE(dmrData_encode(&pkt, bursts) == 1);
    const uint8_t *block = bursts + DMR_DATA_BLOCK_BYTES;
    REQUIRE(block[0] == ((0 << 1) | (447 >> 8)));
    REQUIRE(block[1] == (447 & 0xFF));
    REQUIRE(memcmp(block + 2, user.data(), user.size()) == 0);
}

TEST_CASE("DMR confirmed data header and response match captured ones", "[dmr]")
{
    // Of a confirmed packet of 4 blocks and its acknowledgment
    std::vector<uint8_t> header = fromHex("434e2337fe2337fc84781bd1");
    std::vector<uint8_t> ack = fromHex("01402337fc2337fe000ff83a");
    uint8_t bursts[DMR_DATA_TX_BYTES];

    struct dmrDataPacket pkt = makePacket(46, DMR_DATA_RATE34,
                                          DMR_DATA_CONFIRMED);
    pkt.src = 0x2337FC;
    pkt.dst = 0x2337FE;
    pkt.seq = 7;
    REQUIRE(dmrData_encode(&pkt, bursts) == 4);
    REQUIRE(memcmp(bursts, header.data(), header.size()) == 0);

    struct dmrDataResponse rsp = {};
    rsp.src = 0x2337FE;
    rsp.dst = 0x2337FC;
    rsp.sap = DMR_SAP_IP;
    rsp.kind = DMR_RESPONSE_ACK;
    rsp.status = 7;
    REQUIRE(dmrData_encodeResponse(&rsp, bursts) == 0);
    REQUIRE(memcmp(bursts, ack.data(), ack.size()) == 0);
}

TEST_CASE("DMR packets of every length, rate and format come back", "[dmr]")
{
    static uint8_t bursts[DMR_DATA_TX_BYTES + 1];
    static struct dmrDataPacket out;
    static struct dmrDataRx rx;

    for (uint8_t rate : RATES) {
        for (uint8_t format : { DMR_DATA_UNCONFIRMED, DMR_DATA_CONFIRMED }) {
            for (size_t len = 1; len <= DMR_DATA_MTU; len++) {
                struct dmrDataPacket pkt = makePacket(len, rate, format);
                bursts[DMR_DATA_TX_BYTES] = 0xA5;
                memset(&rx, 0x00, sizeof(rx));

                int blocks = dmrData_encode(&pkt, bursts);
                REQUIRE(blocks > 0);
                dmrData_terminator(&pkt, bursts + DMR_DATA_BLOCK_BYTES
                                             + (blocks * dmr_blockBytes(rate)));
                REQUIRE(bursts[DMR_DATA_TX_BYTES] == 0xA5);
                REQUIRE(feed(&rx, bursts, blocks, rate, &out));
                REQUIRE(samePacket(pkt, out));
            }
        }
    }
}

TEST_CASE("DMR packets that cannot be sent are refused", "[dmr]")
{
    uint8_t bursts[DMR_DATA_TX_BYTES];
    struct dmrDataPacket pkt = makePacket(20, DMR_DATA_RATE34,
                                          DMR_DATA_CONFIRMED);

    pkt.group = true;
    REQUIRE(dmrData_encode(&pkt, bursts) == -EINVAL);
    pkt.group = false;
    REQUIRE(dmrData_encodeRetry(&pkt, UINT64_MAX, bursts) == -EINVAL);
    pkt.rate = DMR_DATA_HEADER;
    REQUIRE(dmrData_encode(&pkt, bursts) == -EINVAL);
}

TEST_CASE("DMR receiver asks for the missing blocks only", "[dmr]")
{
    static uint8_t bursts[DMR_DATA_TX_BYTES];
    static struct dmrDataPacket out;
    static struct dmrDataRx rx;
    struct dmrDataResponse rsp;

    for (uint8_t rate : RATES) {
        struct dmrDataPacket pkt = makePacket(200, rate, DMR_DATA_CONFIRMED);
        memset(&rx, 0x00, sizeof(rx));

        // One lost, one damaged, and the last one lost
        int blocks = dmrData_encode(&pkt, bursts);
        REQUIRE(feed(&rx, bursts, blocks, rate, &out, { 1, blocks - 1 }, 3)
                == false);
        REQUIRE(dmrData_takeAnswer(&rx, &rsp));
        REQUIRE(rsp.kind == DMR_RESPONSE_SELECTIVE);
        REQUIRE(rsp.status == pkt.seq);
        REQUIRE(rsp.src == DST_ID);
        REQUIRE(rsp.dst == SRC_ID);
        uint64_t missing = (1ULL << 1) | (1ULL << 3) | (1ULL << (blocks - 1));
        REQUIRE(rsp.received == ~missing);

        // Those three, the packet is complete
        REQUIRE(dmrData_encodeRetry(&pkt, rsp.received, bursts) == 3);
        REQUIRE(feed(&rx, bursts, 3, rate, &out));
        REQUIRE(samePacket(pkt, out));
        REQUIRE(rx.repeat == 0);
        REQUIRE(dmrData_takeAnswer(&rx, &rsp));
        REQUIRE(rsp.kind == DMR_RESPONSE_ACK);
        REQUIRE(dmrData_takeAnswer(&rx, &rsp) == false);

        // Our answer was lost: the whole packet again
        blocks = dmrData_encodeRetry(&pkt, 0, bursts);
        REQUIRE(feed(&rx, bursts, blocks, rate, &out));
        REQUIRE(rx.repeat == 1);
        REQUIRE(dmrData_takeAnswer(&rx, &rsp));
        REQUIRE(rsp.kind == DMR_RESPONSE_ACK);
    }
}

TEST_CASE("DMR blocks held survive noise, not another packet", "[dmr]")
{
    static uint8_t bursts[DMR_DATA_TX_BYTES];
    static struct dmrDataPacket out;
    static struct dmrDataRx rx;
    struct dmrDataResponse rsp;
    struct dmrDataPacket pkt = makePacket(100, DMR_DATA_RATE34,
                                          DMR_DATA_CONFIRMED);
    memset(&rx, 0x00, sizeof(rx));

    int blocks = dmrData_encode(&pkt, bursts);
    REQUIRE(feed(&rx, bursts, blocks, pkt.rate, &out, { 2 }) == false);
    REQUIRE(dmrData_takeAnswer(&rx, &rsp));
    int left = dmrData_encodeRetry(&pkt, rsp.received, bursts);
    REQUIRE(left == 1);

    SECTION("a header of noise")
    {
        struct dmrDataBlock noise = {};
        noise.type = DMR_DATA_HEADER;
        noise.data[0] = 0x43;
        REQUIRE(dmrData_rxBlock(&rx, &noise, &out) == false);
        REQUIRE(feed(&rx, bursts, left, pkt.rate, &out));
        REQUIRE(samePacket(pkt, out));
    }

    SECTION("a retry whose block is noise of another rate")
    {
        REQUIRE(feed(&rx, bursts, left, DMR_DATA_RATE12, &out) == false);
        REQUIRE(dmrData_takeAnswer(&rx, &rsp));
        REQUIRE(rsp.kind == DMR_RESPONSE_SELECTIVE);
        REQUIRE(feed(&rx, bursts, left, pkt.rate, &out));
        REQUIRE(samePacket(pkt, out));
    }

    SECTION("a packet of another radio")
    {
        static uint8_t others[DMR_DATA_TX_BYTES];
        struct dmrDataPacket other = makePacket(30, DMR_DATA_RATE12,
                                                DMR_DATA_UNCONFIRMED);
        other.src = 1234;
        int count = dmrData_encode(&other, others);
        REQUIRE(feed(&rx, others, count, other.rate, &out));
        REQUIRE(samePacket(other, out));

        // One block cannot make the packet: all of it is asked for
        REQUIRE(feed(&rx, bursts, left, pkt.rate, &out) == false);
        REQUIRE(dmrData_takeAnswer(&rx, &rsp));
        REQUIRE(rsp.kind != DMR_RESPONSE_ACK);
    }
}

TEST_CASE("DMR responses are received", "[dmr]")
{
    uint8_t bursts[DMR_DATA_TX_BYTES];
    struct dmrDataPacket out;
    struct dmrDataRx rx = {};
    struct dmrDataResponse got;
    struct dmrDataResponse rsp = {};
    rsp.src = DST_ID;
    rsp.dst = SRC_ID;
    rsp.sap = DMR_SAP_IP;
    rsp.status = 3;

    rsp.kind = DMR_RESPONSE_NACK_CRC;
    REQUIRE(dmrData_encodeResponse(&rsp, bursts) == 0);
    REQUIRE(feed(&rx, bursts, 0, DMR_DATA_RATE12, &out) == false);
    REQUIRE(dmrData_takeResponse(&rx, &got));
    REQUIRE(got.kind == DMR_RESPONSE_NACK_CRC);
    REQUIRE(got.status == 3);
    REQUIRE(got.src == DST_ID);
    REQUIRE(dmrData_takeResponse(&rx, &got) == false);

    rsp.kind = DMR_RESPONSE_SELECTIVE;
    rsp.received = 0xFFFFFF0000000105ULL;
    REQUIRE(dmrData_encodeResponse(&rsp, bursts) == 1);
    REQUIRE(feed(&rx, bursts, 1, DMR_DATA_RATE12, &out) == false);
    REQUIRE(dmrData_takeResponse(&rx, &got));
    REQUIRE(got.kind == DMR_RESPONSE_SELECTIVE);
    REQUIRE(got.received == rsp.received);

    // Damaged flags are no response
    REQUIRE(feed(&rx, bursts, 1, DMR_DATA_RATE12, &out, {}, 0) == false);
    REQUIRE(dmrData_takeResponse(&rx, &got) == false);
}

/**
 * Two radios on a channel that loses bursts.
 */
struct Channel {
    struct dmrArq arq = {};
    struct dmrDataRx rx = {};   ///< Of the radio addressed.
    struct dmrDataRx back = {}; ///< Of the sender.
    struct dmrDataPacket out = {};
    uint8_t bursts[DMR_DATA_TX_BYTES];
    long long now = 1000;
    int delivered = 0;
    int transmissions = 0;
    int blocksSent = 0;
    uint32_t random = 1;
    unsigned lossPercent = 0;

    bool lose()
    {
        random = (random * 1103515245) + 12345;
        return ((random >> 16) % 100) < lossPercent;
    }

    std::set<int> losses(const int blocks)
    {
        std::set<int> lost;
        for (int i = 0; i < blocks; i++) {
            if (lose())
                lost.insert(i);
        }
        return lost;
    }

    /// One transmission, and its answer.
    void step()
    {
        struct dmrDataResponse rsp;
        int blocks = dmrArq_build(&arq, bursts);
        if (blocks <= 0) {
            now += 100;
            return;
        }

        transmissions++;
        blocksSent += blocks;
        dmrArq_sent(&arq, now);
        if (lose())
            return; // The data header: nothing is received

        if (feed(&rx, bursts, blocks, arq.pkt.rate, &out, losses(blocks))
            && (rx.repeat == 0))
            delivered++;
        if (dmrData_takeAnswer(&rx, &rsp) == false)
            return;

        blocks = dmrData_encodeResponse(&rsp, bursts);
        if (lose())
            return;
        feed(&back, bursts, blocks, DMR_DATA_RATE12, &out, losses(blocks));
        if (dmrData_takeResponse(&back, &rsp))
            dmrArq_response(&arq, &rsp);
    }

    /// Send a packet to its end.
    int send(const struct dmrDataPacket &pkt)
    {
        int result = 1;
        REQUIRE(dmrArq_start(&arq, &pkt, now) == 0);
        while (dmrArq_poll(&arq, now, &result) == false)
            step();
        return result;
    }
};

TEST_CASE("DMR confirmed packets arrive on a clean channel", "[dmr][arq]")
{
    Channel ch;

    // More packets than sequence numbers, equal ones among them
    for (int i = 0; i < 20; i++) {
        struct dmrDataPacket pkt = makePacket(100, DMR_DATA_RATE34,
                                              DMR_DATA_UNCONFIRMED);
        REQUIRE(ch.send(pkt) == 0);
        REQUIRE(ch.delivered == (i + 1));
    }
    REQUIRE(ch.transmissions == 20);
    REQUIRE(dmrArq_busy(&ch.arq) == false);
}

TEST_CASE("DMR confirmed packets cross a channel that loses bursts",
          "[dmr][arq]")
{
    Channel ch;
    ch.lossPercent = 10;
    int arrived = 0;

    for (int i = 0; i < 200; i++) {
        struct dmrDataPacket pkt = makePacket(300, RATES[i % 3],
                                              DMR_DATA_UNCONFIRMED);
        pkt.data[0] = i;
        const int before = ch.delivered;
        const int result = ch.send(pkt);

        // Never twice, and never reported without being there
        REQUIRE((ch.delivered - before) <= 1);
        if (result == 0) {
            REQUIRE(ch.delivered == (before + 1));
            arrived++;
        }
    }

    // Unconfirmed, 19 blocks at 10 % loss would arrive 12 times in 100
    REQUIRE(arrived > 180);
}

TEST_CASE("DMR sender gives up without an answer", "[dmr][arq]")
{
    Channel ch;
    ch.lossPercent = 100;
    const long long start = ch.now;
    struct dmrDataPacket pkt = makePacket(50, DMR_DATA_RATE34,
                                          DMR_DATA_UNCONFIRMED);

    REQUIRE(ch.send(pkt) == -ETIMEDOUT);
    REQUIRE(ch.transmissions == DMR_ARQ_TRIES);
    REQUIRE((ch.now - start) >= (DMR_ARQ_TRIES * DMR_ARQ_ANSWER_MS));
}

TEST_CASE("DMR sender follows the answers", "[dmr][arq]")
{
    static struct dmrArq arq;
    static uint8_t bursts[DMR_DATA_TX_BYTES];
    struct dmrDataPacket pkt = makePacket(100, DMR_DATA_RATE34,
                                          DMR_DATA_UNCONFIRMED);
    struct dmrDataResponse rsp = {};
    int result = 1;

    dmrArq_reset(&arq);
    REQUIRE(dmrArq_start(&arq, &pkt, 0) == 0);
    REQUIRE(dmrArq_start(&arq, &pkt, 0) == -EBUSY);
    int blocks = dmrArq_build(&arq, bursts);
    REQUIRE(blocks == 7);
    REQUIRE((bursts[8] & 0x80) != 0);

    // The terminator follows the blocks
    const uint8_t *lc = bursts + DMR_DATA_BLOCK_BYTES + (blocks * 18);
    REQUIRE(lc[0] == 0x30);
    REQUIRE(lc[8] == (0x40 | arq.pkt.seq));

    rsp.src = DST_ID;
    rsp.dst = SRC_ID;
    rsp.sap = DMR_SAP_IP;
    rsp.status = arq.pkt.seq;

    SECTION("refused")
    {
        dmrArq_sent(&arq, 0);
        rsp.kind = DMR_RESPONSE_NACK_REFUSED;
        dmrArq_response(&arq, &rsp);
        REQUIRE(dmrArq_poll(&arq, 0, &result));
        REQUIRE(result == -EACCES);
        REQUIRE(dmrArq_poll(&arq, 0, &result) == false);
    }

    SECTION("damaged: all of it again, not as a first try")
    {
        dmrArq_sent(&arq, 0);
        rsp.kind = DMR_RESPONSE_NACK_CRC;
        dmrArq_response(&arq, &rsp);
        REQUIRE(dmrArq_build(&arq, bursts) == blocks);
        REQUIRE((bursts[8] & 0x80) == 0);
    }

    SECTION("out of sequence: a first try under the expected number")
    {
        dmrArq_sent(&arq, 0);
        rsp.kind = DMR_RESPONSE_NACK_SEQUENCE;
        rsp.status = (arq.pkt.seq + 3) % DMR_DATA_SEQ_MODULO;
        dmrArq_response(&arq, &rsp);
        REQUIRE(dmrArq_build(&arq, bursts) == blocks);
        REQUIRE((bursts[8] & 0x80) != 0);
        REQUIRE((bursts[9] >> 4) == rsp.status);
    }

    SECTION("others' answers are ignored")
    {
        dmrArq_sent(&arq, 0);
        rsp.kind = DMR_RESPONSE_ACK;
        rsp.src = 1234;
        dmrArq_response(&arq, &rsp);
        REQUIRE(dmrArq_poll(&arq, 0, &result) == false);
        rsp.src = DST_ID;
        rsp.status = (arq.pkt.seq + 1) % DMR_DATA_SEQ_MODULO;
        dmrArq_response(&arq, &rsp);
        REQUIRE(dmrArq_poll(&arq, 0, &result) == false);
    }

    SECTION("an acknowledgment before the end of the transmission counts")
    {
        rsp.kind = DMR_RESPONSE_ACK;
        dmrArq_response(&arq, &rsp);
        REQUIRE(dmrArq_poll(&arq, 0, &result));
        REQUIRE(result == 0);
    }

    SECTION("given up")
    {
        dmrArq_abort(&arq, -ECANCELED);
        REQUIRE(dmrArq_poll(&arq, 0, &result));
        REQUIRE(result == -ECANCELED);
    }

    SECTION("a talkgroup cannot answer")
    {
        dmrArq_reset(&arq);
        pkt.group = true;
        REQUIRE(dmrArq_start(&arq, &pkt, 0) == -EINVAL);
    }
}
