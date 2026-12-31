/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * IP packets through the M17 operating mode, with the services of the radio
 * and USB Network behind it. The modulator and the demodulator are the test's:
 * they carry whole frames, to and from another station made of the codec.
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "core/cps.h"
#include "core/inet.h"
#include "core/ip_packet.h"
#include "core/mesh.h"
#include "core/dmr_net.h"
#include "core/net_talk.h"
#include "core/netcard.h"
#include "core/remote_status.h"
#include "core/settings.h"
#include "core/utils.h"
#include "interfaces/cps_io.h"
#include "protocols/M17/Bundle.hpp"
#include "protocols/M17/Demodulator.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/Modulator.hpp"
#include "protocols/M17/Packet.hpp"
#include "protocols/M17/PacketArq.hpp"
#include "protocols/M17/SmsPacket.hpp"
#include "protocols/M17/Utils.hpp"
#include "protocols/data/dmr_icmp.h"
#include "protocols/data/dmr_udp.h"
#include "protocols/data/net_pack.h"
#include "rtx/OpMode_M17.hpp"

#include "air_channel.hpp"

using namespace M17;

static constexpr uint32_t OWN = 2308093;
static constexpr uint32_t SECOND = 2308099;
static constexpr uint32_t OTHER = 2308094;
static constexpr uint16_t CLIENT = 41000;
static constexpr uint32_t FRAME_MS = 40;

using Bytes = std::vector<uint8_t>;

/*
 * The channel, in place of modulator and demodulator
 */

static std::vector<frame_t> heardFrames;            ///< By the radio.
static size_t heardIndex;                           ///< The next one.
static uint32_t heardAt;                            ///< When it is whole.
static std::vector<std::vector<frame_t>> txOverAir; ///< Of the radio.

static bool otherTalks()
{
    return heardIndex < heardFrames.size();
}

extern "C" bool __wrap_rtx_channelQuiet()
{
    return !AirChannel::transmitting && !otherTalks();
}

extern "C" long long __wrap_getTick()
{
    return AirChannel::now;
}

constexpr std::array<float, 3> Demodulator::sfNum;
constexpr std::array<float, 3> Demodulator::sfDen;

Demodulator::Demodulator()
    : readyFrame(new frame_t()), readySymbols(new symbols_t())
{
}
Demodulator::~Demodulator()
{
}
void Demodulator::init()
{
}
void Demodulator::terminate()
{
}
void Demodulator::startBasebandSampling()
{
}
void Demodulator::stopBasebandSampling()
{
}
void Demodulator::setBert(const bool)
{
}
void Demodulator::holdTiming()
{
}
void Demodulator::getFrameBaseband(int16_t *) const
{
}
const frame_t &Demodulator::getFrame()
{
    return *readyFrame;
}
bool Demodulator::isLocked()
{
    return otherTalks();
}
bool Demodulator::update(const bool)
{
    if (!otherTalks() || (AirChannel::now < heardAt))
        return false;

    *readyFrame = heardFrames[heardIndex];
    for (size_t i = 0; i < readyFrame->size(); i++) {
        const std::array<int8_t, 4> four = byteToSymbols((*readyFrame)[i]);
        for (size_t j = 0; j < four.size(); j++)
            (*readySymbols)[(i * 4) + j] = four[j] * SYMBOL_UNIT;
    }
    heardIndex++;
    heardAt += FRAME_MS;
    return true;
}

Modulator::Modulator()
{
}
Modulator::~Modulator()
{
}
void Modulator::init()
{
}
void Modulator::terminate()
{
}
bool Modulator::start()
{
    REQUIRE_FALSE(AirChannel::transmitting);
    AirChannel::transmitting = true;
    txOverAir.emplace_back();
    return true;
}
void Modulator::sendPreamble(const bool, const size_t frames)
{
    AirChannel::now += frames * FRAME_MS;
}
void Modulator::sendFrame(const frame_t &frame)
{
    REQUIRE(AirChannel::transmitting);
    txOverAir.back().push_back(frame);
    AirChannel::now += FRAME_MS;
}
void Modulator::sendFastFrame()
{
    FAIL("The speed is the normal one");
}
void Modulator::setFastShaper(FastShaper *)
{
}
void Modulator::stop()
{
    AirChannel::transmitting = false;
}
void Modulator::setDeviation(const uint16_t)
{
}
void Modulator::invertPhase(const bool)
{
}

/*
 * The other station
 */

static streamType_t packetType(const bool confirmed)
{
    streamType_t type;
    type.value = 0;
    type.fields.dataMode = DATAMODE_PACKET;
    type.fields.speed = confirmed ? SPEED_BASE : 0;
    return type;
}

/// What one transmission of the radio was.
struct Heard {
    ArqInfo arq = {};
    struct dmrDataPacket pkt = {}; ///< len 0: none.
    bool shortHeaders = false;     ///< It came with compressed UDP headers.
    std::string text;              ///< Of a text message.
};

static Heard decode(const std::vector<frame_t> &frames)
{
    FrameDecoder decoder;
    Packet packet;
    Heard heard;

    decoder.reset();
    for (const frame_t &frame : frames) {
        const FrameType type = decoder.decodeFrame(frame);
        LinkSetupFrame lsf = decoder.getLsf();
        REQUIRE(lsf.valid());
        if (type == FrameType::LINK_SETUP) {
            REQUIRE(lsf.getType().fields.dataMode == DATAMODE_PACKET);
            if (lsf.getType().fields.speed == SPEED_BASE)
                REQUIRE(heard.arq.load(lsf.metadata()));
        }
        if ((type != FrameType::PACKET)
            || !packet.addFrame(decoder.getPacketFrame()))
            continue;
        SmsPacket sms;
        if (sms.decode(packet)) {
            heard.text = sms.text();
        } else if (packet.protocol() == PacketProtocol::RAW) {
            REQUIRE(netPack_read(&heard.pkt, packet.data(), packet.size()));
            heard.shortHeaders = (packet.data()[2] & 0x02) != 0;
        } else {
            REQUIRE(dmrUdp_readIp(&heard.pkt, packet.data(), packet.size()));
        }
    }

    return heard;
}

static Packet ipv4(const struct dmrDataPacket &pkt)
{
    Packet packet;
    REQUIRE(packet.build(PacketProtocol::IPV4, pkt.data, pkt.len));
    return packet;
}

/// A codeplug without contacts, never the emulator's own.
static void openCodeplug()
{
    static bool opened = false;
    char dir[] = "/tmp/m17_net_XXXXXX";

    if (opened)
        return;
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    std::string cps = std::string(dir) + "/test.rtxc";
    REQUIRE(cps_create(&cps[0]) == 0);
    REQUIRE(cps_open(&cps[0]) == 0);
    opened = true;
}

/**
 * The radio in M17 mode, between its PC and another station.
 */
struct World {
    OpMode_M17 mode;
    rtxStatus_t status;
    std::vector<Bytes> atPc;    ///< IP packets the PC got.
    std::vector<Heard> atOther; ///< What the station heard.
    const bool usb;
    uint8_t seq = 0;

    World(const bool usbOpen, const uint8_t choice) : usb(usbOpen)
    {
        openCodeplug();
        std::memset(&status, 0, sizeof(status));
        status.opMode = OPMODE_M17;
        std::strcpy(status.source_address, "OM1ABC");
        std::memset(&state.settings, 0, sizeof(state.settings));
        state.settings.dmr_id = OWN;
        state.settings.netAirId = SECOND;
        state.settings.netAirUsb = choice;
        // The PC sees the addresses as they are on the air
        state.settings.netAddress = NET_ADDRESS_ID;
        state.settings.netServices = NET_SERVICES_TEST;
        state.settings.netAir = 1;
        state.settings.netAirShare = SCRIPT_TX_50_PERCENT;
        state.settings.netAirTime = SCRIPT_TX_10S;
        state.settings.dmrPingReply = 1;
        state.settings.dmrDataAck = 1;
        state.settings.usbNetTx = NETBRIDGE_TX_ON;
        state.settings.sqlDbm = 1; // Over what the emulator's radio says
        state.channel.mode = OPMODE_M17;
        state.channel.rx_only = false;
        state.txDisable = false;
        heardFrames.clear();
        heardIndex = 0;
        txOverAir.clear();
        AirChannel::transmitting = false;
        AirChannel::now += 600000;

        static const uint8_t mac[] = { 2, 0, 0, 0, 0, 1 };
        if (usb)
            REQUIRE(netbridge_start(OWN, mac) == 0);
        mode.enable();
        run(100);
    }

    ~World()
    {
        mode.disable();
        AirChannel::transmitting = false;
        state.settings.netAir = 0;
        state.settings.netServices = 0;
        state.settings.remoteStatus = 0;
        if (usb)
            netbridge_stop();
        netServices_run(netAir_run(AirChannel::now), AirChannel::now);
    }

    void step()
    {
        uint8_t frame[NETCARD_FRAME_MAX];
        size_t len;

        AirChannel::now += AirChannel::STEP_MS;
        netServices_run(netAir_run(AirChannel::now), AirChannel::now);
        dmrNet_poll(AirChannel::now);
        mode.update(&status, false);
        while (usb && ((len = netbridge_poll(frame, AirChannel::now)) != 0))
            atPc.emplace_back(frame + 14, frame + len);
        if (!AirChannel::transmitting) {
            for (const std::vector<frame_t> &frames : txOverAir)
                atOther.push_back(decode(frames));
            txOverAir.clear();
        }
    }

    void run(const uint32_t ms)
    {
        const uint32_t end = AirChannel::now + ms;
        while ((int32_t)(end - AirChannel::now) > 0)
            step();
    }

    /**
     * The other station transmits a packet.
     *
     * @param arq: block of a confirmed packet, nullptr for others.
     * @param lost: number of a frame that does not arrive.
     */
    template <class P>
    void transmit(const P &packet, const ArqInfo *arq = nullptr,
                  const size_t lost = SIZE_MAX)
    {
        while (AirChannel::transmitting || (status.opStatus != RX))
            step();

        FrameEncoder encoder;
        LinkSetupFrame lsf;
        frame_t frame;
        lsf.clear();
        lsf.setSource(Callsign("OM2XYZ"));
        lsf.setDestination(Callsign("ALL"));
        lsf.setType(packetType(arq != nullptr));
        if (arq != nullptr)
            arq->store(lsf.metadata());

        heardFrames.clear();
        heardIndex = 0;
        encoder.reset();
        encoder.encodeLsf(lsf, frame);
        heardFrames.push_back(frame);
        for (size_t i = 0; i < packet.frames(); i++) {
            PacketFrame data;
            packet.getFrame(i, data);
            encoder.encodePacketFrame(data, frame);
            if (i != lost)
                heardFrames.push_back(frame);
        }
        encoder.encodeEotFrame(frame);
        heardFrames.push_back(frame);
        heardAt = AirChannel::now + FRAME_MS;
        while (otherTalks())
            step();
    }

    template <class P>
    ArqInfo block(const P &packet, const uint32_t to)
    {
        ArqInfo arq = {};
        arq.kind = ArqKind::DATA;
        arq.src = OTHER;
        arq.dst = to;
        arq.seq = ++seq;
        arq.total = packet.frames();
        arq.frames = (UINT64_C(1) << packet.frames()) - 1;
        return arq;
    }

    void forget()
    {
        atPc.clear();
        atOther.clear();
    }

    /// The PC sends an IP packet over the cable.
    void fromPc(const struct dmrDataPacket &pkt)
    {
        Bytes frame = { 2, 0, 0, 0, 0, 1, 2, 0, 0, 0, 0, 2, 8, 0 };
        uint8_t answer[NETCARD_FRAME_MAX];

        frame.insert(frame.end(), pkt.data, pkt.data + pkt.len);
        const size_t size = netbridge_fromPc(frame.data(), frame.size(),
                                             answer);
        if (size != 0)
            atPc.emplace_back(answer + 14, answer + size);
    }

    /// Of what was heard: the answers of the link layer, or the packets.
    std::vector<Heard> only(const bool answers) const
    {
        std::vector<Heard> some;
        for (const Heard &h : atOther) {
            if ((h.arq.kind == ArqKind::ANSWER) == answers)
                some.push_back(h);
        }
        return some;
    }
};

static struct dmrDataPacket udp(const uint32_t to, const uint16_t port,
                                const std::string &text,
                                const uint16_t srcPort = CLIENT,
                                const uint32_t from = OTHER)
{
    struct dmrDataPacket pkt = {};
    std::memcpy(pkt.data + IP_PACKET_HEADER + IP_PACKET_UDP_HEADER, text.data(),
                text.size());
    ipPacket_finishUdp(&pkt, from, NETCARD_IP(to), port, srcPort, text.size());
    return pkt;
}

/// A connection request to a port.
static struct dmrDataPacket syn(const uint32_t to, const uint16_t port)
{
    struct dmrDataPacket pkt = {};
    uint8_t *tcp = pkt.data + IP_PACKET_HEADER;
    uint8_t rest[12];

    putBe16(tcp, CLIENT);
    putBe16(tcp + 2, port);
    putBe32(tcp + 4, 1000);
    tcp[12] = 0x50;
    tcp[13] = 0x02;
    putBe16(tcp + 14, 8000);
    putBe32(rest, NETCARD_IP(OTHER));
    putBe32(rest + 4, NETCARD_IP(to));
    putBe16(rest + 8, IP_PROTO_TCP);
    putBe16(rest + 10, 20);
    putBe16(tcp + 16,
            inet_fold(inet_sum(inet_sum(0, rest, sizeof(rest)), tcp, 20)));
    ipPacket_finish(&pkt, OTHER, NETCARD_IP(to), IP_PROTO_TCP, 20);
    return pkt;
}

static struct dmrDataPacket ping(const uint32_t to)
{
    const struct dmrEcho echo = { DMR_ICMP_ECHO, 7, 1 };
    struct dmrDataPacket pkt = {};
    dmrIcmp_request(&pkt, OTHER, to, &echo, 32);
    return pkt;
}

/// Who gets a packet, and so may answer it.
enum Who { NOBODY, RADIO, PC };

/// An Ethernet frame of a short packet has padding at its end.
static bool sameIp(const Bytes &got, const struct dmrDataPacket &pkt)
{
    return (got.size() >= pkt.len)
        && std::equal(pkt.data, pkt.data + pkt.len, got.begin());
}

static Who whoGot(const World &w, const struct dmrDataPacket &pkt)
{
    const std::vector<Heard> packets = w.only(false);

    INFO("PC " << w.atPc.size() << ", radio " << packets.size());
    // Never two answers: the radio's is sent, or the PC has the packet
    REQUIRE((w.atPc.size() + packets.size()) <= 1);
    if (!packets.empty()) {
        const struct dmrDataPacket &answer = packets[0].pkt;
        REQUIRE(answer.src == pkt.dst);
        REQUIRE(answer.dst == OTHER);
        REQUIRE(getBe32(answer.data + IP_PACKET_SRC) == NETCARD_IP(pkt.dst));
        REQUIRE(inet_checksum(answer.data, IP_PACKET_HEADER) == 0);
        return RADIO;
    }
    if (w.atPc.empty())
        return NOBODY;
    REQUIRE(sameIp(w.atPc[0], pkt));
    return PC;
}

struct Row {
    const char *what;
    struct dmrDataPacket pkt;
    // USB Network closed: PC, Services, Second; then the same open
    Who who[6];
};

static const Row rows[] = {
    { "page at the own ID",
      syn(OWN, 80),
      { RADIO, RADIO, NOBODY, PC, RADIO, PC } },
    { "page at the second ID",
      syn(SECOND, 80),
      { NOBODY, NOBODY, RADIO, NOBODY, NOBODY, RADIO } },
    { "echo at the own ID",
      udp(OWN, 7, "hi"),
      { RADIO, RADIO, NOBODY, PC, RADIO, PC } },
    { "echo at the second ID",
      udp(SECOND, 7, "hi"),
      { NOBODY, NOBODY, RADIO, NOBODY, NOBODY, RADIO } },
    { "ping of the own ID", ping(OWN), { RADIO, RADIO, RADIO, PC, PC, PC } },
    { "ping of the second ID",
      ping(SECOND),
      { NOBODY, NOBODY, RADIO, NOBODY, NOBODY, RADIO } },
    { "UDP port of the PC",
      udp(OWN, 5000, "x"),
      { NOBODY, NOBODY, NOBODY, PC, PC, PC } },
    { "closed port of the second ID",
      syn(SECOND, 8080),
      { NOBODY, NOBODY, NOBODY, NOBODY, NOBODY, NOBODY } },
    { "another station",
      udp(OTHER + 1, 7, "x"),
      { NOBODY, NOBODY, NOBODY, NOBODY, NOBODY, NOBODY } },
};

TEST_CASE("M17 mode: who gets an IP packet, in all combinations", "[m17][net]")
{
    for (const Row &row : rows) {
        for (int i = 0; i < 6; i++) {
            World w(i >= 3, i % 3);
            INFO(row.what << ", USB Network " << (i >= 3) << ", choice "
                          << (i % 3));
            w.transmit(ipv4(row.pkt));
            // Before a connection repeats its first answer
            w.run(6000);
            REQUIRE(whoGot(w, row.pkt) == row.who[i]);
            REQUIRE(w.only(true).empty());
        }
    }
}

TEST_CASE("M17 mode: confirmed packets are acknowledged from their ID",
          "[m17][net][arq]")
{
    for (const Row &row : rows) {
        for (int i = 0; i < 6; i++) {
            World w(i >= 3, i % 3);
            INFO(row.what << ", USB Network " << (i >= 3) << ", choice "
                          << (i % 3));
            const Packet packet = ipv4(row.pkt);
            const ArqInfo arq = w.block(packet, row.pkt.dst);
            const bool ours = (row.pkt.dst == OWN)
                           || ((row.pkt.dst == SECOND)
                               && ((i % 3) == NET_AIR_USB_SECOND));
            w.transmit(packet, &arq);
            w.run(6000);

            const std::vector<Heard> acks = w.only(true);
            REQUIRE(acks.size() == (ours ? 1 : 0));
            if (ours) {
                REQUIRE(acks[0].arq.src == row.pkt.dst);
                REQUIRE(acks[0].arq.dst == OTHER);
                REQUIRE(acks[0].arq.seq == arq.seq);
                REQUIRE(acks[0].arq.frames == arq.frames);
            }
            REQUIRE(whoGot(w, row.pkt) == row.who[i]);
        }
    }
}

TEST_CASE("M17 mode: a confirmed packet that comes again is answered once",
          "[m17][net][arq]")
{
    const uint8_t choice = NET_AIR_USB_SERVICES;

    SECTION("the services at the own ID")
    {
        World w(true, choice);
        const struct dmrDataPacket pkt = udp(OWN, 7, "hello");
        const Packet packet = ipv4(pkt);
        const ArqInfo arq = w.block(packet, OWN);
        for (int i = 0; i < 3; i++) {
            w.transmit(packet, &arq);
            w.run(4000);
        }
        REQUIRE(w.only(true).size() == 3);
        REQUIRE(whoGot(w, pkt) == RADIO);
    }
    SECTION("the services at the second ID")
    {
        World w(true, NET_AIR_USB_SECOND);
        const struct dmrDataPacket pkt = udp(SECOND, 7, "hello");
        const Packet packet = ipv4(pkt);
        const ArqInfo arq = w.block(packet, SECOND);
        for (int i = 0; i < 3; i++) {
            w.transmit(packet, &arq);
            w.run(4000);
        }
        REQUIRE(w.only(true).size() == 3);
        REQUIRE(whoGot(w, pkt) == RADIO);
    }
    SECTION("the PC")
    {
        World w(true, choice);
        const struct dmrDataPacket pkt = udp(OWN, 5000, "hello");
        const Packet packet = ipv4(pkt);
        const ArqInfo arq = w.block(packet, OWN);
        for (int i = 0; i < 3; i++) {
            w.transmit(packet, &arq);
            w.run(4000);
        }
        REQUIRE(w.only(true).size() == 3);
        REQUIRE(whoGot(w, pkt) == PC);
    }
    SECTION("a frame that was lost is asked for from the second ID")
    {
        World w(true, NET_AIR_USB_SECOND);
        const struct dmrDataPacket pkt = udp(SECOND, 7, std::string(60, 'x'));
        const Packet packet = ipv4(pkt);
        const ArqInfo arq = w.block(packet, SECOND);
        w.transmit(packet, &arq, 1);
        w.run(4000);
        REQUIRE(w.atOther.size() == 1);
        REQUIRE(w.atOther[0].arq.kind == ArqKind::ANSWER);
        REQUIRE(w.atOther[0].arq.src == SECOND);
        REQUIRE(w.atOther[0].arq.frames == (arq.frames & ~UINT64_C(2)));

        w.transmit(packet, &arq);
        w.run(4000);
        REQUIRE(w.only(true).size() == 2);
        REQUIRE(whoGot(w, pkt) == RADIO);
    }
}

TEST_CASE("M17 mode: no answer of the link layer without Data ack",
          "[m17][net][arq]")
{
    World w(true, NET_AIR_USB_SECOND);
    const struct dmrDataPacket pkt = udp(SECOND, 7, "hello");
    const Packet packet = ipv4(pkt);
    const ArqInfo arq = w.block(packet, SECOND);

    SECTION("Data ack is off")
    {
        state.settings.dmrDataAck = 0;
        w.transmit(packet, &arq);
        w.run(4000);
        REQUIRE(w.only(true).empty());
        REQUIRE(whoGot(w, pkt) == RADIO);
    }
    SECTION("TX is disabled")
    {
        w.status.txDisable = 1;
        w.transmit(packet, &arq);
        w.run(4000);
        REQUIRE(w.atOther.empty());
        REQUIRE(w.atPc.empty());
    }
}

TEST_CASE("M17 mode: each packet of a bundle has one taker", "[m17][net][arq]")
{
    World w(true, NET_AIR_USB_SERVICES);
    const struct dmrDataPacket toRadio = udp(OWN, 7, "for the radio");
    const struct dmrDataPacket toPc = udp(OWN, 5000, "for the PC");
    LongPacket bundle;

    Bundle::start(bundle);
    REQUIRE(Bundle::add(bundle, ipv4(toRadio)));
    REQUIRE(Bundle::add(bundle, ipv4(toPc)));
    const ArqInfo arq = w.block(bundle, OWN);
    w.transmit(bundle, &arq);
    w.run(6000);

    REQUIRE(w.only(true).size() == 1);
    const std::vector<Heard> packets = w.only(false);
    REQUIRE(packets.size() == 1);
    REQUIRE(packets[0].pkt.src == OWN);
    REQUIRE(packets[0].pkt.dst == OTHER);
    REQUIRE(w.atPc.size() == 1);
    REQUIRE(sameIp(w.atPc[0], toPc));
}

TEST_CASE("M17 mode: who a packet sent is from", "[m17][net]")
{
    for (const bool compress : { false, true }) {
        World w(true, NET_AIR_USB_SECOND);
        INFO("compressed " << compress);
        state.settings.dmrUdpCompress = compress ? DMR_UDP_COMPRESS_ALL :
                                                   DMR_UDP_COMPRESS_OFF;

        // Long enough to be worth it
        const std::string text(120, 'a');
        w.transmit(ipv4(udp(SECOND, 7, text)));
        w.run(6000);
        REQUIRE(w.atOther.size() == 1);
        const struct dmrDataPacket echo = w.atOther[0].pkt;
        const struct dmrDataPacket expected = udp(OTHER, CLIENT, text, 7,
                                                  SECOND);
        REQUIRE(echo.src == SECOND);
        // Only possible with the right ID beside the packet
        REQUIRE(w.atOther[0].shortHeaders == compress);
        REQUIRE(Bytes(echo.data, echo.data + echo.len)
                == Bytes(expected.data, expected.data + expected.len));

        // The PC keeps the own ID
        w.forget();
        const struct dmrDataPacket out = udp(OTHER, 5000, text, CLIENT, OWN);
        w.fromPc(out);
        w.run(6000);
        REQUIRE(w.atPc.empty());
        REQUIRE(w.atOther.size() == 1);
        REQUIRE(w.atOther[0].pkt.src == OWN);
        REQUIRE(w.atOther[0].shortHeaders == compress);
        REQUIRE(w.atOther[0].pkt.dst == OTHER);
        // From the addresses on: the radio routes it, which counts in the TTL
        const struct dmrDataPacket &got = w.atOther[0].pkt;
        REQUIRE(Bytes(got.data + IP_PACKET_SRC, got.data + got.len)
                == Bytes(out.data + IP_PACKET_SRC, out.data + out.len));
    }
}

/// A mesh message of the other station for a third one.
static Packet meshFrame()
{
    struct mesh_frame frame = {};
    uint8_t data[MESH_FRAME_MAX];
    char text[MESH_WRAP_SIZE];
    Packet packet;

    frame.source = OTHER;
    frame.destination = 1234567;
    frame.sequence = 7;
    frame.ttl = 3;
    frame.length = 2;
    memcpy(frame.text, "hi", 2);
    REQUIRE(mesh_wrap(data, mesh_encode(&frame, data), text) > 0);
    REQUIRE(SmsPacket::encode(text, packet));
    return packet;
}

TEST_CASE("M17 mode: only the gateway sends on the channel it tuned to",
          "[m17][net][gateway]")
{
    World w(true, NET_AIR_USB_SERVICES);
    state.settings.meshRelay = 1;
    w.status.pttLocked = 1;
    w.run(100);

    // What waits is sent once the channel of the user is back
    size_t later = 0;
    SECTION("a packet of the PC")
    {
        w.fromPc(udp(OTHER, 5000, "hello", CLIENT, OWN));
        later = 1;
    }
    SECTION("a ping of the Tools menu")
    {
        REQUIRE(dmrNet_open() == 0);
        REQUIRE(dmrNet_ping(OTHER, 1, 32, AirChannel::now) == 0);
        later = 1;
    }
    SECTION("a mesh message to relay")
    {
        w.transmit(meshFrame());
        later = 1;
    }
    SECTION("the answer to a confirmed packet")
    {
        const Packet packet = ipv4(udp(OWN, 5000, "hello"));
        const ArqInfo arq = w.block(packet, OWN);
        w.transmit(packet, &arq);
    }
    w.run(3000);
    CHECK(w.atOther.empty());
    CHECK(AirChannel::transmitting == false);

    std::strcpy(state.m17SmsText, "forwarded");
    std::strcpy(state.m17SmsDestination, "OM3AAA");
    w.status.smsTxRequest = SMS_TX_REQUEST_M17;
    w.run(3000);
    REQUIRE(w.atOther.size() == 1);
    CHECK(w.atOther[0].text == "forwarded");
    CHECK(w.status.smsTxGeneration == 1);

    w.status.pttLocked = 0;
    w.run(6000);
    CHECK(w.atOther.size() == (1 + later));
    dmrNet_close();
    state.settings.meshRelay = 0;
}
