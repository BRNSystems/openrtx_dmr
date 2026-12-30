/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_SESSION_H
#define GAME_SESSION_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A game between two radios, docs/specs/games.md: the packets of one side.
 * The host invites, the guest joins, then each side sends messages one at a
 * time, again until the other acknowledged them. It knows neither the link
 * nor the games.
 */

#define GAME_PEER_SIZE 10   ///< Callsign or DMR ID of a radio, with a NUL.
#define GAME_MESSAGE_MAX 16 ///< Bytes of a message of a game.
#define GAME_PACKET_HEADER 7
#define GAME_PACKET_MAX (GAME_PACKET_HEADER + GAME_MESSAGE_MAX)
#define GAME_INVITE_MS 10000   ///< Between two invitations.
#define GAME_INVITES 12        ///< Invitations before the host gives up.
#define GAME_RETRY_MS 5000     ///< Wait for an acknowledgement, at least.
#define GAME_RETRY_SPREAD 3000 ///< ... and so much longer at random.
#define GAME_TRIES 8           ///< Times a message is sent.
#define GAME_ACK_MS 400        ///< An answer of the game may carry the ACK.

/**
 * How a game between radios stands.
 */
enum gameSessionState {
    GAME_SESSION_CLOSED = 0,
    GAME_SESSION_INVITING,  ///< Host: nobody joined yet.
    GAME_SESSION_LISTENING, ///< Guest: waits for an invitation, silent.
    GAME_SESSION_OFFERED,   ///< Guest: an invitation came.
    GAME_SESSION_JOINING,   ///< Guest: waits for the host's answer.
    GAME_SESSION_PLAYING,
    GAME_SESSION_ENDED,     ///< error tells why.
};

/**
 * A game as invited to.
 */
struct gameOffer {
    uint32_t seed; ///< Of the random numbers, the same on both radios.
    uint8_t game;
    uint8_t level;
};

/**
 * One side of a game.
 */
struct gameSession {
    uint32_t random;
    uint32_t at;               ///< Time of the next try, ms.
    uint32_t ackAt;            ///< Time to send a bare ACK.
    struct gameOffer offer;
    uint16_t id;               ///< Of the game, by the host.
    int16_t error;             ///< 0 if the other left, or an errno.
    char peer[GAME_PEER_SIZE]; ///< The other radio, "" before one joins.
    uint8_t state;             ///< enum gameSessionState.
    uint8_t txSeq;             ///< Number of the last message sent.
    uint8_t rxSeq;             ///< ... and received.
    uint8_t tries;             ///< Times out was sent.
    uint8_t outLen;
    uint8_t inLen;
    uint8_t out[GAME_MESSAGE_MAX]; ///< Message not acknowledged yet.
    uint8_t in[GAME_MESSAGE_MAX];  ///< Message for the game.
    bool host;
    bool outFull;
    bool inFull;
    bool ackDue;
    bool leaving; ///< Say so to the other, once.
};

/**
 * Invite others to a game.
 *
 * @param s: the session.
 * @param offer: the game.
 * @param random: any number, not the same each time.
 * @param now: time in ms.
 */
void gameSession_host(struct gameSession *s, const struct gameOffer *offer,
                      const uint32_t random, const uint32_t now);

/**
 * Wait for an invitation.
 *
 * @param s: the session.
 * @param random: any number.
 */
void gameSession_listen(struct gameSession *s, const uint32_t random);

/**
 * Take the invitation that came.
 *
 * @param s: the session, GAME_SESSION_OFFERED.
 * @param now: time in ms.
 */
void gameSession_join(struct gameSession *s, const uint32_t now);

/**
 * Leave. gameSession_next() may have a last packet that says so.
 *
 * @param s: the session.
 */
void gameSession_leave(struct gameSession *s);

/**
 * Send a message to the other side.
 *
 * @param s: the session.
 * @param data: the message.
 * @param len: up to GAME_MESSAGE_MAX.
 * @param now: time in ms.
 * @return 0, -ENOTCONN when no game is on, -EBUSY while the one before is
 * not acknowledged, -EMSGSIZE.
 */
int gameSession_send(struct gameSession *s, const uint8_t *data,
                     const size_t len, const uint32_t now);

/**
 * Take a message of the other side.
 *
 * @param s: the session.
 * @param data: receives it, GAME_MESSAGE_MAX bytes.
 * @param len: receives its length.
 * @return true if there was one.
 */
bool gameSession_take(struct gameSession *s, uint8_t *data, size_t *len);

/**
 * A packet came.
 *
 * @param s: the session.
 * @param peer: who sent it.
 * @param pkt: the packet.
 * @param len: its length.
 * @param now: time in ms.
 */
void gameSession_packet(struct gameSession *s, const char *peer,
                        const uint8_t *pkt, const size_t len,
                        const uint32_t now);

/**
 * The next packet to send, if it is time. Only when the link is free: it
 * counts as sent.
 *
 * @param s: the session.
 * @param pkt: receives it, GAME_PACKET_MAX bytes. It goes to s->peer, or to
 * all when that is empty.
 * @param now: time in ms.
 * @return its length, 0 for none.
 */
size_t gameSession_next(struct gameSession *s, uint8_t *pkt,
                        const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // GAME_SESSION_H
