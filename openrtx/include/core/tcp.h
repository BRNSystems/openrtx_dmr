/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TCP_H
#define TCP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The server side of TCP for a few short connections: RFC 9293 with the host
 * requirements of RFC 1122, passive open only, one block on its way in each
 * connection (docs/specs/net-services.md, TCP). It takes and makes TCP
 * segments; the IP header is the caller's. No heap, no threads, no radio:
 * the caller has the memory, the lock and the clock.
 *
 * A connection has one buffer. The application first reads from it, with
 * tcp_received() and tcp_consume(), then says with tcp_startSending() that
 * the request is over and fills it with one block after the other.
 */

#define TCP_CONNS 3       ///< Connections at a time.
#define TCP_BLOCK 460     ///< Bytes of a block: an MTU of 500 less headers.
#define TCP_HEADER 20     ///< Header of a segment, without options.
#define TCP_SEGMENT_MAX (TCP_HEADER + TCP_BLOCK)

/**
 * What a port does with a connection.
 */
enum tcpService {
    TCP_REFUSE = 0, ///< Nothing listens.
    TCP_APP,        ///< The application reads and writes.
    TCP_ECHO,       ///< What comes goes back, without the application.
    TCP_DISCARD,    ///< What comes is dropped.
};

/**
 * States of a connection, RFC 9293, 3.3.2.
 */
enum tcpState {
    TCP_FREE = 0, ///< CLOSED: the place is free.
    TCP_SYN_RECEIVED,
    TCP_ESTABLISHED,
    TCP_FIN_WAIT_1,
    TCP_FIN_WAIT_2,
    TCP_CLOSING,
    TCP_TIME_WAIT,
    TCP_CLOSE_WAIT,
    TCP_LAST_ACK,
};

/**
 * Times of a network, all in ms.
 */
struct tcpLink {
    uint32_t retryFirst; ///< First repetition, before a round trip is known.
    uint32_t retryMin;
    uint32_t retryMax;
    uint32_t silence;    ///< A connection without a word from the peer.
    uint32_t closing;    ///< The peer closes too, or not at all.
    uint32_t timeWait;
    uint32_t early;      ///< A connection opened for later gives way.
    uint16_t ackDelay;   ///< An acknowledgement waits for data to go with.
    bool slow; ///< One way at a time: a block is one segment, and a SYN that
               ///< comes again is not answered before the repetition is due.
};

/**
 * A cable: USB Network.
 */
extern const struct tcpLink tcp_cable;

/**
 * Packets by radio, some seconds each: docs/specs/net-services.md.
 */
extern const struct tcpLink tcp_air;

/**
 * A connection. Sequence numbers are of our side unless they say peer.
 */
struct tcpConn {
    uint32_t peerIp;
    uint32_t blockSeq; ///< Of the first byte in buf when sending.
    uint32_t next;     ///< To send next; back at blockSeq to repeat.
    uint32_t highest;  ///< Next after all that was ever sent.
    uint32_t peerNext; ///< Of the peer, expected next.
    uint32_t peerEdge; ///< End of the window last told to the peer.
    uint32_t timer;    ///< When to repeat.
    uint32_t heard;    ///< When the peer was last heard.
    uint32_t sentAt;   ///< When the block, or our SYN, first went out.
    uint32_t ackAt;    ///< When ackWanted was set.
    uint32_t retry;    ///< Time to the next repetition, ms.
    uint32_t trip;     ///< Round trip, smoothed, ms; 0: not known.
    uint32_t tripVar;  ///< Its variation.
    uint16_t peerPort;
    uint16_t port;
    uint16_t peerWindow;
    uint16_t mss;      ///< Largest segment the peer takes.
    uint16_t len;      ///< Bytes in buf, received or to send.
    uint8_t state;     ///< enum tcpState.
    uint8_t service;   ///< enum tcpService.
    uint8_t tries;     ///< Times the same block was repeated.
    bool sending;      ///< buf holds a block to send, not a request.
    bool finWanted;    ///< Close once buf is sent.
    bool ackWanted;
    bool peerDone;     ///< The peer closed its side.
    bool hasReceived;  ///< The peer sent something.
    bool fresh;        ///< New, until the application saw it.
    bool held;         ///< The application is writing buf.
    uint8_t buf[TCP_BLOCK];
};

/**
 * The server.
 */
struct tcpServer {
    const struct tcpLink *link;
    uint32_t ip;                         ///< Own address.
    uint32_t (*random)(void);            ///< For initial sequence numbers.
    uint8_t (*service)(uint16_t port);   ///< enum tcpService of a port.
    struct tcpConn conns[TCP_CONNS];
};

/**
 * Set up.
 *
 * @param s: the server.
 * @param ip: own address.
 * @param random: a source of random numbers no one can predict.
 * @param service: tells what listens on a port.
 * @param link: times of the network, not copied.
 */
void tcp_init(struct tcpServer *s, const uint32_t ip, uint32_t (*random)(void),
              uint8_t (*service)(uint16_t port), const struct tcpLink *link);

/**
 * The network stood still, for our own transmission or a wait for it:
 * nothing could be heard, so no timer ran.
 *
 * @param s: the server.
 * @param ms: how long.
 */
void tcp_pause(struct tcpServer *s, const uint32_t ms);

/**
 * Take a segment.
 *
 * @param s: the server.
 * @param peerIp: where it comes from.
 * @param seg: the segment, from its header on.
 * @param len: its length.
 * @param now: tick, ms.
 * @param out: TCP_HEADER bytes for a reset, sent back to peerIp.
 * @return bytes in out, 0 for no answer. The other answers come from
 * tcp_poll().
 */
size_t tcp_input(struct tcpServer *s, const uint32_t peerIp, const uint8_t *seg,
                 const size_t len, const uint32_t now, uint8_t *out);

/**
 * Refuse a segment while there is no server, as tcp_input() does on a port
 * where nothing listens.
 *
 * @param ip: own address.
 * @param peerIp: where it comes from.
 * @param seg: the segment.
 * @param len: its length.
 * @param out: TCP_HEADER bytes for a reset, sent back to peerIp.
 * @return bytes in out, 0 for no answer.
 */
size_t tcp_refuse(const uint32_t ip, const uint32_t peerIp, const uint8_t *seg,
                  const size_t len, uint8_t *out);

/**
 * The next segment to send. To be called until there is none, after
 * tcp_input() and every few ms.
 *
 * @param s: the server.
 * @param now: tick, ms.
 * @param out: TCP_SEGMENT_MAX bytes for the segment.
 * @param peerIp: set to where it goes.
 * @return bytes in out, 0 for none.
 */
size_t tcp_poll(struct tcpServer *s, const uint32_t now, uint8_t *out,
                uint32_t *peerIp);

/*
 * The application, for connections of TCP_APP
 */

/**
 * @return bytes received and not yet consumed, at the start of c->buf.
 */
size_t tcp_received(const struct tcpConn *c);

/**
 * Drop received bytes from the start of the buffer, which makes room for
 * more.
 *
 * @param c: the connection.
 * @param len: their number, at most tcp_received().
 */
void tcp_consume(struct tcpConn *c, const size_t len);

/**
 * The request is over: what is in the buffer and what still comes is
 * dropped.
 *
 * @param c: the connection.
 */
void tcp_startSending(struct tcpConn *c);

/**
 * @return true if c->buf is free for the next block.
 */
bool tcp_canSend(const struct tcpConn *c);

/**
 * Take the buffer to fill it without the lock: it stays, whatever happens to
 * the connection, until tcp_send().
 *
 * @param c: a connection with tcp_canSend().
 */
void tcp_hold(struct tcpConn *c);

/**
 * Send what was written to c->buf.
 *
 * @param c: the connection.
 * @param len: bytes in it, 0 for none.
 * @param last: close the connection after them.
 */
void tcp_send(struct tcpConn *c, const size_t len, const bool last);

/**
 * Forget a connection. The peer is told with a reset when it goes on.
 *
 * @param c: the connection.
 */
void tcp_abort(struct tcpConn *c);

#ifdef __cplusplus
}
#endif

#endif // TCP_H
