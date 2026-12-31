/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAR_STATION_H
#define FAR_STATION_H

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <pthread.h>
#include <string>
#include <vector>

#include "core/fs.h"
#include "core/http_server.h"
#include "core/inet.h"
#include "core/net_address.h"
#include "core/net_socket.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/state.h"
#include "core/tcp.h"
#include "interfaces/nvmem.h"

#include "air_channel.hpp"

/**
 * What the radio's own connections talk to: a DNS server and the TCP and web
 * server code of the firmware at the address of another station, at the other
 * end of a channel that loses packets, or of a cable that does.
 */
class FarStation
{
public:
    static constexpr uint32_t OWN = 2308093;
    static constexpr uint32_t ID = 2308094;
    static constexpr uint16_t PORT_LINES = 23; ///< To onData.
    using Bytes = std::vector<uint8_t>;

    /**
     * @param byAir: over AirChannel, else on the cable.
     * @param percent: packets lost, both ways.
     */
    FarStation(const bool byAir, const uint32_t percent)
        : isAir(byAir), loss(percent)
    {
        // Of its own, never the emulator's files
        static bool opened = false;
        if (!opened) {
            char dir[] = "/tmp/far_station_XXXXXX";
            REQUIRE(mkdtemp(dir) != nullptr);
            setenv("XDG_STATE_HOME", dir, 1);
            nvm_init();
            if (!fs_isMounted()) {
                fs_format();
                fs_mount();
            }
            REQUIRE(fs_isMounted());
            opened = true;
        }

        current = this;
        memset(&state.settings, 0, sizeof(state.settings));
        state.settings.dmr_id = OWN;
        state.settings.netAirShare = SCRIPT_TX_50_PERCENT;
        state.settings.netAirTime = SCRIPT_TX_10S;
        state.channel.mode = byAir ? OPMODE_DMR : OPMODE_FM;
        state.channel.rx_only = false;
        state.txDisable = false;
        AirChannel::jammed = false;
        AirChannel::transmitting = false;
        AirChannel::now += 600000;
        dice() = 7;
        channel.loss = percent;
        channel.heard = [this](const struct dmrDataPacket &pkt) {
            REQUIRE(pkt.dst == ID);
            packet(Bytes(pkt.data, pkt.data + pkt.len));
        };

        static const uint8_t mac[] = { 2, 0, 0, 0, 0, 1 };
        if (!byAir)
            REQUIRE(netbridge_start(OWN, mac) == 0);
        ip = byAir ? NETCARD_IP(ID) : netAddress_pc();
        tcp_init(&tcp, ip, random, service, byAir ? &tcp_air : &tcp_cable,
                 conns, TCP_CONNS);
        httpServer_init(&http, random, ip, byAir);
        run(100);
    }

    ~FarStation()
    {
        netSocket_close();
        run(20000);
        if (!isAir)
            netbridge_stop();
        netAir_run(AirChannel::now);
        current = nullptr;
    }

    void run(const uint32_t ms)
    {
        for (uint32_t i = 0; i < ms; i += AirChannel::STEP_MS)
            step();
    }

    /// Run until something is so, or for a time.
    bool until(const std::function<bool()> &isSo, const uint32_t ms)
    {
        for (uint32_t i = 0; (i < ms) && !isSo(); i += AirChannel::STEP_MS)
            step();
        return isSo();
    }

    void step()
    {
        channel.step();
        if (!isAir)
            cable();
        serve();

        quietFor = channel.busy() ? 0 : (quietFor + AirChannel::STEP_MS);
        if (!waiting.empty() && isAir && (quietFor >= 400)
            && channel.send(waiting.front()))
            waiting.pop_front();
        if (!waiting.empty() && !isAir) {
            const struct dmrDataPacket pkt = waiting.front();
            waiting.pop_front();
            if (!isLost())
                deliver(pkt);
        }
    }

    bool byAir() const
    {
        return isAir;
    }

    static bool quiet()
    {
        return (current == nullptr) || !current->channel.busy();
    }

    /// Send text to who is connected to PORT_LINES.
    void say(const std::string &text)
    {
        toSend += text;
    }

    AirChannel channel;
    struct tcpServer tcp;
    struct tcpConn conns[TCP_CONNS];
    struct httpServer http;
    std::map<std::string, uint32_t> names; ///< Of the DNS server.
    std::function<void(const std::string &)> onData = [](const std::string &) {
    };
    /// Instead of the web server: gives the answer to a request, and closes.
    std::function<std::string(const std::string &)> web;
    uint32_t ip;
    uint32_t questions = 0; ///< To the DNS server.
    uint32_t packets = 0;   ///< Of the radio, that got here.
    uint32_t dripMs = 0;    ///< Of web: between two pieces of 16 bytes.
    bool hangUp = false;    ///< Close PORT_LINES.
    bool silent = false;    ///< Nobody there.

private:
    static uint32_t random()
    {
        dice() = (dice() * 1103515245U) + 12345U;
        return dice() ^ (dice() >> 16);
    }

    /// The same for every station, whatever test ran before.
    static uint32_t &dice()
    {
        static uint32_t x = 7;
        return x;
    }

    static uint8_t service(const uint16_t port)
    {
        if (port == 7)
            return TCP_ECHO;
        return ((port == 80) || (port == PORT_LINES)) ? TCP_APP : TCP_REFUSE;
    }

    bool isLost()
    {
        return (random() % 100) < loss;
    }

    static uint32_t get(const uint8_t *p, int bytes)
    {
        uint32_t value = 0;
        while (bytes-- > 0)
            value = (value << 8) | *p++;
        return value;
    }

    static void put(uint8_t *p, const uint32_t value, int bytes)
    {
        while (bytes-- > 0)
            *p++ = value >> (8 * bytes);
    }

    static uint16_t sum(const Bytes &pkt)
    {
        uint8_t rest[4] = { 0, pkt[9], 0, 0 };
        put(rest + 2, pkt.size() - 20, 2);
        return inet_fold(inet_sum(inet_sum(inet_sum(0, &pkt[12], 8), rest, 4),
                                  &pkt[20], pkt.size() - 20));
    }

    void queue(const uint8_t protocol, const uint32_t to, const uint8_t *data,
               const size_t len)
    {
        struct dmrDataPacket pkt = {};
        pkt.src = ID;
        pkt.dst = to & 0xFFFFFF;
        pkt.len = 20 + len;
        pkt.sap = DMR_SAP_IP;
        pkt.data[0] = 0x45;
        put(pkt.data + 2, pkt.len, 2);
        pkt.data[8] = 64;
        pkt.data[9] = protocol;
        put(pkt.data + 12, ip, 4);
        put(pkt.data + 16, to, 4);
        put(pkt.data + 10, inet_checksum(pkt.data, 20), 2);
        memcpy(pkt.data + 20, data, len);
        if (waiting.size() < 6)
            waiting.push_back(pkt);
    }

    /// On the cable, to the radio.
    void deliver(const struct dmrDataPacket &pkt)
    {
        const uint8_t *p = pkt.data + 20;
        if (pkt.data[9] == 6)
            netSocket_tcp(ip, p, pkt.len - 20, AirChannel::now);
        else
            netSocket_udp(ip, get(p, 2), get(p + 2, 2), p + 8, pkt.len - 28);
    }

    /// On the cable, from the radio: the IP header is netbridge.c's.
    void cable()
    {
        uint8_t out[TCP_SEGMENT_MAX];
        struct netSocketPacket to;
        const size_t len = netSocket_poll(NET_LINK_USB, AirChannel::now, out,
                                          &to);
        if ((len == 0) || isLost())
            return;
        REQUIRE(to.dst == ip);
        if (to.udp)
            datagram(netAddress_radio(), to.srcPort, to.dstPort,
                     Bytes(out, out + len));
        else
            segment(netAddress_radio(), out, len);
    }

    void packet(const Bytes &pkt)
    {
        packets++;
        REQUIRE(get(&pkt[2], 2) == pkt.size());
        REQUIRE(inet_checksum(pkt.data(), 20) == 0);
        REQUIRE(sum(pkt) == 0);
        const uint32_t from = get(&pkt[12], 4);
        if (pkt[9] == 17)
            datagram(from, get(&pkt[20], 2), get(&pkt[22], 2),
                     Bytes(pkt.begin() + 28, pkt.end()));
        else
            segment(from, &pkt[20], pkt.size() - 20);
    }

    void segment(const uint32_t from, const uint8_t *data, const size_t len)
    {
        uint8_t out[TCP_SEGMENT_MAX];
        if (silent)
            return;
        const size_t n = tcp_input(&tcp, from, data, len, AirChannel::now, out);
        if (n > 0)
            queue(6, from, out, n);
    }

    void datagram(const uint32_t from, const uint16_t srcPort,
                  const uint16_t port, Bytes data)
    {
        if (silent)
            return;
        if (port == 53)
            data = resolve(data);
        Bytes udp(8);
        put(&udp[0], port, 2);
        put(&udp[2], srcPort, 2);
        put(&udp[4], 8 + data.size(), 2);
        udp.insert(udp.end(), data.begin(), data.end());
        queue(17, from, udp.data(), udp.size());
    }

    Bytes resolve(Bytes msg)
    {
        std::string name;
        questions++;
        for (size_t i = 12; msg[i] != 0; i += msg[i] + 1)
            name += (name.empty() ? "" : ".")
                  + std::string(&msg[i + 1], &msg[i + 1] + msg[i]);
        msg[2] = 0x81;
        const auto found = names.find(name);
        if (found == names.end()) {
            msg[3] = 3;
            return msg;
        }
        msg[7] = 1;
        const uint8_t record[] = { 0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4 };
        msg.insert(msg.end(), record, record + sizeof(record));
        msg.resize(msg.size() + 4);
        put(&msg[msg.size() - 4], found->second, 4);
        return msg;
    }

    void serveLines(struct tcpConn *c, const size_t index)
    {
        if (c->fresh && (c->state != TCP_SYN_RECEIVED)) {
            c->fresh = false;
            tcp_setInbox(c, inbox[index], TCP_BLOCK);
        }
        if (c->in == nullptr)
            return;
        const size_t len = tcp_received(c);
        if (len > 0) {
            onData(std::string((char *)c->in, len));
            tcp_consume(c, len);
        }
        if (tcp_canSend(c) && (hangUp || c->peerDone)) {
            tcp_send(c, 0, true);
        } else if (tcp_canSend(c) && !toSend.empty()) {
            const size_t part = std::min<size_t>(toSend.size(), TCP_BLOCK);
            memcpy(c->buf, toSend.data(), part);
            toSend.erase(0, part);
            tcp_send(c, part, false);
        }
    }

    void serveWeb(struct tcpConn *c, const size_t index)
    {
        if (c->fresh && (c->state != TCP_SYN_RECEIVED)) {
            c->fresh = false;
            request[index].clear();
            answer[index].clear();
        }
        if (!c->sending && (tcp_received(c) > 0)) {
            request[index].append((char *)c->buf, tcp_received(c));
            tcp_consume(c, tcp_received(c));
            if (request[index].find("\r\n\r\n") != std::string::npos) {
                answer[index] = web(request[index]);
                tcp_startSending(c);
            }
        }
        if (tcp_canSend(c) && ((AirChannel::now - dripped) >= dripMs)) {
            const size_t part = std::min<size_t>(answer[index].size(),
                                                 dripMs ? 16 : TCP_BLOCK);
            dripped = AirChannel::now;
            memcpy(c->buf, answer[index].data(), part);
            answer[index].erase(0, part);
            tcp_send(c, part, answer[index].empty());
        }
    }

    void serve()
    {
        uint8_t out[TCP_SEGMENT_MAX];
        uint32_t to;

        for (size_t i = 0; i < TCP_CONNS; i++) {
            struct tcpConn *c = &conns[i];
            if (c->state == TCP_FREE)
                httpServer_drop(&http, i);
            else if (c->port == PORT_LINES)
                serveLines(c, i);
            else if ((c->port == 80) && web)
                serveWeb(c, i);
            else if (c->port == 80)
                httpServer_run(&http, i, c, &mutex, AirChannel::now);
        }
        if (!waiting.empty())
            return;
        const size_t len = tcp_poll(&tcp, AirChannel::now, out, &to);
        if (len > 0)
            queue(6, to, out, len);
    }

    static FarStation *current;
    uint32_t dripped = 0;
    const bool isAir;
    const uint32_t loss;
    uint32_t quietFor = 0;
    std::deque<struct dmrDataPacket> waiting;
    std::string toSend;
    std::string request[TCP_CONNS];
    std::string answer[TCP_CONNS];
    uint8_t inbox[TCP_CONNS][TCP_BLOCK];
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
};

FarStation *FarStation::current = nullptr;

extern "C" bool __wrap_rtx_channelQuiet()
{
    return FarStation::quiet();
}

#endif // FAR_STATION_H
