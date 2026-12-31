/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_CLIENT_H
#define NET_CLIENT_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "core/inet.h"
#include "core/net_air.h"
#include "core/net_services.h"
#include "core/netcard.h"
#include "core/tcp.h"

/**
 * A computer that opens TCP connections to the services of the radio, for
 * their tests: it answers as a kernel does, but loses nothing.
 */
class NetClient
{
public:
    static constexpr uint32_t PC = 0x0C23373C;

    explicit NetClient(const uint16_t port, const uint8_t link = NET_LINK_USB)
        : link(link), port(port), srcPort(nextPort++)
    {
        clients.push_back(this);
        send(SYN, "");
        pump();
    }

    ~NetClient()
    {
        clients.erase(std::find(clients.begin(), clients.end(), this));
    }

    NetClient(const NetClient &) = delete;
    NetClient &operator=(const NetClient &) = delete;

    /// Send data, in segments of a size.
    void write(const std::string &data, const size_t piece = 440)
    {
        const uint32_t start = seq;

        // What did not fit in the window goes again
        for (int tries = 0; !closed && (tries < 100000); tries++) {
            const size_t done = acked - start;
            if (done >= data.size())
                break;
            seq = acked;
            send(ACK, data.substr(done, piece));
            now += 1;
            pump();
        }
    }

    /// Close our side.
    void close()
    {
        send(ACK | FIN, "");
        pump();
    }

    /// Let the time run until the radio closes, or for a time.
    void wait(const uint32_t ms = 20000)
    {
        for (uint32_t i = 0; (i < ms) && !closed; i += 5) {
            now += 5;
            pump();
        }
    }

    static uint32_t &clock()
    {
        return now;
    }

    static uint8_t links; ///< Networks that are there, enum netLink.
    std::string received;
    bool connected = false;
    bool closed = false; ///< By the radio.
    bool reset = false;

private:
    enum Flag : uint8_t { FIN = 1, SYN = 2, RST = 4, ACK = 16 };

    static void put(std::vector<uint8_t> &to, const uint32_t value, int bytes)
    {
        while (bytes-- > 0)
            to.push_back(value >> (8 * bytes));
    }

    static uint32_t get(const uint8_t *p)
    {
        return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
    }

    void send(const uint8_t flags, const std::string &data)
    {
        std::vector<uint8_t> s;
        put(s, srcPort, 2);
        put(s, port, 2);
        put(s, seq, 4);
        put(s, ack, 4);
        put(s, 0x5000 | flags, 2);
        put(s, 60000, 2);
        put(s, 0, 4);
        s.insert(s.end(), data.begin(), data.end());

        std::vector<uint8_t> pseudo;
        put(pseudo, PC, 4);
        put(pseudo,
            (link == NET_LINK_AIR) ? NETCARD_IP(netAir_id()) : NETCARD_RADIO_IP,
            4);
        put(pseudo, 6, 2);
        put(pseudo, s.size(), 2);
        const uint16_t sum = inet_fold(
            inet_sum(inet_sum(0, pseudo.data(), 12), s.data(), s.size()));
        s[16] = sum >> 8;
        s[17] = sum;
        seq += data.size() + ((flags & (SYN | FIN)) ? 1 : 0);

        uint8_t out[TCP_SEGMENT_MAX];
        const size_t len = netServices_tcp(link, PC, s.data(), s.size(), now,
                                           out);
        if (len > 0)
            take(out, len);
    }

    void take(const uint8_t *seg, const size_t len)
    {
        const uint8_t flags = seg[13];
        const size_t header = (seg[12] >> 4) * 4;

        if (((flags & ACK) != 0) && ((int32_t)(get(seg + 8) - acked) > 0))
            acked = get(seg + 8);

        if ((((seg[2] << 8) | seg[3]) != srcPort))
            return;
        if ((flags & RST) != 0) {
            reset = true;
            closed = true;
            return;
        }
        if ((flags & SYN) != 0) {
            ack = get(seg + 4) + 1;
            connected = true;
            send(ACK, "");
            return;
        }
        if (get(seg + 4) != ack)
            return;
        received.append((const char *)seg + header, len - header);
        ack += len - header;
        if ((flags & FIN) != 0) {
            ack++;
            closed = true;
        }
        if ((len > header) || ((flags & FIN) != 0))
            send(ACK, "");
    }

    void pump()
    {
        uint8_t out[TCP_SEGMENT_MAX];
        uint32_t dst;
        size_t len;

        netServices_run(links, now);
        for (const uint8_t from : { NET_LINK_USB, NET_LINK_AIR }) {
            while ((len = netServices_poll(from, now, out, &dst)) != 0)
                deliver(out, len);
        }
    }

    /// To the client it is for: there may be several at a time.
    static void deliver(const uint8_t *seg, const size_t len)
    {
        for (NetClient *client : clients) {
            if (((seg[2] << 8) | seg[3]) == client->srcPort) {
                client->take(seg, len);
                return;
            }
        }
    }

    static std::vector<NetClient *> clients;
    static uint16_t nextPort;
    static uint32_t now;
    const uint8_t link;
    uint16_t port;
    uint16_t srcPort;
    uint32_t seq = 1000;
    uint32_t ack = 0;
    uint32_t acked = 1000; ///< What the radio has of ours.
};

std::vector<NetClient *> NetClient::clients;
uint16_t NetClient::nextPort = 40000;
uint32_t NetClient::now = 1;
uint8_t NetClient::links = NET_LINK_USB;

#endif // NET_CLIENT_H
