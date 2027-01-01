/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Confirmed data through the DMR operating mode, with a link layer that
 * hands its bursts to the test, and another radio made of dmr_data alone.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstring>
#include <deque>
#include <array>
#include <vector>

#include "core/auto_tx.h"
#include "core/dmr_net.h"
#include "core/game_link.h"
#include "core/dmr_codec.h"
#include "core/hostlink.h"
#include "core/msg_delivery.h"
#include "core/net_air.h"
#include "core/netbridge.h"
#include "core/recorder.h"
#include "core/state.h"
#include "core/trace.h"
#include "core/xfer.h"
#include "interfaces/dmr.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "protocols/data/dmr_arq.h"
#include "protocols/data/dmr_signal.h"
#include "protocols/data/dmr_sms.h"
#include "protocols/data/dmr_udp.h"
#include "protocols/data/sms_history.h"
#include "rtx/OpMode_DMR.hpp"

static constexpr uint32_t OWN_ID = 2308092;
static constexpr uint32_t PEER_ID = 2308094;
static constexpr long long BURST_MS = 60;
static constexpr long long UPDATE_MS = 5;

struct Transmission {
    std::vector<uint8_t> bytes;
    std::vector<uint8_t> preamble; ///< CSBKs before them.
    uint8_t blocks;
    uint8_t rate;
    bool terminator;
    long long start;
    bool keyed; ///< The PA was armed for it.
};

state_t state;
extern "C" const struct vocoder_ops ambe_ops = {};

static long long tick;
static long long txEnd;
static bool repeaterSilent;
static std::deque<struct dmrDataBlock> rxBlocks;
static std::vector<Transmission> sent;
static bool hostPending;
static struct dmrDataPacket hostPacket;
static std::vector<int> hostResults;
static std::vector<struct dmrDataPacket> hostReceived;
static bool netPending;
static struct dmrDataPacket netPacket;
static std::vector<int> netResults;
static size_t netReceived;
static bool ptt;
static rssi_t rssi = -127;
static bool voiceTx;
static struct dmrCallInfo callInfo;
static struct dmrConfig linkConfig; ///< What the link layer was given last.
static struct dmrConfig txConfig;   ///< What it had when a call began.
static int callsStarted;

// Link layer
int dmr_enable()
{
    return 0;
}
void dmr_disable()
{
}
void dmr_configure(const struct dmrConfig *config)
{
    linkConfig = *config;
}
void dmr_startTx()
{
    txConfig = linkConfig;
    callsStarted++;
    voiceTx = true;
}
void dmr_stopTx()
{
    voiceTx = false;
    txEnd = tick;
}
bool dmr_txActive()
{
    return voiceTx || (tick < txEnd);
}
bool dmr_txFailed()
{
    return repeaterSilent;
}
enum dmrRadioState dmr_radioState()
{
    return dmr_txActive() ? DMR_RADIO_TX : DMR_RADIO_RX;
}
void dmr_armPa(const bool armed)
{
    if (armed && (sent.empty() == false))
        sent.back().keyed = true;
}
int dmr_popRxFrame(uint8_t *)
{
    return -EAGAIN;
}
int dmr_pushTxFrame(const uint8_t *)
{
    return -EAGAIN;
}
int dmr_sendData(const struct dmrDataBursts *bursts)
{
    if (dmr_txActive())
        return -EBUSY;

    size_t count = bursts->preambles + 1 + bursts->blocks
                 + (bursts->terminator ? 1 : 0);
    size_t len = DMR_DATA_BLOCK_BYTES
               + (bursts->blocks * dmr_blockBytes(bursts->rate))
               + (bursts->terminator ? DMR_DATA_BLOCK_BYTES : 0);
    Transmission tx;
    tx.bytes.assign(bursts->bytes, bursts->bytes + len);
    tx.preamble.assign(bursts->preamble,
                       bursts->preamble
                           + (bursts->preambles * DMR_DATA_BLOCK_BYTES));
    tx.blocks = bursts->blocks;
    tx.rate = bursts->rate;
    tx.terminator = bursts->terminator;
    tx.start = tick;
    tx.keyed = false;
    sent.push_back(tx);
    txEnd = tick + (count * BURST_MS);
    return 0;
}
int dmr_popRxData(struct dmrDataBlock *block)
{
    if (rxBlocks.empty())
        return -EAGAIN;
    *block = rxBlocks.front();
    rxBlocks.pop_front();
    return 0;
}
static int wakes;
int dmr_wake()
{
    wakes++;
    return 0;
}
static std::vector<struct dmrSignal> signals; ///< Single CSBKs sent.
int dmr_sendCsbk(const uint8_t *csbk)
{
    struct dmrSignal sig;
    if (dmrSignal_decode(csbk, &sig))
        signals.push_back(sig);
    return 0;
}
using EmbeddedLc = std::array<uint8_t, DMR_LC_ALIAS_BYTES>;
static std::vector<EmbeddedLc> txExtras;
static std::vector<EmbeddedLc> rxExtras;
void dmr_setTxExtras(const uint8_t (*lc)[DMR_LC_ALIAS_BYTES],
                     const size_t count, const bool)
{
    txExtras.resize(count);
    memcpy(txExtras.data(), lc, count * DMR_LC_ALIAS_BYTES);
}
int dmr_popRxAlias(uint8_t *lc)
{
    if (rxExtras.empty())
        return -EAGAIN;

    memcpy(lc, rxExtras.back().data(), DMR_LC_ALIAS_BYTES);
    rxExtras.pop_back();
    return 0;
}
void dmr_getCallInfo(struct dmrCallInfo *info)
{
    *info = callInfo;
}

// Vocoder, recorder and audio: no voice here
int dmrCodec_init(const struct vocoder_ops *)
{
    return 0;
}
void dmrCodec_terminate()
{
}
int dmrCodec_startEncode(const pathId)
{
    return -EIO;
}
int dmrCodec_startDecode(const pathId)
{
    return -EIO;
}
void dmrCodec_stop(void)
{
}
bool dmrCodec_running()
{
    return false;
}
int dmrCodec_popFrame(uint8_t *)
{
    return -EAGAIN;
}
int dmrCodec_pushFrame(const uint8_t *)
{
    return -EAGAIN;
}
size_t dmrCodec_queued()
{
    return 0;
}
void recorder_frame(const struct recCall *, const uint8_t *)
{
}
static bool recordingSent;
bool recorder_sending()
{
    return recordingSent;
}
int recorder_txPeek(uint8_t *, const size_t)
{
    return -EAGAIN;
}
void recorder_txDrop()
{
}
pathId audioPath_request(enum AudioSource, enum AudioSink, enum AudioPriority)
{
    return 1;
}
void audioPath_release(pathId)
{
}
enum PathStatus audioPath_getStatus(const pathId)
{
    return PATH_CLOSED;
}

// Radio and platform
void radio_enableRx()
{
}
void radio_enableTx()
{
}
void radio_disableRtx()
{
}
rssi_t rtx_getRssi()
{
    return rssi;
}
rssi_t rtx_squelchDbm(const rtxStatus_t *status)
{
    return rssi_sqlFromLevel(status->sqlLevel);
}
static bool quiet = true;
bool rtx_channelQuiet()
{
    return quiet;
}
void rtx_ledOn(const led_t)
{
}
void rtx_ledOff(const led_t)
{
}
bool platform_getPttStatus()
{
    return ptt;
}
void sleepFor(unsigned int, unsigned int)
{
}
long long getTick()
{
    return tick;
}

// Host link, transfers and messages
bool hostlink_ptt()
{
    return false;
}
bool hostlink_spyEnabled()
{
    return false;
}
void hostlink_spy(const struct hostlinkSpy *)
{
}
bool hostlink_takeDmrTx(struct dmrDataPacket *pkt, bool *raw)
{
    if (hostPending == false)
        return false;
    *pkt = hostPacket;
    *raw = false;
    hostPending = false;
    return true;
}
void hostlink_dmrTxDone(const int result)
{
    hostResults.push_back(result);
}
void hostlink_dmrRx(const struct dmrDataPacket *pkt)
{
    hostReceived.push_back(*pkt);
}
bool netbridge_takeTx(struct dmrDataPacket *pkt)
{
    if (netPending == false)
        return false;
    *pkt = netPacket;
    netPending = false;
    return true;
}
void netbridge_txDone(const int result)
{
    netResults.push_back(result);
}
void netbridge_rx(const struct dmrDataPacket *, const uint32_t ownId)
{
    REQUIRE(ownId == OWN_ID);
    netReceived++;
}
static int autoLeft; ///< Automatic transmissions the limit still allows.
bool autoTx_take(const uint32_t)
{
    return autoLeft-- > 0;
}
bool autoTx_takeAnswer(const uint32_t now)
{
    return autoTx_take(now);
}
void xfer_rxPacket(const struct dmrDataPacket *, const uint32_t)
{
}
bool xfer_takeTx(struct dmrDataPacket *)
{
    return false;
}
static int gameReceived;
static bool gamePending;
void gameLink_rxDmr(const struct dmrDataPacket *, const uint32_t)
{
    gameReceived++;
}
bool gameLink_takeDmr(struct dmrDataPacket *pkt, const uint32_t ownId,
                      const uint32_t contact, const bool isPrivate)
{
    if (!gamePending || isPrivate)
        return false;
    gamePending = false;
    dmrUdp_wrapGroup(pkt, 20, ownId, contact, 50710, 1);
    return true;
}
static int toolsReceived;
static bool pingPending;
static bool answerPending; ///< Of the services by radio (core/net_air.h).
void dmrNet_rx(const struct dmrDataPacket *, const uint32_t, const uint32_t)
{
    toolsReceived++;
}
static int servicesReceived;
static bool forServices;  ///< The services take what comes.
static uint32_t secondId; ///< Their own ID.
bool netAir_rx(const struct dmrDataPacket *, const uint32_t)
{
    servicesReceived++;
    return forServices;
}
bool netAir_isSecond(const uint32_t id)
{
    return (secondId != 0) && (id == secondId);
}
bool dmrNet_takeTx(struct dmrDataPacket *pkt, const uint32_t ownId,
                   const uint32_t)
{
    if (!pingPending && !answerPending)
        return false;
    pkt->reply = answerPending;
    pingPending = false;
    answerPending = false;
    dmrUdp_wrap(pkt, 20, ownId, 2308093, 7, 1);
    return true;
}
void trace_event(const char *, ...)
{
}

void xfer_txFailed(const int)
{
}
uint8_t sms_history_dmrTransport(const uint8_t)
{
    return SMS_TRANSPORT_DMR;
}

/**
 * The radio under test, on a simplex channel, and what it hears.
 */
struct Radio {
    OpMode_DMR mode;
    rtxStatus_t status = {};

    Radio()
    {
        tick = 100000;
        txEnd = 0;
        repeaterSilent = false;
        autoLeft = 1000;
        rxBlocks.clear();
        sent.clear();
        signals.clear();
        hostPending = false;
        hostResults.clear();
        hostReceived.clear();
        netPending = false;
        netResults.clear();
        netReceived = 0;
        ptt = false;
        voiceTx = false;
        callInfo = {};
        callsStarted = 0;
        status.opStatus = OFF;
        status.rxFrequency = 433500000;
        status.txFrequency = 433500000;
        status.dmrOwnId = OWN_ID;
        mode.enable();
    }

    void run(const long long ms)
    {
        for (long long end = tick + ms; tick < end; tick += UPDATE_MS)
            mode.update(&status, false);
    }

    /// Hear a transmission of the other radio, without some of its blocks.
    void hear(const uint8_t *bursts, const int blocks, const uint8_t rate,
              const uint64_t lost = 0)
    {
        struct dmrDataBlock block = {};
        const uint8_t *pos = bursts + DMR_DATA_BLOCK_BYTES;

        block.type = DMR_DATA_HEADER;
        memcpy(block.data, bursts, DMR_DATA_BLOCK_BYTES);
        rxBlocks.push_back(block);
        run(BURST_MS);

        for (int i = 0; i < blocks; i++) {
            block.type = rate;
            memcpy(block.data, pos, dmr_blockBytes(rate));
            pos += dmr_blockBytes(rate);
            if (((lost >> i) & 0x01) == 0)
                rxBlocks.push_back(block);
            run(BURST_MS);
        }
    }

    void hearSignal(const enum dmrSignalKind kind)
    {
        const struct dmrSignal sig = { PEER_ID, OWN_ID, kind, 0x10, false };
        struct dmrDataBlock block = {};

        block.type = DMR_DATA_CSBK;
        block.crcOk = true;
        REQUIRE(dmrSignal_encode(&sig, block.data) == 0);
        rxBlocks.push_back(block);
        run(BURST_MS);
    }

    void hearResponse(const uint8_t kind, const uint8_t status,
                      const uint64_t received = 0)
    {
        uint8_t bursts[DMR_DATA_TX_BYTES];
        struct dmrDataResponse rsp = {};
        rsp.src = PEER_ID;
        rsp.dst = OWN_ID;
        rsp.sap = DMR_SAP_IP;
        rsp.kind = kind;
        rsp.status = status;
        rsp.received = received;
        int blocks = dmrData_encodeResponse(&rsp, bursts);
        hear(bursts, blocks, DMR_DATA_RATE12);
    }
};

static struct dmrDataPacket packet(const uint32_t src, const uint32_t dst,
                                   const uint8_t format, const size_t len)
{
    struct dmrDataPacket pkt = {};
    pkt.src = src;
    pkt.dst = dst;
    pkt.sap = DMR_SAP_IP;
    pkt.format = format;
    pkt.rate = DMR_DATA_RATE34;
    pkt.seq = 2;
    pkt.len = len;
    for (size_t i = 0; i < len; i++)
        pkt.data[i] = i + 1;
    return pkt;
}

/// Read a transmission of the radio as the other radio does.
static bool peerReceives(const Transmission &tx, struct dmrDataRx *rx,
                         struct dmrDataPacket *pkt)
{
    struct dmrDataBlock block = {};
    const uint8_t *pos = tx.bytes.data();
    bool done = false;

    block.type = DMR_DATA_HEADER;
    memcpy(block.data, pos, DMR_DATA_BLOCK_BYTES);
    dmrData_rxBlock(rx, &block, pkt);
    pos += DMR_DATA_BLOCK_BYTES;

    for (int i = 0; i < tx.blocks; i++) {
        block.type = tx.rate;
        memcpy(block.data, pos, dmr_blockBytes(tx.rate));
        pos += dmr_blockBytes(tx.rate);
        done = dmrData_rxBlock(rx, &block, pkt);
    }

    return done;
}

TEST_CASE("DMR mode sends a confirmed packet until it is answered",
          "[dmr][opmode]")
{
    Radio radio;
    struct dmrDataRx rx = {};
    struct dmrDataPacket got;

    hostPacket = packet(0, PEER_ID, DMR_DATA_CONFIRMED, 100);
    hostPending = true;
    radio.run(1000);

    REQUIRE(sent.size() == 1);
    REQUIRE(sent[0].blocks == 7);
    REQUIRE(sent[0].rate == DMR_DATA_RATE34);
    REQUIRE(sent[0].terminator);
    REQUIRE(peerReceives(sent[0], &rx, &got));
    REQUIRE(got.src == OWN_ID);
    REQUIRE(got.format == DMR_DATA_CONFIRMED);
    REQUIRE(got.len == 100);
    REQUIRE(memcmp(got.data, hostPacket.data, 100) == 0);
    REQUIRE(hostResults.empty());

    SECTION("received")
    {
        radio.hearResponse(DMR_RESPONSE_ACK, got.seq);
        REQUIRE(hostResults == std::vector<int>{ 0 });
        radio.run(20000);
        REQUIRE(sent.size() == 1);
    }

    SECTION("in part: the missing blocks, then received")
    {
        radio.hearResponse(DMR_RESPONSE_SELECTIVE, got.seq, ~0x12ULL);
        radio.run(1000);
        REQUIRE(sent.size() == 2);
        REQUIRE(sent[1].blocks == 2);
        REQUIRE(hostResults.empty());
        radio.hearResponse(DMR_RESPONSE_ACK, got.seq);
        REQUIRE(hostResults == std::vector<int>{ 0 });
    }

    SECTION("never answered")
    {
        radio.run(30000);
        REQUIRE(sent.size() == DMR_ARQ_TRIES);
        REQUIRE(hostResults == std::vector<int>{ -ETIMEDOUT });
    }

    SECTION("the mode is left before the answer")
    {
        radio.mode.disable();
        REQUIRE(hostResults == std::vector<int>{ -ECANCELED });
    }

    SECTION("the next packet waits for the answer")
    {
        hostPending = true;
        radio.run(1000);
        REQUIRE(hostPending);
        radio.hearResponse(DMR_RESPONSE_ACK, got.seq);
        radio.run(1000);
        REQUIRE(hostPending == false);
        REQUIRE(sent.size() == 2);
    }
}

TEST_CASE("DMR mode sends confirmed data only where it may", "[dmr][opmode]")
{
    Radio radio;
    hostPacket = packet(0, PEER_ID, DMR_DATA_CONFIRMED, 30);
    hostPending = true;

    SECTION("TX inhibited")
    {
        radio.status.txDisable = 1;
        radio.run(1000);
        REQUIRE(sent.empty());
        REQUIRE(hostResults == std::vector<int>{ -EPERM });
    }

    SECTION("TX inhibited between two tries")
    {
        radio.run(1000);
        radio.status.txDisable = 1;
        radio.run(20000);
        REQUIRE(sent.size() == 1);
        REQUIRE(hostResults == std::vector<int>{ -EPERM });
    }

    SECTION("through a repeater, without a terminator")
    {
        radio.status.txFrequency = 431000000;
        radio.run(1000);
        REQUIRE(sent.size() == 1);
        REQUIRE(sent[0].terminator == false);
    }

    SECTION("the repeater does not answer")
    {
        repeaterSilent = true;
        radio.run(10000);
        REQUIRE(sent.size() == 1);
        REQUIRE(hostResults == std::vector<int>{ -ETIMEDOUT });
    }
}

TEST_CASE("DMR mode still sends unconfirmed packets", "[dmr][opmode]")
{
    Radio radio;
    struct dmrDataRx rx = {};
    struct dmrDataPacket got;

    hostPacket = packet(0, 91, DMR_DATA_UNCONFIRMED, 60);
    hostPacket.group = true;
    hostPacket.rate = DMR_DATA_RATE12;
    hostPending = true;
    radio.run(1000);

    REQUIRE(sent.size() == 1);
    REQUIRE(sent[0].terminator == false);
    REQUIRE(hostResults == std::vector<int>{ 0 });
    REQUIRE(peerReceives(sent[0], &rx, &got));
    REQUIRE(got.group);
    REQUIRE(got.len == 60);
}

/// The next text the peer reads from what the radio sent.
static struct dmrSmsMessage peerReads(const Transmission &tx)
{
    static struct dmrDataRx rx;
    struct dmrDataPacket pkt;
    struct dmrSmsMessage msg = {};

    rx = {};
    REQUIRE(peerReceives(tx, &rx, &pkt));
    REQUIRE(dmrSms_decode(&pkt, &msg));
    return msg;
}

TEST_CASE("DMR mode follows a text until it is acknowledged", "[dmr][opmode]")
{
    Radio radio;
    static uint8_t bursts[DMR_DATA_TX_BYTES];
    quiet = true;
    state.dmrSmsDestination = PEER_ID;
    state.dmrSmsFormat = DMR_SMS_TMS;
    strcpy(state.dmrSmsText, "hello");
    state.settings.msgRepeat = MSG_REPEAT_2;
    radio.status.smsTxTag = 5;
    radio.status.smsTxRequest = SMS_TX_REQUEST_DMR;
    radio.run(2000);
    REQUIRE(sent.size() == 1);
    const struct dmrSmsMessage first = peerReads(sent[0]);
    REQUIRE(first.ackRequested);

    struct dmrSmsMessage ack = {};
    struct dmrDataPacket pkt = {};
    ack.src = PEER_ID;
    ack.dst = OWN_ID;
    ack.seq = first.seq;
    ack.ack = true;

    SECTION("acknowledged")
    {
        REQUIRE(dmrSms_encode(&ack, &pkt) == 0);
        const int blocks = dmrData_encode(&pkt, bursts);
        radio.hear(bursts, blocks, pkt.rate);
        radio.run(60000);
        REQUIRE(sent.size() == 1);
        REQUIRE(radio.status.smsDeliveryTag == 5);
        REQUIRE(radio.status.smsDelivery == SMS_DELIVERY_CONFIRMED);
        REQUIRE(radio.status.smsRxGeneration == 0);
    }

    SECTION("the acknowledgement of another message or radio")
    {
        ack.seq++;
        REQUIRE(dmrSms_encode(&ack, &pkt) == 0);
        int blocks = dmrData_encode(&pkt, bursts);
        radio.hear(bursts, blocks, pkt.rate);
        ack.seq--;
        ack.src = 1234;
        REQUIRE(dmrSms_encode(&ack, &pkt) == 0);
        blocks = dmrData_encode(&pkt, bursts);
        radio.hear(bursts, blocks, pkt.rate);
        REQUIRE(radio.status.smsDeliveryTag == 0);
    }

    SECTION("never: the same message again, then given up")
    {
        radio.run(120000);
        REQUIRE(sent.size() == 3);
        REQUIRE(peerReads(sent[2]).seq == first.seq);
        REQUIRE(sent[2].keyed);
        REQUIRE(radio.status.smsDelivery == SMS_DELIVERY_NO_ANSWER);
        REQUIRE(radio.status.smsTxGeneration == 1);
    }

    SECTION("not again on a busy channel, with TX off or in standby")
    {
        const int why = GENERATE(0, 1, 2);
        quiet = (why != 0);
        radio.status.txDisable = (why == 1);
        radio.status.txRepliesOnly = (why == 2);
        radio.run(300000);
        REQUIRE(sent.size() == 1);
        REQUIRE(radio.status.smsDelivery == SMS_DELIVERY_NO_ANSWER);
        quiet = true;
    }

    SECTION("a text nobody follows asks for nothing")
    {
        radio.status.smsTxTag = 0;
        radio.status.smsTxRequest = SMS_TX_REQUEST_DMR;
        radio.run(120000);
        REQUIRE(sent.size() == 2);
        REQUIRE(peerReads(sent[1]).ackRequested == false);
    }
}

/// The radio hears a text of the peer that asks for an acknowledgement.
static void hearText(Radio &radio, const char *text, const uint8_t seq,
                     const uint32_t src = PEER_ID)
{
    static uint8_t bursts[DMR_DATA_TX_BYTES];
    struct dmrSmsMessage msg = {};
    struct dmrDataPacket pkt = {};

    msg.src = src;
    msg.dst = OWN_ID;
    msg.format = DMR_SMS_TMS;
    msg.seq = seq;
    msg.ackRequested = true;
    strcpy(msg.text, text);
    REQUIRE(dmrSms_encode(&msg, &pkt) == 0);
    const int blocks = dmrData_encode(&pkt, bursts);
    radio.hear(bursts, blocks, pkt.rate);
    radio.run(2000);
}

TEST_CASE("DMR mode acknowledges a text, and its repeats", "[dmr][opmode]")
{
    Radio radio;

    hearText(radio, "hello", 0);
    REQUIRE(radio.status.smsRxGeneration == 1);
    REQUIRE(sent.size() == 1);
    REQUIRE(peerReads(sent[0]).ack);

    // Our ack was lost
    hearText(radio, "hello", 0);
    REQUIRE(radio.status.smsRxGeneration == 1);
    REQUIRE(sent.size() == 2);

    // The sender was restarted, and counts from the beginning
    hearText(radio, "another", 0);
    REQUIRE(radio.status.smsRxGeneration == 2);
    REQUIRE(strcmp(radio.status.smsRxText, "another") == 0);
    REQUIRE(sent.size() == 3);
}

TEST_CASE("DMR mode acknowledges an encrypted text once it was taken",
          "[dmr][opmode][crypt]")
{
    Radio radio;
    state.settings.msgEncrypt = 1;
    state.smsTaken = 0;

    hearText(radio, "~Eone", 1);
    REQUIRE(radio.status.smsRxGeneration == 1);
    REQUIRE(sent.empty());

    SECTION("taken: one ack, and one for each repeat, not shown again")
    {
        state.smsTaken = 1;
        radio.run(2000);
        REQUIRE(sent.size() == 1);
        const struct dmrSmsMessage ack = peerReads(sent[0]);
        REQUIRE(ack.ack);
        REQUIRE(ack.seq == 1);
        REQUIRE(ack.dst == PEER_ID);
        radio.run(5000);
        REQUIRE(sent.size() == 1);

        hearText(radio, "~Eone", 1);
        REQUIRE(sent.size() == 2);
        REQUIRE(peerReads(sent[1]).seq == 1);
        REQUIRE(radio.status.smsRxGeneration == 1);
    }
    SECTION("an old copy: never one")
    {
        hearText(radio, "~Eone", 1);
        hearText(radio, "~Eone", 1);
        REQUIRE(sent.empty());
        REQUIRE(radio.status.smsRxGeneration == 1);
    }
    SECTION("repeated before it was decrypted")
    {
        hearText(radio, "~Eone", 1);
        REQUIRE(sent.empty());
        state.smsTaken = 1;
        radio.run(2000);
        REQUIRE(sent.size() == 1);
    }
    SECTION("an old copy with the number of the last text")
    {
        state.smsTaken = 1;
        radio.run(2000);
        hearText(radio, "~Eold", 1);
        REQUIRE(radio.status.smsRxGeneration == 2);
        radio.run(5000);
        REQUIRE(sent.size() == 1);
    }
    SECTION("the text of another station in between")
    {
        state.smsTaken = 1;
        radio.run(2000);
        hearText(radio, "hello", 1, 1234);
        REQUIRE(sent.size() == 2);
        // Not known here any more: it is judged again
        hearText(radio, "~Eone", 1);
        REQUIRE(sent.size() == 2);
        REQUIRE(radio.status.smsRxGeneration == 3);
        state.smsTaken = 3;
        radio.run(2000);
        REQUIRE(sent.size() == 3);
        REQUIRE(peerReads(sent[2]).dst == PEER_ID);
    }
    SECTION("with the switch off it is a text as any")
    {
        state.settings.msgEncrypt = 0;
        hearText(radio, "~Etwo", 2);
        REQUIRE(sent.size() == 1);
    }

    state.settings.msgEncrypt = 0;
}

TEST_CASE("DMR mode sends and shows positions in voice calls", "[dmr][opmode]")
{
    Radio radio;
    rxExtras.clear();
    state.gps_data = {};
    state.gps_data.latitude = 50087000;
    state.gps_data.longitude = 14421000;
    state.gps_data.fix_quality = 1;
    state.gps_data.fix_type = FIX_TYPE_3D;
    state.settings.dmrPositionTx = 0;
    radio.run(3000);
    REQUIRE(txExtras.empty());

    state.settings.dmrPositionTx = 1;
    radio.run(100);
    REQUIRE(txExtras.size() == 1);
    REQUIRE(txExtras[0][0] == 0x08);
    const EmbeddedLc before = txExtras[0];

    // The one at the start of the call is at most 2 s old
    state.gps_data.latitude += 1000;
    radio.run(2100);
    REQUIRE(txExtras[0] != before);

    REQUIRE(radio.status.dmrRxPosition == 0);
    rxExtras.push_back(before);
    radio.run(100);
    REQUIRE(radio.status.dmrRxPosition == 1);
    REQUIRE(abs(radio.status.dmrRxLatitude - 50087000) <= 6);

    state.gps_data.fix_quality = 0;
    radio.run(100);
    REQUIRE(txExtras.empty());
    state.settings.dmrPositionTx = 0;
}

TEST_CASE("DMR mode wakes a repeater up only when asked and allowed",
          "[dmr][opmode]")
{
    Radio radio;
    wakes = 0;
    quiet = true;
    radio.run(1000);
    REQUIRE(wakes == 0);

    radio.status.smsTxRequest = SMS_TX_REQUEST_DMR_WAKE;

    SECTION("allowed")
    {
        radio.status.uiTxDisable = 1; // The round itself blocks the PTT
        radio.run(1000);
        REQUIRE(wakes == 1);
        REQUIRE(radio.status.smsTxGeneration == 0);
    }

    SECTION("TX off")
    {
        radio.status.txDisable = 1;
        radio.run(1000);
        REQUIRE(wakes == 0);
    }

    SECTION("standby")
    {
        radio.status.txRepliesOnly = 1;
        radio.run(1000);
        REQUIRE(wakes == 0);
    }

    SECTION("busy, and not later either")
    {
        quiet = false;
        radio.run(1000);
        quiet = true;
        radio.run(1000);
        REQUIRE(wakes == 0);
    }
}

TEST_CASE("DMR mode wakes receivers up before data", "[dmr][opmode]")
{
    Radio radio;

    hostPacket = packet(0, PEER_ID, DMR_DATA_UNCONFIRMED, 30);
    hostPending = true;

    SECTION("not unless asked to")
    {
        radio.run(1000);
        REQUIRE(sent.size() == 1);
        REQUIRE(sent[0].preamble.empty());
    }

    SECTION("once, while the data goes on")
    {
        radio.status.dmrPreamble = 3;
        radio.run(1500);
        REQUIRE(sent.size() == 1);
        REQUIRE(sent[0].preamble.size() == 8 * DMR_DATA_BLOCK_BYTES);
        REQUIRE(sent[0].preamble[0] == 0xBD);
        REQUIRE(sent[0].preamble[3] == 8 + sent[0].blocks);

        hostPending = true;
        radio.run(1500);
        REQUIRE(sent.size() == 2);
        REQUIRE(sent[1].preamble.empty());

        radio.run(4000);
        hostPending = true;
        radio.run(1500);
        REQUIRE(sent.size() == 3);
        REQUIRE(sent[2].preamble.size() == 8 * DMR_DATA_BLOCK_BYTES);
    }
}

TEST_CASE("DMR mode answers no more than the limit allows", "[dmr][opmode]")
{
    Radio radio;

    autoLeft = 1;
    hearText(radio, "hello", 0);
    REQUIRE(sent.size() == 1);
    hearText(radio, "hello", 0);
    REQUIRE(sent.size() == 1);

    // The user is not held back
    hostPacket = packet(0, 91, DMR_DATA_UNCONFIRMED, 60);
    hostPending = true;
    radio.run(1000);
    REQUIRE(sent.size() == 2);
}

TEST_CASE("DMR mode answers confirmed packets to it", "[dmr][opmode]")
{
    Radio radio;
    static uint8_t bursts[DMR_DATA_TX_BYTES];
    struct dmrDataPacket pkt = packet(PEER_ID, OWN_ID, DMR_DATA_CONFIRMED, 100);
    struct dmrDataPacket spare;
    struct dmrDataRx rx = {};
    struct dmrDataResponse rsp;
    int blocks = dmrData_encode(&pkt, bursts);

    SECTION("never unless the setting allows it")
    {
        radio.hear(bursts, blocks, pkt.rate);
        radio.run(1000);
        REQUIRE(hostReceived.size() == 1);
        REQUIRE(sent.empty());
    }

    SECTION("nor those to others, or with TX inhibited")
    {
        radio.status.dmrDataAck = 1;
        pkt.dst = 1234;
        blocks = dmrData_encode(&pkt, bursts);
        radio.hear(bursts, blocks, pkt.rate);
        radio.run(1000);
        REQUIRE(hostReceived.size() == 1);
        REQUIRE(sent.empty());

        radio.status.txDisable = 1;
        pkt.dst = OWN_ID;
        blocks = dmrData_encode(&pkt, bursts);
        radio.hear(bursts, blocks, pkt.rate);
        radio.run(1000);
        REQUIRE(hostReceived.size() == 2);
        REQUIRE(sent.empty());
    }

    SECTION("to the second ID of the services, from that ID")
    {
        radio.status.dmrDataAck = 1;
        pkt.dst = 2308099;
        blocks = dmrData_encode(&pkt, bursts);
        secondId = pkt.dst;
        radio.hear(bursts, blocks, pkt.rate);
        radio.run(1000);
        secondId = 0;
        REQUIRE(sent.size() == 1);
        peerReceives(sent.back(), &rx, &spare);
        REQUIRE(dmrData_takeResponse(&rx, &rsp));
        REQUIRE(rsp.kind == DMR_RESPONSE_ACK);
        REQUIRE(rsp.src == pkt.dst);
        REQUIRE(rsp.dst == PEER_ID);
    }

    SECTION("also in standby, where nothing else may be sent")
    {
        radio.status.dmrDataAck = 1;
        radio.status.txRepliesOnly = 1;
        radio.hear(bursts, blocks, pkt.rate);
        radio.run(1000);
        REQUIRE(sent.size() == 1);
        REQUIRE(sent[0].keyed);

        hostPacket = packet(0, PEER_ID, DMR_DATA_UNCONFIRMED, 30);
        hostPending = true;
        radio.run(1000);
        REQUIRE(sent.size() == 1);
        REQUIRE(hostResults.back() == -EPERM);

        // Standby loosens nothing: a hard inhibit stops the answers too
        radio.status.txDisable = 1;
        radio.run(30000);
        radio.hear(bursts, blocks, pkt.rate);
        radio.run(1000);
        REQUIRE(sent.size() == 1);
    }

    SECTION("received, and once more when the answer was lost")
    {
        radio.status.dmrDataAck = 1;
        for (size_t i = 1; i <= 2; i++) {
            radio.hear(bursts, blocks, pkt.rate);
            const long long end = tick;
            radio.run(1000);
            REQUIRE(sent.size() == i);

            // After the frame of the sender's terminator
            REQUIRE(sent.back().start >= (end - BURST_MS + 120));
            peerReceives(sent.back(), &rx, &spare);
            REQUIRE(dmrData_takeResponse(&rx, &rsp));
            REQUIRE(rsp.kind == DMR_RESPONSE_ACK);
            REQUIRE(rsp.status == pkt.seq);
            REQUIRE(rsp.dst == PEER_ID);
            REQUIRE(hostReceived.size() == 1);
            blocks = dmrData_encodeRetry(&pkt, 0, bursts);
        }
    }

    SECTION("the same again later is a new packet")
    {
        radio.status.dmrDataAck = 1;
        radio.hear(bursts, blocks, pkt.rate);
        radio.run(30000);
        radio.hear(bursts, blocks, pkt.rate);
        REQUIRE(hostReceived.size() == 2);
    }

    SECTION("the last blocks lost: asked for after a while")
    {
        radio.status.dmrDataAck = 1;
        radio.hear(bursts, blocks, pkt.rate, 0x60);
        radio.run(1000);
        REQUIRE(hostReceived.empty());
        REQUIRE(sent.size() == 1);
        peerReceives(sent[0], &rx, &spare);
        REQUIRE(dmrData_takeResponse(&rx, &rsp));
        REQUIRE(rsp.kind == DMR_RESPONSE_SELECTIVE);
        REQUIRE(rsp.received == ~0x60ULL);

        blocks = dmrData_encodeRetry(&pkt, rsp.received, bursts);
        REQUIRE(blocks == 2);
        radio.hear(bursts, blocks, pkt.rate);
        REQUIRE(hostReceived.size() == 1);
        REQUIRE(memcmp(hostReceived[0].data, pkt.data, pkt.len) == 0);
    }
}

TEST_CASE("DMR mode sends packets of the host link and the network card",
          "[dmr][opmode]")
{
    Radio radio;
    hostPacket = packet(0, PEER_ID, DMR_DATA_CONFIRMED, 30);
    netPacket = packet(0, PEER_ID, DMR_DATA_CONFIRMED, 60);
    hostPending = true;
    netPending = true;

    // Each result goes to the one who gave the packet
    radio.run(1000);
    REQUIRE(sent.size() == 1);
    REQUIRE(netPending);
    radio.hearResponse(DMR_RESPONSE_ACK, (sent[0].bytes[9] >> 4) & 0x07);
    REQUIRE(hostResults == std::vector<int>{ 0 });
    REQUIRE(netResults.empty());

    radio.run(1000);
    REQUIRE(sent.size() == 2);

    SECTION("not answered")
    {
        radio.run(30000);
        REQUIRE(netResults == std::vector<int>{ -ETIMEDOUT });
    }
    SECTION("mode left, with another packet of the host link waiting")
    {
        hostPending = true;
        radio.mode.disable();
        REQUIRE(netResults == std::vector<int>{ -ECANCELED });
        REQUIRE(hostResults == std::vector<int>{ 0, -ECANCELED });
        return;
    }

    REQUIRE(hostResults.size() == 1);
}

TEST_CASE("DMR mode compresses UDP headers and expands them", "[dmr][opmode]")
{
    Radio radio;
    struct dmrDataRx rx = {};
    struct dmrDataPacket got;
    struct dmrDataPacket full = {};
    dmrUdp_wrap(&full, 40, OWN_ID, PEER_ID, 1000, 7);

    // Off by default
    for (uint8_t mode : { DMR_UDP_COMPRESS_OFF, DMR_UDP_COMPRESS_AUTO }) {
        radio.status.dmrUdpCompress = mode;
        hostPacket = full;
        hostPacket.src = 0;
        hostPending = true;
        radio.run(2000);
        REQUIRE(peerReceives(sent.back(), &rx, &got));
        REQUIRE(got.sap == (mode ? DMR_SAP_UDP_IP_HC : DMR_SAP_IP));
    }
    REQUIRE(sent[1].blocks < sent[0].blocks);

    // Received, the PC gets the full headers
    dmrUdp_wrap(&full, 40, PEER_ID, OWN_ID, 1000, 7);
    struct dmrDataPacket pkt = full;
    REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_ALL));
    uint8_t bursts[DMR_DATA_TX_BYTES];
    const int blocks = dmrData_encode(&pkt, bursts);
    radio.hear(bursts, blocks, pkt.rate);
    REQUIRE(hostReceived.size() == 1);
    REQUIRE(hostReceived[0].sap == DMR_SAP_IP);
    REQUIRE(hostReceived[0].len == full.len);
    REQUIRE(memcmp(hostReceived[0].data, full.data, full.len) == 0);
}

TEST_CASE("DMR mode carries the packets of a game", "[dmr][opmode][games]")
{
    Radio radio;
    struct dmrDataRx rx = {};
    struct dmrDataPacket got;
    radio.status.dmrDstId = 91;
    radio.status.dmrPrivate = 0;

    // The game's screen blocks the PTT only
    radio.status.uiTxDisable = 1;
    gamePending = true;
    radio.run(2000);
    REQUIRE(sent.size() == 1);
    REQUIRE(peerReceives(sent.back(), &rx, &got));
    REQUIRE(sent.back().keyed);
    REQUIRE(got.group);
    REQUIRE(got.dst == 91);

    // TX off stops the game too
    radio.status.txDisable = 1;
    gamePending = true;
    radio.run(2000);
    REQUIRE(sent.size() == 1);

    gameReceived = 0;
    uint8_t bursts[DMR_DATA_TX_BYTES];
    dmrUdp_wrap(&got, 20, PEER_ID, OWN_ID, 50710, 7);
    const int blocks = dmrData_encode(&got, bursts);
    radio.hear(bursts, blocks, got.rate);
    REQUIRE(gameReceived == 1);
}

TEST_CASE("DMR mode carries the pings of the tools", "[dmr][opmode][net]")
{
    Radio radio;
    struct dmrDataRx rx = {};
    struct dmrDataPacket got;

    radio.status.uiTxDisable = 1;
    pingPending = true;
    radio.run(2000);
    REQUIRE(sent.size() == 1);
    REQUIRE(sent.back().keyed);
    REQUIRE(peerReceives(sent.back(), &rx, &got));
    REQUIRE(got.dst == 2308093);

    radio.status.txDisable = 1;
    pingPending = true;
    radio.run(2000);
    REQUIRE(sent.size() == 1);

    toolsReceived = 0;
    servicesReceived = 0;
    uint8_t bursts[DMR_DATA_TX_BYTES];
    dmrUdp_wrap(&got, 20, PEER_ID, OWN_ID, 7, 7);
    const int blocks = dmrData_encode(&got, bursts);
    radio.hear(bursts, blocks, got.rate);
    REQUIRE(toolsReceived == 1);
    REQUIRE(servicesReceived == 1);

    // What the services take, the PC does not see
    netReceived = 0;
    radio.hear(bursts, blocks, got.rate);
    REQUIRE(netReceived == 1);
    forServices = true;
    radio.hear(bursts, blocks, got.rate);
    REQUIRE(servicesReceived == 3);
    REQUIRE(netReceived == 1);
    forServices = false;
}

/// A voice call heard for a second, then silence.
static void hearCall(Radio &radio, const uint32_t src, const uint32_t dst,
                     const bool privateCall)
{
    callInfo.srcId = src;
    callInfo.dstId = dst;
    callInfo.privateCall = privateCall;
    callInfo.callSeq++;
    callInfo.active = true;
    callInfo.synced = true;
    radio.run(1000);
    callInfo.active = false;
    callInfo.synced = false;
    radio.run(100);
}

/// Hold PTT for half a second.
static void talk(Radio &radio)
{
    ptt = true;
    radio.run(500);
    ptt = false;
    radio.run(100);
}

TEST_CASE("DMR mode answers the call heard last", "[dmr][opmode][call]")
{
    Radio radio;
    radio.status.dmrDstId = 91;
    radio.status.dmrReply = DMR_REPLY_5S;
    radio.status.dmrTgFilter = 0;

    SECTION("Without a call PTT goes to the contact")
    {
        talk(radio);
        REQUIRE(callsStarted == 1);
        REQUIRE(txConfig.dstId == 91);
        REQUIRE(txConfig.privateCall == false);
    }

    SECTION("A private call: its caller, then the contact again")
    {
        hearCall(radio, PEER_ID, OWN_ID, true);
        REQUIRE(radio.status.dmrCallId == PEER_ID);
        REQUIRE(radio.status.dmrCallKind == DMR_TARGET_REPLY);
        talk(radio);
        REQUIRE(txConfig.dstId == PEER_ID);
        REQUIRE(txConfig.privateCall);
        // The filter has the contact back, the answer time began again
        REQUIRE(linkConfig.dstId == 91);
        radio.run(4500);
        talk(radio);
        REQUIRE(txConfig.dstId == PEER_ID);
        radio.run(6000);
        REQUIRE(radio.status.dmrCallKind == DMR_TARGET_CONTACT);
        talk(radio);
        REQUIRE(txConfig.dstId == 91);
        REQUIRE(txConfig.privateCall == false);
        REQUIRE(callsStarted == 3);
    }

    SECTION("A group call: its talkgroup")
    {
        hearCall(radio, PEER_ID, 2, false);
        talk(radio);
        REQUIRE(txConfig.dstId == 2);
        REQUIRE(txConfig.privateCall == false);
    }

    SECTION("A new configuration during the answer does not change it")
    {
        hearCall(radio, PEER_ID, OWN_ID, true);
        ptt = true;
        radio.run(100);
        radio.status.dmrCallId = 0;
        radio.status.dmrCallPrivate = 0;
        radio.mode.update(&radio.status, true);
        REQUIRE(linkConfig.dstId == PEER_ID);
        REQUIRE(radio.status.dmrCallId == PEER_ID);
        ptt = false;
        radio.run(100);
        REQUIRE(linkConfig.dstId == 91);
    }

    SECTION("On another frequency there is no one to answer")
    {
        hearCall(radio, PEER_ID, OWN_ID, true);
        radio.status.rxFrequency = 433600000;
        radio.run(10);
        talk(radio);
        REQUIRE(txConfig.dstId == 91);
        // Dual watch comes back
        radio.status.rxFrequency = 433500000;
        radio.run(10);
        talk(radio);
        REQUIRE(txConfig.dstId == PEER_ID);
    }

    SECTION("Off: always the contact")
    {
        radio.status.dmrReply = DMR_REPLY_OFF;
        hearCall(radio, PEER_ID, OWN_ID, true);
        talk(radio);
        REQUIRE(txConfig.dstId == 91);
    }
}

TEST_CASE("DMR mode refuses PTT on a busy channel", "[dmr][opmode][call]")
{
    Radio radio;
    radio.status.dmrDstId = 91;
    radio.status.dmrTones = DMR_TONES_ALL;
    dmrCall_takeTone();
    callInfo.active = true;
    callInfo.synced = true;
    radio.run(100);

    SECTION("Always send")
    {
        talk(radio);
        REQUIRE(callsStarted == 1);
    }

    SECTION("Not in calls, and not in the same press once it is free")
    {
        radio.status.dmrAdmit = DMR_ADMIT_NO_CALL;
        ptt = true;
        radio.run(100);
        REQUIRE(callsStarted == 0);
        REQUIRE(dmrCall_takeTone() == DMR_CALL_TONE_DENIED);
        callInfo.active = false;
        radio.run(100);
        REQUIRE(callsStarted == 0);
        REQUIRE(dmrCall_takeTone() == DMR_CALL_TONE_END);
        ptt = false;
        radio.run(100);
        // The signal of a repeater without a call does not matter
        talk(radio);
        REQUIRE(callsStarted == 1);
    }

    SECTION("Not on a signal")
    {
        radio.status.dmrAdmit = DMR_ADMIT_NO_SIGNAL;
        callInfo.active = false;
        radio.run(100);
        talk(radio);
        REQUIRE(callsStarted == 0);
        callInfo.synced = false;
        radio.run(100);
        talk(radio);
        REQUIRE(callsStarted == 1);
    }
    SECTION("Not on a signal that is not DMR, above the squelch")
    {
        radio.status.dmrAdmit = DMR_ADMIT_NO_SIGNAL;
        radio.status.sqlLevel = 5;
        callInfo.active = false;
        callInfo.synced = false;
        rssi = -50;
        radio.run(100);
        talk(radio);
        REQUIRE(callsStarted == 0);
        rssi = -127;
        talk(radio);
        REQUIRE(callsStarted == 1);
    }

    SECTION("An open squelch hides no channel")
    {
        radio.status.dmrAdmit = DMR_ADMIT_NO_SIGNAL;
        radio.status.sqlLevel = 0;
        callInfo.active = false;
        callInfo.synced = false;
        rssi = -50;
        radio.run(100);
        talk(radio);
        rssi = -127;
        REQUIRE(callsStarted == 1);
    }
}

TEST_CASE("DMR mode sends answers of the services", "[dmr][opmode][net]")
{
    Radio radio;
    struct dmrDataRx rx = {};
    struct dmrDataPacket got;

    SECTION("with any screen shown")
    {
        radio.status.uiTxDisable = 1;
    }
    SECTION("in standby, where nothing but answers is sent")
    {
        radio.status.txRepliesOnly = 1;
        pingPending = true;
        radio.run(2000);
        REQUIRE(sent.empty());
    }
    answerPending = true;
    radio.run(2000);
    REQUIRE(sent.size() == 1);
    REQUIRE(sent.back().keyed);
    REQUIRE(peerReceives(sent.back(), &rx, &got));

    // Never against the setting that turns TX off
    radio.status.txDisable = 1;
    answerPending = true;
    radio.run(2000);
    REQUIRE(sent.size() == 1);
}

TEST_CASE("DMR mode sends no voice where the radio tuned by itself",
          "[dmr][opmode]")
{
    Radio radio;

    radio.status.pttLocked = 1;
    ptt = true;
    radio.run(1000);
    REQUIRE(callsStarted == 0);

    // The channel of the user again, the key still down
    radio.status.pttLocked = 0;
    radio.run(1000);
    REQUIRE(callsStarted == 1);
    ptt = false;
}

TEST_CASE("DMR mode repeats a radio check until it is answered",
          "[dmr][opmode][signal]")
{
    Radio radio;
    radio.run(100);
    radio.status.dmrPrivate = 1;
    radio.status.dmrDstId = PEER_ID;
    radio.status.smsTxRequest = SMS_TX_REQUEST_DMR_RADIO_CHECK;

    SECTION("no answer")
    {
        radio.run(10000);
        REQUIRE(signals.size() == 3);
        REQUIRE(signals[2].kind == DMR_SIGNAL_RADIO_CHECK);
    }

    SECTION("answered")
    {
        radio.run(200);
        REQUIRE(signals.size() == 1);

        // The answer keeps the order of the request: checker, checked
        struct dmrSignal answer = { OWN_ID, PEER_ID, DMR_SIGNAL_RADIO_CHECK_ACK,
                                    0x10, false };
        struct dmrDataBlock block = {};
        block.type = DMR_DATA_CSBK;
        block.crcOk = true;
        REQUIRE(dmrSignal_encode(&answer, block.data) == 0);
        rxBlocks.push_back(block);
        radio.run(10000);
        REQUIRE(signals.size() == 1);
    }
}

TEST_CASE("DMR mode shows an alarm after a radio check of the same radio",
          "[dmr][opmode][signal]")
{
    Radio radio;
    radio.run(100);

    const uint32_t before = radio.status.smsRxGeneration;
    radio.hearSignal(DMR_SIGNAL_RADIO_CHECK);
    radio.hearSignal(DMR_SIGNAL_RADIO_CHECK);
    REQUIRE(radio.status.smsRxGeneration == before + 1);
    radio.hearSignal(DMR_SIGNAL_EMERGENCY_ALARM);
    REQUIRE(radio.status.smsRxGeneration == before + 2);
}

TEST_CASE("DMR mode sends where the settings of TX let it",
          "[dmr][opmode][tx]")
{
    // Off a main screen, in standby, on the gateway's channel; the settings
    for (int bits = 0; bits < 64; bits++) {
        const auto bit = [bits](const int n) { return ((bits >> n) & 1) != 0; };
        rtxStatus_t inhibits = {};
        inhibits.uiTxDisable = bit(0);
        inhibits.pttInMenus = bit(1);
        inhibits.ownInMenus = bit(2);
        inhibits.txRepliesOnly = bit(3);
        inhibits.txOwnOnly = bit(4);
        inhibits.txDisable = bit(5);

        const bool hard = inhibits.txDisable;
        const bool pttGoes = !hard && !bit(3) && !bit(4) && (!bit(0) || bit(1));
        const bool screen = !bit(0) || bit(2);
        const bool ownGoes = !hard && !bit(3) && screen;
        INFO("inhibits " << bits);

        for (const bool gateway : { false, true }) {
            inhibits.pttLocked = gateway;
            const auto prepare = [&inhibits](Radio &radio) {
                radio.run(100);
                radio.status.uiTxDisable = inhibits.uiTxDisable;
                radio.status.pttInMenus = inhibits.pttInMenus;
                radio.status.ownInMenus = inhibits.ownInMenus;
                radio.status.txRepliesOnly = inhibits.txRepliesOnly;
                radio.status.txOwnOnly = inhibits.txOwnOnly;
                radio.status.txDisable = inhibits.txDisable;
                radio.status.pttLocked = inhibits.pttLocked;
            };
            INFO("gateway " << gateway);
            {
                Radio radio;
                prepare(radio);
                ptt = true;
                radio.run(500);
                CHECK((callsStarted == 1) == (pttGoes && !gateway));
                ptt = false;
                radio.run(500);
            }
            {
                Radio radio;
                prepare(radio);
                strcpy(state.dmrSmsText, "Hello");
                state.dmrSmsDestination = PEER_ID;
                state.dmrSmsFormat = DMR_SMS_TMS;
                radio.status.smsTxRequest = SMS_TX_REQUEST_DMR;
                radio.run(2000);
                CHECK((sent.size() == 1) == ownGoes);
                CHECK(((sent.size() == 1) && sent.back().keyed) == ownGoes);
            }
            {
                Radio radio;
                prepare(radio);
                hostPending = true;
                hostPacket = {};
                dmrUdp_wrap(&hostPacket, 20, OWN_ID, PEER_ID, 7, 1);
                radio.run(2000);
                CHECK((sent.size() == 1) == (ownGoes && !gateway));
                hostPending = false;
            }
            {
                Radio radio;
                prepare(radio);
                answerPending = true;
                radio.run(2000);
                CHECK((sent.size() == 1) == (!hard && !gateway));
                answerPending = false;
            }
        }
    }
}

TEST_CASE("DMR mode makes no call of the PTT during a recording sent",
          "[dmr][opmode][tx]")
{
    Radio radio;

    radio.run(100);
    radio.status.uiTxDisable = 1;
    recordingSent = true;
    ptt = true;
    radio.run(500);
    CHECK(callsStarted == 0);

    radio.status.pttInMenus = 1;
    radio.run(500);
    CHECK(callsStarted == 1);
    ptt = false;
    recordingSent = false;
    radio.run(500);
}

TEST_CASE("DMR mode sends the gateway's message alone where it tuned to",
          "[dmr][opmode]")
{
    Radio radio;
    size_t later = 1;

    radio.status.pttLocked = 1;
    radio.status.dmrDataAck = 1;
    radio.status.dmrCheckReply = 1;
    SECTION("a packet of the PC")
    {
        hostPacket = packet(0, PEER_ID, DMR_DATA_UNCONFIRMED, 30);
        hostPending = true;
    }
    SECTION("a packet of USB Network")
    {
        netPacket = packet(0, PEER_ID, DMR_DATA_UNCONFIRMED, 30);
        netPending = true;
    }
    SECTION("a ping")
    {
        pingPending = true;
    }
    SECTION("the answer to a confirmed packet")
    {
        uint8_t bursts[DMR_DATA_TX_BYTES];
        const struct dmrDataPacket pkt = packet(PEER_ID, OWN_ID,
                                                DMR_DATA_CONFIRMED, 30);
        const int blocks = dmrData_encode(&pkt, bursts);
        REQUIRE(blocks > 0);
        radio.hear(bursts, blocks, pkt.rate);
        // Too late then
        later = 0;
    }
    radio.run(2000);
    CHECK(sent.empty());

    strcpy(state.dmrSmsText, "forwarded");
    state.dmrSmsDestination = PEER_ID;
    radio.status.smsTxRequest = SMS_TX_REQUEST_DMR;
    radio.run(2000);
    CHECK(sent.size() == 1);
    CHECK(radio.status.smsTxGeneration == 1);

    radio.status.pttLocked = 0;
    radio.run(2000);
    CHECK(sent.size() == (1 + later));
}
