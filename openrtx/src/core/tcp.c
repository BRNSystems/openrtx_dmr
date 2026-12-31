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

#define RETRY_MS 1000    ///< First repetition, RFC 6298, 2.1.
#define RETRY_MAX_MS 8000
#define TRIES_MAX 6
#define SILENCE_MS 30000 ///< A connection without a word from the peer.
#define CLOSING_MS 5000  ///< The peer closes too, or not at all.
#define TIME_WAIT_MS 2000
#define EARLY_MS 1000    ///< A connection opened for later gives way.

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
    for (size_t i = 0; i < TCP_CONNS; i++) {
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
static uint8_t spare(const struct tcpConn *c, const uint32_t now)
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
            return (early && ((now - c->heard) >= EARLY_MS)) ? 1 : 0;
        }
        default:
            return 0;
    }
}

static struct tcpConn *findPlace(struct tcpServer *s, const uint32_t now)
{
    struct tcpConn *best = NULL;
    uint8_t most = 0;

    for (size_t i = 0; i < TCP_CONNS; i++) {
        const uint8_t value = spare(&s->conns[i], now);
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
static void takeAck(struct tcpConn *c, const uint32_t ack, const uint32_t now)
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
    c->tries = 0;
    c->timer = now + RETRY_MS;

    if (before(end, ack) && finSent(c))
        finAcked(c, now);
}

/*
 * RFC 9293, 3.10.7.4, fifth step. Returns false to drop the segment.
 */
static bool handleAck(struct tcpConn *c, const struct segment *seg,
                      const uint32_t now)
{
    if (before(c->highest, seg->ack)) {
        c->ackWanted = true;
        return false;
    }

    if (before(c->blockSeq, seg->ack))
        takeAck(c, seg->ack, now);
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
    if (c->service == TCP_ECHO) {
        memcpy(c->buf + c->len, data, len);
        c->len += len;
        c->sending = true;
    } else if ((c->service == TCP_APP) && !c->sending) {
        memcpy(c->buf + c->len, data, len);
        c->len += len;
    }
}

static void peerCloses(struct tcpConn *c, const uint32_t now)
{
    c->peerNext++;
    c->peerDone = true;
    c->hasReceived = true;
    if (c->service != TCP_APP)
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

    c->ackWanted = true;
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

static size_t handleSegment(struct tcpServer *s, struct tcpConn *c,
                            const struct segment *seg, const uint32_t now,
                            uint8_t *out)
{
    // The SYN again: our answer was lost
    if ((c->state == TCP_SYN_RECEIVED) && ((seg->flags & FLAG_SYN) != 0)
        && (seg->seq == (c->peerNext - 1))) {
        c->next = c->blockSeq;
        return 0;
    }

    if (acceptable(c, seg) == false) {
        if ((seg->flags & FLAG_RST) == 0)
            c->ackWanted = true;
        return 0;
    }

    // Resets only where one is expected, against forged ones (RFC 5961)
    if ((seg->flags & FLAG_RST) != 0) {
        if (seg->seq == c->peerNext)
            tcp_abort(c);
        else
            c->ackWanted = true;
        return 0;
    }
    if ((seg->flags & FLAG_SYN) != 0) {
        c->ackWanted = true;
        return 0;
    }
    if ((seg->flags & FLAG_ACK) == 0)
        return 0;

    if (c->state == TCP_SYN_RECEIVED) {
        if ((seg->ack != (c->blockSeq + 1)) || (c->highest == c->blockSeq))
            return makeReset(s->ip, c->peerIp, seg, out);
        c->blockSeq = seg->ack;
        c->next = seg->ack;
        c->tries = 0;
        c->state = TCP_ESTABLISHED;
    }

    c->heard = now;
    if (handleAck(c, seg, now) && (c->state != TCP_FREE))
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
    out[TCP_HEADER] = OPTION_MSS;
    out[TCP_HEADER + 1] = MSS_OPTION_BYTES;
    putBe16(out + TCP_HEADER + 2, TCP_BLOCK);

    c->next = c->blockSeq + 1;
    c->highest = c->next;
    return closeSegment(s, c, FLAG_SYN | FLAG_ACK, c->blockSeq,
                        TCP_HEADER + MSS_OPTION_BYTES, 0, out);
}

/*
 * Bytes of the block to send next, in halves so that the peer acknowledges
 * the second at once.
 *
 * @param probe: send a byte into a closed window (RFC 9293, 3.8.6.1).
 */
static size_t nextPiece(const struct tcpConn *c, const bool probe)
{
    const uint32_t end = blockEnd(c);
    const uint32_t offset = c->next - c->blockSeq;

    if (before(c->next, end) == false)
        return 0;

    size_t len = end - c->next;
    if (len > SPLIT_BYTES)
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
    const size_t len = nextPiece(c, probe);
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
    if ((c->next == c->blockSeq) && (c->tries == 0))
        c->timer = now + RETRY_MS;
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
    return (c->state == TCP_SYN_RECEIVED) || finSent(c)
        || before(c->blockSeq, blockEnd(c));
}

static uint32_t retryMs(const uint8_t tries)
{
    const uint32_t ms = RETRY_MS << tries;

    return (ms < RETRY_MAX_MS) ? ms : RETRY_MAX_MS;
}

/*
 * End connections in which nothing happens any more.
 */
static void checkAge(struct tcpConn *c, const uint32_t now)
{
    const uint32_t closing = now - c->timer;

    if (((c->state == TCP_FIN_WAIT_2) && (closing >= CLOSING_MS))
        || ((c->state == TCP_TIME_WAIT) && (closing >= TIME_WAIT_MS))
        || ((c->state != TCP_TIME_WAIT) && ((now - c->heard) >= SILENCE_MS)))
        tcp_abort(c);
}

static size_t pollConn(const struct tcpServer *s, struct tcpConn *c,
                       const uint32_t now, uint8_t *out)
{
    bool repeat = false;

    if (waiting(c) && ((c->next != c->blockSeq) || (c->peerWindow == 0))
        && !before(now, c->timer)) {
        if (c->tries == TRIES_MAX) {
            tcp_abort(c);
            return 0;
        }
        c->tries++;
        c->next = c->blockSeq;
        c->timer = now + retryMs(c->tries);
        repeat = true;
    }

    if (c->state == TCP_SYN_RECEIVED) {
        if (c->next != c->blockSeq)
            return 0;
        if (repeat == false)
            c->timer = now + RETRY_MS;
        return sendSyn(s, c, out);
    }

    if ((c->state != TCP_FIN_WAIT_2) && (c->state != TCP_TIME_WAIT)) {
        const size_t len = sendBlock(s, c, repeat, now, out);
        if (len != 0)
            return len;
    }

    // Also tell that the window opened, RFC 9293, 3.8.6.2.2
    const uint32_t edge = c->peerNext + ownWindow(c);
    if ((c->ackWanted == false)
        && (c->peerDone || ((int32_t)(edge - c->peerEdge) < WINDOW_STEP)))
        return 0;

    const uint32_t seq = finSent(c) ? c->highest : c->next;
    return closeSegment(s, c, FLAG_ACK, seq, TCP_HEADER, 0, out);
}

size_t tcp_poll(struct tcpServer *s, const uint32_t now, uint8_t *out,
                uint32_t *peerIp)
{
    for (size_t i = 0; i < TCP_CONNS; i++) {
        struct tcpConn *c = &s->conns[i];
        if (c->state != TCP_FREE)
            checkAge(c, now);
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
              uint8_t (*service)(uint16_t port))
{
    memset(s, 0x00, sizeof(*s));
    s->ip = ip;
    s->random = random;
    s->service = service;
}

/*
 * The application
 */

size_t tcp_received(const struct tcpConn *c)
{
    return c->sending ? 0 : c->len;
}

void tcp_consume(struct tcpConn *c, const size_t len)
{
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
