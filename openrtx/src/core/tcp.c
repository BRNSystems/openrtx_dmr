/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tcp.h"
#include "core/inet.h"

#include <string.h>

#define IP_TCP 6
#define MSS_DEFAULT 536 ///< Without the option, RFC 9293, 3.7.1.
#define MSS_MIN 64      ///< Smaller ones only make work.
#define MSS_OPTION_BYTES 4
#define SPLIT_BYTES (TCP_BLOCK / 2)
#define WINDOW_STEP (TCP_BLOCK / 2) ///< Told when it opens by this much.

/// Header flags, RFC 9293, 3.1.
enum tcpFlag {
    FLAG_FIN = 0x01,
    FLAG_SYN = 0x02,
    FLAG_RST = 0x04,
    FLAG_PSH = 0x08,
    FLAG_ACK = 0x10,
};

/// Options, RFC 9293, 3.2.
enum tcpOption {
    OPTION_END = 0,
    OPTION_NOP = 1,
    OPTION_MSS = 2,
};

/**
 * A segment received.
 */
struct segment {
    const uint8_t *data;
    size_t len;
    uint32_t seq;
    uint32_t ack;
    uint16_t srcPort;
    uint16_t dstPort;
    uint16_t window;
    uint16_t mss;
    uint8_t flags;
};

const struct tcpLink tcp_cable = {
    .retryFirst = 1000, // RFC 6298, 2.1
    .retryMin = 1000,
    .retryMax = 8000,
    .silence = 30000,
    .closing = 5000,
    .timeWait = 2000,
    .early = 1000,
    .ackDelay = 0,
    .tries = 6,
    .slow = false,
};

const struct tcpLink tcp_air = {
    .retryFirst = 10000,
    .retryMin = 4000,
    .retryMax = 60000,
    .silence = 300000,
    .closing = 60000,
    .timeWait = 30000,
    .early = 30000,
    .ackDelay = 400, // Below the 500 ms of RFC 1122, 4.2.3.2
    .tries = 6,
    .slow = true,
};

const struct tcpLink tcp_cableClient = {
    .retryFirst = 1000,
    .retryMin = 1000,
    .retryMax = 8000,
    .silence = 0,
    .closing = 5000,
    .timeWait = 0, // The port is not used again soon
    .early = 0,
    .ackDelay = 20, // One poll of the user interface, for an answer
    .tries = 5,
    .slow = false,
};

const struct tcpLink tcp_airClient = {
    .retryFirst = 8000, // 0.6 s there and back, and two waits for the channel
    .retryMin = 4000,
    .retryMax = 40000,
    .silence = 0,
    .closing = 30000,
    .timeWait = 0,
    .early = 0,
    .ackDelay = 400,
    .tries = 4,
    .slow = true,
};

static uint16_t getBe16(const uint8_t *p)
{
    return (p[0] << 8) | p[1];
}

static uint32_t getBe32(const uint8_t *p)
{
    return ((uint32_t)getBe16(p) << 16) | getBe16(p + 2);
}

static void putBe16(uint8_t *p, const uint16_t value)
{
    p[0] = value >> 8;
    p[1] = value & 0xFF;
}

static void putBe32(uint8_t *p, const uint32_t value)
{
    putBe16(p, value >> 16);
    putBe16(p + 2, value & 0xFFFF);
}

/*
 * Sequence numbers and ticks wrap round: a is before b.
 */
static bool before(const uint32_t a, const uint32_t b)
{
    return (int32_t)(a - b) < 0;
}

/*
 * Checksum with the pseudo header (RFC 9293, 3.1), which has the addresses
 * in either order the same.
 */
static uint16_t checksum(const uint32_t ipA, const uint32_t ipB,
                         const uint8_t *seg, const size_t len)
{
    uint8_t pseudo[12];

    putBe32(pseudo, ipA);
    putBe32(pseudo + 4, ipB);
    putBe16(pseudo + 8, IP_TCP);
    putBe16(pseudo + 10, len);
    return inet_fold(inet_sum(inet_sum(0, pseudo, sizeof(pseudo)), seg, len));
}

/*
 * Receiving
 */

static uint16_t readMss(const uint8_t *option, const uint8_t *end)
{
    while ((option < end) && (*option != OPTION_END)) {
        if (*option == OPTION_NOP) {
            option++;
            continue;
        }

        const size_t left = end - option;
        if ((left < 2) || (option[1] < 2) || (option[1] > left))
            break;
        if ((option[0] == OPTION_MSS) && (option[1] == MSS_OPTION_BYTES))
            return getBe16(option + 2);
        option += option[1];
    }

    return MSS_DEFAULT;
}

static bool parse(const uint32_t ip, const uint32_t peerIp,
                  const uint8_t *seg, const size_t len, struct segment *out)
{
    if (len < TCP_HEADER)
        return false;

    const size_t header = (seg[12] >> 4) * 4;
    if ((header < TCP_HEADER) || (header > len)
        || (checksum(peerIp, ip, seg, len) != 0))
        return false;

    out->srcPort = getBe16(seg);
    out->dstPort = getBe16(seg + 2);
    out->seq = getBe32(seg + 4);
    out->ack = getBe32(seg + 8);
    out->flags = seg[13];
    out->window = getBe16(seg + 14);
    out->mss = readMss(seg + TCP_HEADER, seg + header);
    out->data = seg + header;
    out->len = len - header;
    return true;
}

/*
 * Reset for a segment no connection takes, RFC 9293, 3.5.2.
 */
static size_t makeReset(const uint32_t ip, const uint32_t peerIp,
                        const struct segment *seg, uint8_t *out)
{
    if ((seg->flags & FLAG_RST) != 0)
        return 0;

    memset(out, 0x00, TCP_HEADER);
    putBe16(out, seg->dstPort);
    putBe16(out + 2, seg->srcPort);
    out[12] = (TCP_HEADER / 4) << 4;
    if ((seg->flags & FLAG_ACK) != 0) {
        putBe32(out + 4, seg->ack);
        out[13] = FLAG_RST;
    } else {
        const uint32_t used = seg->len + ((seg->flags & FLAG_SYN) ? 1 : 0)
                            + ((seg->flags & FLAG_FIN) ? 1 : 0);
        putBe32(out + 8, seg->seq + used);
        out[13] = FLAG_RST | FLAG_ACK;
    }
    putBe16(out + 16, checksum(ip, peerIp, out, TCP_HEADER));

    return TCP_HEADER;
}

static struct tcpConn *findConn(struct tcpServer *s, const uint32_t peerIp,
                                const struct segment *seg)
{
    for (size_t i = 0; i < s->count; i++) {
        struct tcpConn *c = &s->conns[i];
        if ((c->state != TCP_FREE) && (c->peerIp == peerIp)
            && (c->peerPort == seg->srcPort) && (c->port == seg->dstPort))
            return c;
    }

    return NULL;
}

/*
 * How easily a connection gives its place to a new one: 0 not at all.
 */
static uint8_t spare(const struct tcpLink *link, const struct tcpConn *c,
                     const uint32_t now)
{
    if (c->held)
        return 0;

    switch (c->state) {
        case TCP_FREE:
            return 3;
        case TCP_TIME_WAIT:
            return 2;
        case TCP_SYN_RECEIVED:
        case TCP_ESTABLISHED: {
            const bool early = !c->hasReceived && !c->sending;
            return (early && ((now - c->heard) >= link->early)) ? 1 : 0;
        }
        default:
            return 0;
    }
}

static struct tcpConn *findPlace(struct tcpServer *s, const uint32_t now)
{
    struct tcpConn *best = NULL;
    uint8_t most = 0;

    for (size_t i = 0; i < s->count; i++) {
        const uint8_t value = spare(s->link, &s->conns[i], now);
        if (value > most) {
            most = value;
            best = &s->conns[i];
        }
    }

    return best;
}

/*
 * A SYN: without a place it is dropped, and comes again after a second.
 */
static void openConn(struct tcpServer *s, const uint32_t peerIp,
                     const struct segment *seg, const uint8_t service,
                     const uint32_t now)
{
    struct tcpConn *c = findPlace(s, now);
    if (c == NULL)
        return;

    memset(c, 0x00, offsetof(struct tcpConn, buf));
    c->peerIp = peerIp;
    c->peerPort = seg->srcPort;
    c->port = seg->dstPort;
    c->service = service;
    c->blockSeq = s->random();
    c->next = c->blockSeq;
    c->highest = c->blockSeq;
    c->peerNext = seg->seq + 1;
    c->peerEdge = c->peerNext;
    c->peerWindow = seg->window;
    c->mss = (seg->mss < MSS_MIN) ? MSS_MIN : seg->mss;
    c->heard = now;
    c->retry = s->link->retryFirst;
    c->silence = s->link->silence;
    c->state = TCP_SYN_RECEIVED;
    c->fresh = true;
}

/*
 * Room for more from the peer. What is dropped needs none.
 */
static uint16_t ownWindow(const struct tcpConn *c)
{
    if ((c->service == TCP_DISCARD) || c->peerDone)
        return TCP_BLOCK;
    if (c->in != NULL)
        return c->inSize - c->inLen;
    if (c->service == TCP_DUPLEX)
        return TCP_INBOX - c->len; // The least the inbox will have

    // While it sends, an application drops what comes
    if (c->sending && (c->service == TCP_APP))
        return TCP_BLOCK;

    return TCP_BLOCK - c->len;
}

/*
 * Sequence number after all that is in the buffer, the FIN not counted.
 */
static uint32_t blockEnd(const struct tcpConn *c)
{
    return c->blockSeq + (c->sending ? c->len : 0);
}

static bool finSent(const struct tcpConn *c)
{
    switch (c->state) {
        case TCP_FIN_WAIT_1:
        case TCP_CLOSING:
        case TCP_LAST_ACK:
            return true;
        default:
            return false;
    }
}

/*
 * A round trip was measured, RFC 6298, 2. The clock is that of the caller's
 * polls: finer than it matters for the least time.
 */
static void takeTrip(const struct tcpLink *link, struct tcpConn *c,
                     const uint32_t ms)
{
    if (c->trip == 0) {
        c->trip = ms;
        c->tripVar = ms / 2;
    } else {
        const uint32_t off = (ms > c->trip) ? (ms - c->trip) : (c->trip - ms);
        c->tripVar = ((3 * c->tripVar) + off) / 4;
        c->trip = ((7 * c->trip) + ms) / 8;
    }

    c->retry = c->trip + (4 * c->tripVar);
    if (c->retry < link->retryMin)
        c->retry = link->retryMin;
    if (c->retry > link->retryMax)
        c->retry = link->retryMax;
}

static void wantAck(struct tcpConn *c, const uint32_t now)
{
    if (c->ackWanted == false)
        c->ackAt = now;
    c->ackWanted = true;
}

/*
 * Our FIN is acknowledged: go on to the next state.
 */
static void finAcked(struct tcpConn *c, const uint32_t now)
{
    c->timer = now;
    if (c->state == TCP_FIN_WAIT_1)
        c->state = TCP_FIN_WAIT_2;
    else if (c->state == TCP_CLOSING)
        c->state = TCP_TIME_WAIT;
    else
        c->state = TCP_FREE;
}

/*
 * The peer has all before ack, which is after blockSeq.
 */
static void takeAck(const struct tcpLink *link, struct tcpConn *c,
                    const uint32_t ack, const uint32_t now)
{
    const uint32_t end = blockEnd(c);
    const size_t done = before(end, ack) ? c->len : (ack - c->blockSeq);

    if (c->sending) {
        c->len -= done;
        // Seldom: a block is mostly acknowledged whole
        if (c->len > 0)
            memmove(c->buf, c->buf + done, c->len);
        else if (c->service == TCP_ECHO)
            c->sending = false;
    }
    c->blockSeq = ack;
    if (before(c->next, ack))
        c->next = ack;
    // One repeated tells no time: which was heard? (RFC 6298, 3)
    if (c->tries == 0)
        takeTrip(link, c, now - c->sentAt);
    c->tries = 0;
    c->sentAt = now; // Of what is left of the block
    c->timer = now + c->retry;

    if (before(end, ack) && finSent(c))
        finAcked(c, now);
}

/*
 * RFC 9293, 3.10.7.4, fifth step. Returns false to drop the segment.
 */
static bool handleAck(const struct tcpLink *link, struct tcpConn *c,
                      const struct segment *seg, const uint32_t now)
{
    if (before(c->highest, seg->ack)) {
        wantAck(c, now);
        return false;
    }

    if (before(c->blockSeq, seg->ack))
        takeAck(link, c, seg->ack, now);
    if (before(seg->ack, c->blockSeq) == false) {
        // It opens: the byte that asked for it was not taken
        if (c->peerWindow == 0)
            c->next = c->blockSeq;
        c->peerWindow = seg->window;
    }

    return true;
}

static void storeData(struct tcpConn *c, const uint8_t *data, const size_t len)
{
    c->hasReceived = true;
    if (c->in != NULL) {
        memcpy(c->in + c->inLen, data, len);
        c->inLen += len;
    } else if (c->service == TCP_ECHO) {
        memcpy(c->buf + c->len, data, len);
        c->len += len;
        c->sending = true;
    } else if ((c->service != TCP_DISCARD) && !c->sending) {
        memcpy(c->buf + c->len, data, len);
        c->len += len;
    }
}

static void peerCloses(struct tcpConn *c, const uint32_t now)
{
    c->peerNext++;
    c->peerDone = true;
    c->hasReceived = true;
    if ((c->service == TCP_ECHO) || (c->service == TCP_DISCARD))
        c->finWanted = true;

    if (c->state == TCP_ESTABLISHED) {
        c->state = TCP_CLOSE_WAIT;
    } else if (c->state == TCP_FIN_WAIT_1) {
        c->state = TCP_CLOSING;
    } else if (c->state == TCP_FIN_WAIT_2) {
        c->state = TCP_TIME_WAIT;
        c->timer = now;
    }
}

/*
 * Data and FIN: what was had before is cut off, what is beyond the window
 * left for later, and what comes too early dropped.
 */
static void handleData(struct tcpConn *c, const struct segment *seg,
                       const uint32_t now)
{
    const bool fin = (seg->flags & FLAG_FIN) != 0;
    const uint32_t old = c->peerNext - seg->seq;

    if ((seg->len == 0) && !fin)
        return;

    wantAck(c, now);
    if (before(c->peerNext, seg->seq) || (old > seg->len) || c->peerDone)
        return;

    size_t len = seg->len - old;
    const size_t room = ownWindow(c);
    const bool whole = (len <= room);
    if (whole == false)
        len = room;
    if (len > 0)
        storeData(c, seg->data + old, len);
    c->peerNext += len;

    if (fin && whole)
        peerCloses(c, now);
}

/*
 * RFC 9293, 3.10.7.4, first step: whether any of the segment is of the
 * window told to the peer.
 */
static bool acceptable(const struct tcpConn *c, const struct segment *seg)
{
    const uint32_t len = seg->len + ((seg->flags & FLAG_FIN) ? 1 : 0);

    if (seg->seq == c->peerNext)
        return true;
    if (before(seg->seq, c->peerNext))
        return before(c->peerNext, seg->seq + len);

    return before(seg->seq, c->peerEdge);
}

/*
 * The connection is up: it goes on after our SYN, which ack confirms.
 */
static void establish(const struct tcpLink *link, struct tcpConn *c,
                      const uint32_t ack, const uint32_t now)
{
    c->blockSeq = ack;
    c->next = ack;
    if (c->tries == 0)
        takeTrip(link, c, now - c->sentAt);
    c->tries = 0;
    c->state = TCP_ESTABLISHED;
}

/*
 * The answer to our SYN, RFC 9293, 3.10.7.3. A SYN of the peer at the same
 * moment is no answer: who connects here is a client.
 */
static size_t handleAnswer(const struct tcpServer *s, struct tcpConn *c,
                           const struct segment *seg, const uint32_t now,
                           uint8_t *out)
{
    const uint8_t type = seg->flags & (FLAG_SYN | FLAG_RST | FLAG_ACK);

    if ((type & FLAG_ACK) == 0)
        return 0;
    if ((seg->ack != (c->blockSeq + 1)) || (c->highest == c->blockSeq))
        return makeReset(s->ip, c->peerIp, seg, out);
    if ((type & FLAG_RST) != 0) {
        tcp_abort(c);
        c->ended = TCP_END_RESET;
        return 0;
    }
    if ((type & FLAG_SYN) == 0)
        return 0;

    c->peerNext = seg->seq + 1;
    c->peerEdge = c->peerNext;
    c->peerWindow = seg->window;
    c->mss = (seg->mss < MSS_MIN) ? MSS_MIN : seg->mss;
    c->heard = now;
    establish(s->link, c, seg->ack, now);
    wantAck(c, now);
    return 0;
}

static size_t handleSegment(struct tcpServer *s, struct tcpConn *c,
                            const struct segment *seg, const uint32_t now,
                            uint8_t *out)
{
    if (c->state == TCP_SYN_SENT)
        return handleAnswer(s, c, seg, now, out);
    if (c->state == TCP_RESETTING)
        return 0;

    // The SYN again: our answer was lost
    if ((c->state == TCP_SYN_RECEIVED) && ((seg->flags & FLAG_SYN) != 0)
        && (seg->seq == (c->peerNext - 1))) {
        if (s->link->slow == false)
            c->next = c->blockSeq;
        return 0;
    }

    if (acceptable(c, seg) == false) {
        if ((seg->flags & FLAG_RST) == 0)
            wantAck(c, now);
        return 0;
    }

    // Resets only where one is expected, against forged ones (RFC 5961)
    if ((seg->flags & FLAG_RST) != 0) {
        if (seg->seq != c->peerNext) {
            wantAck(c, now);
            return 0;
        }
        tcp_abort(c);
        c->ended = TCP_END_RESET;
        return 0;
    }
    if ((seg->flags & FLAG_SYN) != 0) {
        wantAck(c, now);
        return 0;
    }
    if ((seg->flags & FLAG_ACK) == 0)
        return 0;

    if (c->state == TCP_SYN_RECEIVED) {
        if ((seg->ack != (c->blockSeq + 1)) || (c->highest == c->blockSeq))
            return makeReset(s->ip, c->peerIp, seg, out);
        establish(s->link, c, seg->ack, now);
    }

    c->heard = now;
    if (handleAck(s->link, c, seg, now) && (c->state != TCP_FREE))
        handleData(c, seg, now);

    return 0;
}

size_t tcp_input(struct tcpServer *s, const uint32_t peerIp, const uint8_t *seg,
                 const size_t len, const uint32_t now, uint8_t *out)
{
    struct segment in;

    if (parse(s->ip, peerIp, seg, len, &in) == false)
        return 0;

    struct tcpConn *c = findConn(s, peerIp, &in);
    const uint8_t type = in.flags & (FLAG_SYN | FLAG_RST | FLAG_ACK);

    // A new connection may take the place of its own TIME-WAIT
    if ((c != NULL) && (c->state == TCP_TIME_WAIT) && !c->held
        && (type == FLAG_SYN) && !before(in.seq, c->peerNext)) {
        c->state = TCP_FREE;
        c = NULL;
    }
    if (c != NULL)
        return handleSegment(s, c, &in, now, out);

    const uint8_t service = s->service(in.dstPort);
    if ((type != FLAG_SYN) || (service == TCP_REFUSE))
        return makeReset(s->ip, peerIp, &in, out);

    openConn(s, peerIp, &in, service, now);
    return 0;
}

size_t tcp_refuse(const uint32_t ip, const uint32_t peerIp, const uint8_t *seg,
                  const size_t len, uint8_t *out)
{
    struct segment in;

    if (parse(ip, peerIp, seg, len, &in) == false)
        return 0;

    return makeReset(ip, peerIp, &in, out);
}

/*
 * Sending
 */

/*
 * Complete a segment whose data is in place.
 */
static size_t closeSegment(const struct tcpServer *s, struct tcpConn *c,
                           const uint8_t flags, const uint32_t seq,
                           const size_t header, const size_t len, uint8_t *out)
{
    const uint16_t window = ownWindow(c);

    memset(out, 0x00, TCP_HEADER);
    putBe16(out, c->port);
    putBe16(out + 2, c->peerPort);
    putBe32(out + 4, seq);
    putBe32(out + 8, c->peerNext);
    out[12] = (header / 4) << 4;
    out[13] = flags;
    putBe16(out + 14, window);
    putBe16(out + 16, checksum(s->ip, c->peerIp, out, header + len));

    c->ackWanted = false;
    c->peerEdge = c->peerNext + window;
    return header + len;
}

static size_t sendSyn(const struct tcpServer *s, struct tcpConn *c,
                      uint8_t *out)
{
    const bool answer = (c->state == TCP_SYN_RECEIVED);

    out[TCP_HEADER] = OPTION_MSS;
    out[TCP_HEADER + 1] = MSS_OPTION_BYTES;
    putBe16(out + TCP_HEADER + 2, TCP_BLOCK);

    c->next = c->blockSeq + 1;
    c->highest = c->next;
    return closeSegment(s, c, answer ? (FLAG_SYN | FLAG_ACK) : FLAG_SYN,
                        c->blockSeq, TCP_HEADER + MSS_OPTION_BYTES, 0, out);
}

/*
 * Bytes of the block to send next, on a cable in halves so that the peer
 * acknowledges the second at once.
 *
 * @param probe: send a byte into a closed window (RFC 9293, 3.8.6.1).
 */
static size_t nextPiece(const struct tcpLink *link, const struct tcpConn *c,
                        const bool probe)
{
    const uint32_t end = blockEnd(c);
    const uint32_t offset = c->next - c->blockSeq;

    if (before(c->next, end) == false)
        return 0;

    size_t len = end - c->next;
    if ((len > SPLIT_BYTES) && !link->slow)
        len = SPLIT_BYTES;
    if (len > c->mss)
        len = c->mss;

    const size_t open = (c->peerWindow > offset) ? (c->peerWindow - offset) : 0;
    if (len > open)
        len = open;

    return ((len == 0) && probe) ? 1 : len;
}

static bool mayFin(const struct tcpConn *c)
{
    return c->finWanted
        && ((c->state == TCP_ESTABLISHED) || (c->state == TCP_CLOSE_WAIT)
            || finSent(c));
}

static size_t sendBlock(const struct tcpServer *s, struct tcpConn *c,
                        const bool probe, const uint32_t now, uint8_t *out)
{
    const uint32_t seq = c->next;
    const size_t len = nextPiece(s->link, c, probe);
    const bool last = ((uint32_t)(seq + len) == blockEnd(c));
    const bool fin = last && mayFin(c);
    uint8_t flags = FLAG_ACK;

    if ((len == 0) && !fin)
        return 0;

    if (len > 0)
        memcpy(out + TCP_HEADER, c->buf + (seq - c->blockSeq), len);
    if (last)
        flags |= FLAG_PSH;
    if (fin) {
        flags |= FLAG_FIN;
        if (c->state == TCP_ESTABLISHED)
            c->state = TCP_FIN_WAIT_1;
        else if (c->state == TCP_CLOSE_WAIT)
            c->state = TCP_LAST_ACK;
    }

    // A repetition has its time from pollConn()
    if ((c->next == c->blockSeq) && (c->tries == 0)) {
        c->sentAt = now;
        c->timer = now + c->retry;
    }
    c->next += len + (fin ? 1 : 0);
    if (before(c->highest, c->next))
        c->highest = c->next;
    return closeSegment(s, c, flags, seq, TCP_HEADER, len, out);
}

/*
 * Whether something waits for an acknowledgement or an open window.
 */
static bool waiting(const struct tcpConn *c)
{
    return (c->state == TCP_SYN_RECEIVED) || (c->state == TCP_SYN_SENT)
        || finSent(c)
        || before(c->blockSeq, blockEnd(c));
}

/*
 * End connections in which nothing happens any more.
 */
static void checkAge(const struct tcpLink *link, struct tcpConn *c,
                     const uint32_t now)
{
    const uint32_t closing = now - c->timer;

    if (((c->state == TCP_FIN_WAIT_2) && (closing >= link->closing))
        || ((c->state == TCP_TIME_WAIT) && (closing >= link->timeWait))
        || ((c->state != TCP_TIME_WAIT)
            && (c->silence != 0) && ((now - c->heard) >= c->silence)))
        tcp_abort(c);
}

static size_t pollConn(const struct tcpServer *s, struct tcpConn *c,
                       const uint32_t now, uint8_t *out)
{
    bool repeat = false;

    if (c->state == TCP_RESETTING) {
        const size_t len = closeSegment(s, c, FLAG_RST | FLAG_ACK, c->highest,
                                        TCP_HEADER, 0, out);
        tcp_abort(c);
        return len;
    }

    if (waiting(c) && ((c->next != c->blockSeq) || (c->peerWindow == 0))
        && !before(now, c->timer)) {
        if (c->tries == s->link->tries) {
            tcp_abort(c);
            c->ended = TCP_END_TIMEOUT;
            return 0;
        }
        c->tries++;
        c->next = c->blockSeq;
        c->retry = (c->retry < (s->link->retryMax / 2)) ? (c->retry * 2) :
                                                          s->link->retryMax;
        c->timer = now + c->retry;
        repeat = true;
    }

    if ((c->state == TCP_SYN_RECEIVED) || (c->state == TCP_SYN_SENT)) {
        if (c->next != c->blockSeq)
            return 0;
        if (repeat == false) {
            c->sentAt = now;
            c->timer = now + c->retry;
        }
        return sendSyn(s, c, out);
    }

    if ((c->state != TCP_FIN_WAIT_2) && (c->state != TCP_TIME_WAIT)) {
        const size_t len = sendBlock(s, c, repeat, now, out);
        if (len != 0)
            return len;
    }

    // Also tell that the window opened, RFC 9293, 3.8.6.2.2
    const uint32_t edge = c->peerNext + ownWindow(c);
    const int32_t step = (c->inSize != 0) ? (c->inSize / 2) : WINDOW_STEP;
    if (!c->peerDone && ((int32_t)(edge - c->peerEdge) >= step))
        wantAck(c, now);
    if ((c->ackWanted == false) || ((now - c->ackAt) < s->link->ackDelay))
        return 0;

    const uint32_t seq = finSent(c) ? c->highest : c->next;
    return closeSegment(s, c, FLAG_ACK, seq, TCP_HEADER, 0, out);
}

size_t tcp_poll(struct tcpServer *s, const uint32_t now, uint8_t *out,
                uint32_t *peerIp)
{
    for (size_t i = 0; i < s->count; i++) {
        struct tcpConn *c = &s->conns[i];
        if (c->state != TCP_FREE)
            checkAge(s->link, c, now);
        if (c->state == TCP_FREE)
            continue;

        const size_t len = pollConn(s, c, now, out);
        if (len != 0) {
            *peerIp = c->peerIp;
            return len;
        }
    }

    return 0;
}

void tcp_init(struct tcpServer *s, const uint32_t ip, uint32_t (*random)(void),
              uint8_t (*service)(uint16_t port), const struct tcpLink *link,
              struct tcpConn *conns, const size_t count)
{
    memset(conns, 0x00, count * sizeof(*conns));
    s->conns = conns;
    s->count = count;
    s->ip = ip;
    s->random = random;
    s->service = service;
    s->link = link;
}

void tcp_pause(struct tcpServer *s, const uint32_t ms)
{
    for (size_t i = 0; i < s->count; i++) {
        struct tcpConn *c = &s->conns[i];
        c->timer += ms;
        c->heard += ms;
        c->sentAt += ms;
        c->ackAt += ms;
    }
}

void tcp_connect(struct tcpServer *s, struct tcpConn *c, const uint32_t peerIp,
                 const uint16_t peerPort, const uint16_t port,
                 const uint32_t now)
{
    memset(c, 0x00, offsetof(struct tcpConn, buf));
    c->peerIp = peerIp;
    c->peerPort = peerPort;
    c->port = port;
    c->service = TCP_APP;
    c->blockSeq = s->random();
    c->next = c->blockSeq;
    c->highest = c->blockSeq;
    c->mss = MSS_DEFAULT;
    c->heard = now;
    c->retry = s->link->retryFirst;
    c->silence = s->link->silence;
    c->state = TCP_SYN_SENT;
}

/*
 * The application
 */

void tcp_setInbox(struct tcpConn *c, uint8_t *in, const size_t size)
{
    memcpy(in, c->buf, c->len);
    c->in = in;
    c->inSize = size;
    c->inLen = c->len;
    tcp_startSending(c);
}

size_t tcp_received(const struct tcpConn *c)
{
    if (c->in != NULL)
        return c->inLen;

    return c->sending ? 0 : c->len;
}

void tcp_consume(struct tcpConn *c, const size_t len)
{
    if (c->in != NULL) {
        c->inLen -= len;
        memmove(c->in, c->in + len, c->inLen);
        return;
    }

    c->len -= len;
    memmove(c->buf, c->buf + len, c->len);
}

void tcp_startSending(struct tcpConn *c)
{
    c->sending = true;
    c->len = 0;
}

bool tcp_canSend(const struct tcpConn *c)
{
    const bool open = (c->state == TCP_ESTABLISHED)
                   || (c->state == TCP_CLOSE_WAIT);

    return open && c->sending && (c->len == 0) && !c->finWanted;
}

void tcp_hold(struct tcpConn *c)
{
    c->held = true;
}

void tcp_send(struct tcpConn *c, const size_t len, const bool last)
{
    c->held = false;
    if (c->state == TCP_FREE)
        return;

    c->len = len;
    c->finWanted = last;
}

void tcp_abort(struct tcpConn *c)
{
    c->state = TCP_FREE;
}

void tcp_reset(struct tcpConn *c)
{
    switch (c->state) {
        case TCP_SYN_RECEIVED:
        case TCP_ESTABLISHED:
        case TCP_FIN_WAIT_1:
        case TCP_FIN_WAIT_2:
        case TCP_CLOSE_WAIT:
            c->state = TCP_RESETTING;
            break;
        case TCP_RESETTING:
            break;
        default:
            tcp_abort(c);
            break;
    }
}
