/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/net_socket.h"
#include "core/dmr_net.h"
#include "core/dns.h"
#include "core/memory_profiling.h"
#include "core/net_address.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/state.h"
#include "core/tcp.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define LOCAL_PORT_FIRST 0xC000 ///< Ports for clients, RFC 6335.
#define LOCAL_PORT_MASK 0x3FFF
#define FREE_HEAP_MIN 15360     ///< By radio its packets take some more.
#define DNS_TRIES 4
#define DNS_CABLE_MS 2000
#define DNS_AIR_MS 10000
#define DECIMAL 10

/**
 * The socket.
 */
struct netSocket {
    struct tcpServer tcp;
    struct tcpConn conn; ///< With UDP only its buffers and its ports.
    uint32_t askedAt;    ///< Last question to the DNS server.
    uint32_t dnsIp;
    int16_t error;
    uint16_t dnsId;
    uint16_t dnsPort; ///< Own port of the questions.
    uint16_t port;    ///< Port of the other end.
    uint8_t dnsTries;
    uint8_t link;     ///< enum netLink.
    uint8_t kind;     ///< enum netSocketKind.
    uint8_t state;    ///< enum netSocketState.
    bool dialled;     ///< The connection wanted was started.
    bool known;       ///< ip is the address of host.
    bool limited;
    bool closing;     ///< Only a reset is still to be sent.
    uint32_t ip;
    freq_t freq;      ///< Where the user asked for the connection.
    char host[NET_SOCKET_HOST_MAX + 1];
    uint8_t in[TCP_BLOCK];
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct netSocket *sock; ///< Under the mutex.

static uint8_t refuseAll(const uint16_t port)
{
    (void)port;
    return TCP_REFUSE;
}

/*
 * Addresses
 */

/*
 * The address as it is on the link, or why it cannot be reached from there.
 */
static int reach(const uint8_t link, uint32_t *ip)
{
    const uint32_t id = netAddress_toId(*ip);
    const uint8_t first = *ip >> 24;

    if (link == NET_LINK_AIR) {
        if ((id == 0) || (id == state.settings.dmr_id))
            return -EHOSTUNREACH;
        *ip = NETCARD_IP(id);
        return 0;
    }

    // Other stations are reached by radio, not by the PC's way
    const bool isStation = (id != 0) && (*ip != netAddress_pc());
    if (isStation || (*ip == netAddress_radio()) || (first == 0)
        || (first == 127) || (first >= 224))
        return -EHOSTUNREACH;
    return 0;
}

/*
 * Read an address or a DMR ID.
 *
 * @return 0, -ENOENT if it can only be a name, or as reach().
 */
static int readAddress(const uint8_t link, const char *host, uint32_t *ip)
{
    const char *rest = netAddress_read(host, ip);

    if ((rest != NULL) && (*rest == '\0'))
        return reach(link, ip);

    if (host[strspn(host, "0123456789")] != '\0')
        return -ENOENT;
    const unsigned long id = strtoul(host, NULL, DECIMAL);
    if ((id == 0) || (id > NETCARD_ID_MAX))
        return -EINVAL;
    if ((link != NET_LINK_AIR) || (id == state.settings.dmr_id))
        return -EHOSTUNREACH;

    *ip = NETCARD_IP(id);
    return 0;
}

static int findServer(const uint8_t link, uint32_t *ip)
{
    if (state.settings.netDns[0] != '\0')
        return readAddress(link, state.settings.netDns, ip);
    if (link == NET_LINK_AIR)
        return -EDESTADDRREQ;

    *ip = netAddress_pc();
    return 0;
}

/*
 * The user's side
 */

/*
 * Under the mutex: the socket for the user, NULL if there is none.
 */
static struct netSocket *user(void)
{
    return ((sock != NULL) && (sock->closing == false)) ? sock : NULL;
}

int netSocket_open(const uint8_t link)
{
    const bool air = (link == NET_LINK_AIR);

    if (netbridge_active() == air)
        return -ENETDOWN;
    if (air) {
        const int ret = dmrNet_check();
        if (ret != 0)
            return ret;
        // 0 on a computer, where nobody counts
        if ((getHeapSize() != 0) && (getCurrentFreeHeap() < FREE_HEAP_MIN))
            return -ENOMEM;
    }

    struct netSocket *fresh = (struct netSocket *)calloc(1, sizeof(*fresh));
    if (fresh == NULL)
        return -ENOMEM;
    fresh->link = link;
    tcp_init(&fresh->tcp,
             air ? NETCARD_IP(state.settings.dmr_id) : netAddress_radio(),
             netServices_random, refuseAll,
             air ? &tcp_airClient : &tcp_cableClient, &fresh->conn, 1);

    struct netSocket *old = NULL;
    int ret = -EBUSY;
    pthread_mutex_lock(&mutex);
    if (user() == NULL) {
        old = sock;
        sock = fresh;
        ret = 0;
    }
    pthread_mutex_unlock(&mutex);
    free((ret == 0) ? old : fresh);
    if (ret != 0)
        return ret;

    // On the cable the bridge has read them
    if (air) {
        netAddress_set(state.settings.netAddress, state.settings.netIp,
                       state.settings.dmr_id);
        netServices_readHosts();
    }
    return 0;
}

void netSocket_close(void)
{
    struct netSocket *old = NULL;

    pthread_mutex_lock(&mutex);
    if (user() != NULL) {
        tcp_reset(&sock->conn);
        sock->closing = true;
        if ((sock->kind != NET_SOCKET_TCP) || (sock->conn.state == TCP_FREE)) {
            old = sock;
            sock = NULL;
        }
    }
    pthread_mutex_unlock(&mutex);
    free(old);
}

int netSocket_connect(const char *host, const uint16_t port, const uint8_t kind)
{
    uint8_t query[DNS_QUERY_MAX];
    uint32_t ip = 0;
    uint32_t server = 0;

    pthread_mutex_lock(&mutex);
    struct netSocket *s = user();
    const uint8_t link = (s != NULL) ? s->link : NET_LINK_NONE;
    const bool known = (s != NULL) && s->known && (strcmp(s->host, host) == 0);
    pthread_mutex_unlock(&mutex);
    if (link == NET_LINK_NONE)
        return -EBADF;
    if ((host[0] == '\0') || (port == 0)
        || (strlen(host) > NET_SOCKET_HOST_MAX))
        return -EINVAL;

    int ret = readAddress(link, host, &ip);
    const bool isName = (ret == -ENOENT);
    if (isName) {
        if (dns_query(query, 0, host) == 0)
            return -EINVAL;
        ret = known ? 0 : findServer(link, &server);
    }
    if (ret != 0)
        return ret;

    const uint32_t random = netServices_random();
    pthread_mutex_lock(&mutex);
    s = user();
    if (s != NULL) {
        tcp_reset(&s->conn);
        s->kind = kind;
        s->port = port;
        s->freq = rtx_getTxFrequency();
        s->dialled = false;
        s->error = 0;
        s->limited = false;
        s->dnsIp = server;
        s->dnsId = random & UINT16_MAX;
        s->dnsPort = LOCAL_PORT_FIRST | ((random >> 16) & LOCAL_PORT_MASK);
        s->dnsTries = 0;
        if (isName == false)
            s->ip = ip;
        s->state = (isName && !known) ? NET_SOCKET_RESOLVING :
                                        NET_SOCKET_CONNECTING;
        s->known = (s->state == NET_SOCKET_CONNECTING);
        memcpy(s->host, host, strlen(host) + 1);
    }
    pthread_mutex_unlock(&mutex);

    return (s != NULL) ? 0 : -EBADF;
}

void netSocket_disconnect(void)
{
    pthread_mutex_lock(&mutex);
    if (user() != NULL) {
        tcp_reset(&sock->conn);
        sock->conn.inLen = 0;
        sock->conn.len = 0;
        sock->state = NET_SOCKET_IDLE;
    }
    pthread_mutex_unlock(&mutex);
}

static bool canWrite(const struct netSocket *s)
{
    if (s->state != NET_SOCKET_OPEN)
        return false;

    return (s->kind == NET_SOCKET_UDP) ? (s->conn.len == 0) :
                                         tcp_canSend(&s->conn);
}

int netSocket_write(const void *data, const size_t len)
{
    const size_t part = (len < TCP_BLOCK) ? len : TCP_BLOCK;
    int ret = -ENOTCONN;

    pthread_mutex_lock(&mutex);
    if ((user() != NULL) && (sock->state == NET_SOCKET_OPEN)) {
        ret = 0;
        if (canWrite(sock) && (part > 0)) {
            memcpy(sock->conn.buf, data, part);
            sock->conn.len = part;
            ret = part;
        }
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

size_t netSocket_read(void *buf, const size_t size)
{
    size_t len = 0;

    pthread_mutex_lock(&mutex);
    if (user() != NULL) {
        len = tcp_received(&sock->conn);
        if (len > size)
            len = size;
        if (len > 0) {
            memcpy(buf, sock->in, len);
            tcp_consume(&sock->conn, len);
        }
    }
    pthread_mutex_unlock(&mutex);

    return len;
}

void netSocket_status(struct netSocketStatus *status)
{
    memset(status, 0x00, sizeof(*status));
    pthread_mutex_lock(&mutex);
    if (user() != NULL) {
        status->ip = sock->known ? sock->ip : 0;
        status->error = sock->error;
        status->state = sock->state;
        status->link = sock->link;
        status->canWrite = canWrite(sock);
        status->unread = tcp_received(&sock->conn) > 0;
        status->limited = sock->limited;
    }
    pthread_mutex_unlock(&mutex);
}

const char *netSocket_problem(const int error)
{
    static const struct {
        int error;
        const char *text;
    } problems[] = {
        { -ENOTSUP, "Needs DMR or M17" },
        { -EADDRNOTAVAIL, "Set the DMR ID" },
        { -EPERM, "TX is off here" },
        { -EACCES, "Off in the settings" },
        { -ENOMEM, "No memory" },
        { -EBUSY, "In use already" },
        { -ENETDOWN, "No network" },
        { -EINVAL, "Not an address" },
        { -EHOSTUNREACH, "Not on this way" },
        { -EDESTADDRREQ, "No DNS server set" },
        { -ENOENT, "No such name" },
        { -EIO, "DNS server failed" },
        { -EAGAIN, "No DNS answer" },
        { -ECONNREFUSED, "Refused" },
        { -ECONNRESET, "Broken off" },
        { -ETIMEDOUT, "No answer" },
    };

    for (size_t i = 0; i < ARRAY_SIZE(problems); i++) {
        if (problems[i].error == error)
            return problems[i].text;
    }

    return "It failed";
}

/*
 * The link's side, under the mutex
 */

static void fail(struct netSocket *s, const int error)
{
    s->state = NET_SOCKET_FAILED;
    s->error = error;
}

/*
 * Follow the state of the TCP connection.
 */
static void follow(struct netSocket *s)
{
    const struct tcpConn *c = &s->conn;

    if ((s->kind != NET_SOCKET_TCP) || !s->dialled || s->closing
        || (s->state < NET_SOCKET_CONNECTING) || (s->state > NET_SOCKET_DONE))
        return;

    if (c->state != TCP_FREE) {
        if (c->peerDone)
            s->state = NET_SOCKET_DONE;
        else if (c->state != TCP_SYN_SENT)
            s->state = NET_SOCKET_OPEN;
        return;
    }

    const bool wasOpen = (s->state != NET_SOCKET_CONNECTING);
    if (c->ended == TCP_END_RESET)
        fail(s, wasOpen ? -ECONNRESET : -ECONNREFUSED);
    else if ((c->ended == TCP_END_TIMEOUT) && (s->state != NET_SOCKET_DONE))
        fail(s, -ETIMEDOUT);
    else
        s->state = NET_SOCKET_DONE;
}

static size_t askName(struct netSocket *s, const uint32_t now, uint8_t *out,
                      struct netSocketPacket *packet)
{
    const uint32_t wait = (s->link == NET_LINK_AIR) ? DNS_AIR_MS : DNS_CABLE_MS;

    if ((s->dnsTries > 0) && ((now - s->askedAt) < wait))
        return 0;
    if (s->dnsTries == DNS_TRIES) {
        fail(s, -EAGAIN);
        return 0;
    }

    s->dnsTries++;
    s->askedAt = now;
    packet->udp = true;
    packet->dst = s->dnsIp;
    packet->srcPort = s->dnsPort;
    packet->dstPort = DNS_PORT;
    return dns_query(out, s->dnsId, s->host);
}

/*
 * The address is known, and the last connection has been told that it ends.
 */
static void dial(struct netSocket *s, const uint32_t now)
{
    struct tcpConn *c = &s->conn;
    const uint16_t port = LOCAL_PORT_FIRST
                        | (netServices_random() & LOCAL_PORT_MASK);

    tcp_connect(&s->tcp, c, s->ip, s->port, port, now);
    tcp_setInbox(c, s->in, sizeof(s->in));
    s->dialled = true;
    if (s->kind == NET_SOCKET_UDP) {
        // Nobody has to agree
        c->state = TCP_FREE;
        s->state = NET_SOCKET_OPEN;
    }
}

static size_t pollDatagram(struct netSocket *s, uint8_t *out,
                           struct netSocketPacket *packet)
{
    struct tcpConn *c = &s->conn;
    const size_t len = c->len;

    memcpy(out, c->buf, len);
    c->len = 0;
    packet->udp = true;
    packet->dst = c->peerIp;
    packet->srcPort = c->port;
    packet->dstPort = c->peerPort;
    return len;
}

static size_t pollStream(struct netSocket *s, const uint32_t now, uint8_t *out,
                         struct netSocketPacket *packet)
{
    // The other side says no more: then neither do we
    if (s->conn.peerDone && tcp_canSend(&s->conn))
        tcp_send(&s->conn, 0, true);

    packet->udp = false;
    const size_t len = tcp_poll(&s->tcp, now, out, &packet->dst);
    follow(s);
    return len;
}

static size_t pollSocket(struct netSocket *s, const uint32_t now, uint8_t *out,
                         struct netSocketPacket *packet)
{
    if (s->conn.state == TCP_RESETTING)
        return pollStream(s, now, out, packet);
    if (s->state == NET_SOCKET_RESOLVING)
        return askName(s, now, out, packet);

    if ((s->state == NET_SOCKET_CONNECTING) && !s->dialled
        && (s->conn.state == TCP_FREE))
        dial(s, now);
    if ((s->kind == NET_SOCKET_UDP) && s->dialled)
        return pollDatagram(s, out, packet);

    return pollStream(s, now, out, packet);
}

bool netSocket_uses(const uint8_t link)
{
    pthread_mutex_lock(&mutex);
    const bool uses = (sock != NULL) && (sock->link == link);
    pthread_mutex_unlock(&mutex);

    return uses;
}

size_t netSocket_poll(const uint8_t link, const uint32_t now, uint8_t *out,
                      struct netSocketPacket *packet)
{
    struct netSocket *old = NULL;
    size_t len = 0;

    if (sock == NULL)
        return 0;

    pthread_mutex_lock(&mutex);
    if ((sock != NULL) && (sock->link == link)) {
        packet->freq = sock->freq;
        len = pollSocket(sock, now, out, packet);
        if (sock->closing && (sock->conn.state == TCP_FREE)) {
            old = sock;
            sock = NULL;
        }
    }
    pthread_mutex_unlock(&mutex);
    free(old);

    return len;
}

static uint16_t getPort(const uint8_t *p)
{
    return (p[0] << 8) | p[1];
}

bool netSocket_tcp(const uint32_t srcIp, const uint8_t *seg, const size_t len,
                   const uint32_t now)
{
    uint8_t reset[TCP_HEADER];
    bool ours = false;

    if ((sock == NULL) || (len < TCP_HEADER))
        return false;

    pthread_mutex_lock(&mutex);
    if ((sock != NULL) && (sock->kind == NET_SOCKET_TCP)) {
        const struct tcpConn *c = &sock->conn;
        ours = (c->state != TCP_FREE) && (c->peerIp == srcIp)
            && (c->peerPort == getPort(seg)) && (c->port == getPort(seg + 2));
        // A reset would be for an old connection, which has another port
        if (ours) {
            tcp_input(&sock->tcp, srcIp, seg, len, now, reset);
            follow(sock);
        }
    }
    pthread_mutex_unlock(&mutex);

    return ours;
}

static void takeName(struct netSocket *s, const uint8_t *data, const size_t len)
{
    uint32_t ip;
    int ret = dns_answer(data, len, s->dnsId, s->host, &ip);

    if (ret == -EBADMSG)
        return;
    if (ret == 0)
        ret = reach(s->link, &ip);
    if (ret != 0) {
        fail(s, ret);
        return;
    }

    s->ip = ip;
    s->known = true;
    s->state = NET_SOCKET_CONNECTING;
}

bool netSocket_udp(const uint32_t srcIp, const uint16_t srcPort,
                   const uint16_t dstPort, const uint8_t *data,
                   const size_t len)
{
    bool ours = false;

    if (sock == NULL)
        return false;

    pthread_mutex_lock(&mutex);
    struct netSocket *s = user();
    if ((s != NULL) && (s->state == NET_SOCKET_RESOLVING)) {
        ours = (srcIp == s->dnsIp) && (srcPort == DNS_PORT)
            && (dstPort == s->dnsPort);
        if (ours)
            takeName(s, data, len);
    } else if ((s != NULL) && (s->kind == NET_SOCKET_UDP)
               && (s->state == NET_SOCKET_OPEN)) {
        struct tcpConn *c = &s->conn;
        ours = (srcIp == c->peerIp) && (srcPort == c->peerPort)
            && (dstPort == c->port);
        // One that does not fit is lost whole, as on a full network
        if (ours && (len <= (size_t)(c->inSize - c->inLen))) {
            memcpy(c->in + c->inLen, data, len);
            c->inLen += len;
        }
    }
    pthread_mutex_unlock(&mutex);

    return ours;
}

void netSocket_pause(const uint32_t ms)
{
    pthread_mutex_lock(&mutex);
    if (sock != NULL) {
        tcp_pause(&sock->tcp, ms);
        sock->askedAt += ms;
    }
    pthread_mutex_unlock(&mutex);
}

void netSocket_limited(const bool limited)
{
    pthread_mutex_lock(&mutex);
    if (sock != NULL)
        sock->limited = limited;
    pthread_mutex_unlock(&mutex);
}

void netSocket_linkDown(const uint8_t link, const int error)
{
    struct netSocket *old = NULL;

    if (sock == NULL)
        return;

    pthread_mutex_lock(&mutex);
    if ((sock != NULL) && (sock->link == link)) {
        tcp_abort(&sock->conn);
        if (sock->closing) {
            old = sock;
            sock = NULL;
        } else if ((sock->state != NET_SOCKET_IDLE)
                   && (sock->state != NET_SOCKET_FAILED)) {
            fail(sock, error);
        }
    }
    pthread_mutex_unlock(&mutex);
    free(old);
}
