/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_session.h"
#include "core/game_random.h"
#include "core/utils.h"
#include <errno.h>
#include <string.h>

#define VERSION 2 ///< 1 had races in Snake and Blocks.
#define HOST_FLAG 0x80 ///< In the type: from the host, else the guest.
#define VERSION_SHIFT 4
#define VERSION_MASK 0x07
#define TYPE_MASK 0x0F
#define OFFER_BYTES 6

/*
 * Packets: "G", version and type, id (2), number, number acknowledged, bytes
 * of the message, the message.
 */
enum packetType {
    PACKET_INVITE = 0, ///< To all: the offer.
    PACKET_JOIN,       ///< Guest: to be answered as a message.
    PACKET_MESSAGE,
    PACKET_ACK,
    PACKET_BYE,
};

static bool reached(const uint32_t now, const uint32_t time)
{
    return (int32_t)(now - time) >= 0;
}

static void start(struct gameSession *s, const uint8_t state,
                  const uint32_t random)
{
    memset(s, 0, sizeof(*s));
    s->random = random;
    s->state = state;
}

static void end(struct gameSession *s, const int error)
{
    s->state = GAME_SESSION_ENDED;
    s->error = error;
    s->outFull = false;
    s->ackDue = false;
}

void gameSession_host(struct gameSession *s, const struct gameOffer *offer,
                      const uint32_t random, const uint32_t now)
{
    start(s, GAME_SESSION_INVITING, random);
    s->host = true;
    s->offer = *offer;
    s->id = game_random(&s->random, UINT16_MAX);
    s->at = now;
}

void gameSession_listen(struct gameSession *s, const uint32_t random)
{
    start(s, GAME_SESSION_LISTENING, random);
}

void gameSession_join(struct gameSession *s, const uint32_t now)
{
    if (s->state != GAME_SESSION_OFFERED)
        return;

    // The first message, without content
    s->state = GAME_SESSION_JOINING;
    s->txSeq = 1;
    s->outFull = true;
    s->outLen = 0;
    s->tries = 0;
    s->at = now;
}

void gameSession_leave(struct gameSession *s)
{
    s->leaving = (s->state == GAME_SESSION_PLAYING)
              || (s->state == GAME_SESSION_JOINING);
    end(s, 0);
}

int gameSession_send(struct gameSession *s, const uint8_t *data,
                     const size_t len, const uint32_t now)
{
    if (s->state != GAME_SESSION_PLAYING)
        return -ENOTCONN;
    if (s->outFull)
        return -EBUSY;
    if (len > GAME_MESSAGE_MAX)
        return -EMSGSIZE;

    memcpy(s->out, data, len);
    s->outLen = len;
    s->outFull = true;
    s->txSeq++;
    s->tries = 0;
    s->at = now;
    return 0;
}

bool gameSession_take(struct gameSession *s, uint8_t *data, size_t *len)
{
    if (s->inFull == false)
        return false;

    memcpy(data, s->in, s->inLen);
    *len = s->inLen;
    s->inFull = false;
    return true;
}

/*
 * An invitation: also a later one in place of the one shown.
 */
static void invited(struct gameSession *s, const char *peer, const uint8_t *pkt,
                    const size_t len)
{
    if ((len < OFFER_BYTES) || s->host
        || ((s->state != GAME_SESSION_LISTENING)
            && (s->state != GAME_SESSION_OFFERED)))
        return;

    s->id = getLe16(pkt + 2);
    s->offer.game = pkt[GAME_PACKET_HEADER];
    s->offer.level = pkt[GAME_PACKET_HEADER + 1];
    s->offer.seed = getLe32(pkt + GAME_PACKET_HEADER + 2);
    strncpy(s->peer, peer, sizeof(s->peer) - 1);
    s->peer[sizeof(s->peer) - 1] = '\0';
    s->state = GAME_SESSION_OFFERED;
}

/*
 * A JOIN or a message: numbered, so one that comes again is only
 * acknowledged again.
 */
static void numbered(struct gameSession *s, const uint8_t *pkt,
                     const size_t len, const uint32_t now)
{
    if (pkt[4] == (uint8_t)(s->rxSeq + 1)) {
        if (s->inFull)
            return; // It will come again
        s->rxSeq = pkt[4];
        if (len > 0) {
            memcpy(s->in, pkt + GAME_PACKET_HEADER, len);
            s->inLen = len;
            s->inFull = true;
        }
    }

    s->ackDue = true;
    s->ackAt = now + GAME_ACK_MS;
}

static void acknowledged(struct gameSession *s, const uint8_t number)
{
    if (!s->outFull || (number != s->txSeq))
        return;

    s->outFull = false;
    if (s->state == GAME_SESSION_JOINING)
        s->state = GAME_SESSION_PLAYING;
}

void gameSession_packet(struct gameSession *s, const char *peer,
                        const uint8_t *pkt, const size_t len,
                        const uint32_t now)
{
    if ((len < GAME_PACKET_HEADER) || (pkt[0] != 'G')
        || (((pkt[1] >> VERSION_SHIFT) & VERSION_MASK) != VERSION)
        || (pkt[6] > GAME_MESSAGE_MAX)
        || ((GAME_PACKET_HEADER + (size_t)pkt[6]) > len))
        return;

    const uint8_t type = pkt[1] & TYPE_MASK;
    const bool fromHost = (pkt[1] & HOST_FLAG) != 0;
    const uint8_t size = pkt[6];

    if (type == PACKET_INVITE) {
        if (fromHost)
            invited(s, peer, pkt, size);
        return;
    }

    // Our own packets, heard from a repeater, and other games
    if ((fromHost == s->host) || (getLe16(pkt + 2) != s->id))
        return;

    if ((type == PACKET_JOIN) && (s->state == GAME_SESSION_INVITING)) {
        strncpy(s->peer, peer, sizeof(s->peer) - 1);
        s->state = GAME_SESSION_PLAYING;
    }

    if (((s->state != GAME_SESSION_PLAYING)
         && (s->state != GAME_SESSION_JOINING))
        || (strncmp(s->peer, peer, sizeof(s->peer)) != 0))
        return;

    if (type == PACKET_BYE) {
        end(s, 0);
        return;
    }

    acknowledged(s, pkt[5]);
    if ((type == PACKET_JOIN) || (type == PACKET_MESSAGE))
        numbered(s, pkt, size, now);
}

static size_t build(struct gameSession *s, uint8_t *pkt, const uint8_t type,
                    const uint8_t *data, const uint8_t len)
{
    pkt[0] = 'G';
    pkt[1] = (s->host ? HOST_FLAG : 0) | (VERSION << VERSION_SHIFT) | type;
    putLe16(pkt + 2, s->id);
    pkt[4] = s->txSeq;
    pkt[5] = s->rxSeq;
    pkt[6] = len;
    if (len > 0)
        memcpy(pkt + GAME_PACKET_HEADER, data, len);

    // Every packet carries the acknowledgement
    s->ackDue = false;
    return GAME_PACKET_HEADER + len;
}

static size_t nextInvite(struct gameSession *s, uint8_t *pkt,
                         const uint32_t now)
{
    uint8_t offer[OFFER_BYTES] = { s->offer.game, s->offer.level };

    if (!reached(now, s->at))
        return 0;
    if (s->tries >= GAME_INVITES) {
        end(s, -ETIMEDOUT);
        return 0;
    }

    s->tries++;
    s->at = now + GAME_INVITE_MS;
    putLe32(offer + 2, s->offer.seed);
    return build(s, pkt, PACKET_INVITE, offer, sizeof(offer));
}

size_t gameSession_next(struct gameSession *s, uint8_t *pkt, const uint32_t now)
{
    if (s->leaving) {
        s->leaving = false;
        return build(s, pkt, PACKET_BYE, NULL, 0);
    }

    if (s->state == GAME_SESSION_INVITING)
        return nextInvite(s, pkt, now);

    if (s->outFull && reached(now, s->at)) {
        if (s->tries >= GAME_TRIES) {
            end(s, -ETIMEDOUT);
            return 0;
        }
        s->tries++;
        s->at = now + GAME_RETRY_MS
              + game_random(&s->random, GAME_RETRY_SPREAD);
        const uint8_t type = (s->state == GAME_SESSION_JOINING) ?
                                 PACKET_JOIN :
                                 PACKET_MESSAGE;
        return build(s, pkt, type, s->out, s->outLen);
    }

    if (s->ackDue && reached(now, s->ackAt))
        return build(s, pkt, PACKET_ACK, NULL, 0);

    return 0;
}
