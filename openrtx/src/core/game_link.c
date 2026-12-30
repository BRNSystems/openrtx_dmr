/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_link.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "protocols/data/dmr_udp.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AX25_ALL "GAMES"  ///< Destination of an invitation.
#define AX25_PREFIX "{{G" ///< APRS user defined data, experimental.
#define AX25_PREFIX_BYTES 3
#define TEXT_PREFIX "~G"  ///< Text message of a game, base64 follows.
#define TEXT_PREFIX_BYTES 2
#define DMR_ID_MAX 0xFFFFFF
#define QUIET_LOOKS 2 ///< Looks in a row that find a quiet channel.
#define QUIET_LOOK_MS 100
#define BUSY_MS 2000  ///< Not quiet for so long: the user is told.
#define LEAVE_MS 5000 ///< The last packet may take so long.

/**
 * A packet between the threads.
 */
struct linkPacket {
    char peer[GAME_PEER_SIZE]; ///< Sender, or destination: "" for all.
    uint8_t len;               ///< 0: none.
    uint8_t data[GAME_PACKET_MAX];
};

struct gameLink {
    struct gameSession session;
    struct linkPacket tx;
    struct linkPacket rx;
    uint32_t lookAt;
    uint32_t freeAt;  ///< Time it is freed after the end.
    uint8_t quiet;    ///< Quiet looks in a row.
    bool closing;
    bool busy;        ///< No quiet look for BUSY_MS.
    uint32_t quietAt; ///< Time of the last quiet look.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static uint16_t ipId;              ///< Of the last datagram, rtx thread.
static struct gameLink *radioGame; ///< Under the mutex, freed by the UI thread.

static bool modeCarries(const uint8_t mode)
{
    return (mode == OPMODE_APRS) || (mode == OPMODE_M17)
        || (mode == OPMODE_DMR);
}

int gameLink_check(void)
{
    const uint8_t mode = state.channel.mode;

    if (!modeCarries(mode))
        return -ENOTSUP;
    if ((state.settings.gamesRadio == 0) || state.channel.rx_only
        || state.txDisable)
        return -EPERM;
    if (mode == OPMODE_DMR)
        return ((state.settings.dmr_id > 0)
                && (state.settings.dmr_id <= DMR_ID_MAX)) ?
                   0 :
                   -EADDRNOTAVAIL;

    return (state.settings.callsign[0] != '\0') ? 0 : -EADDRNOTAVAIL;
}

/*
 * A new link, with the mutex taken.
 */
static int openLink(const uint32_t now)
{
    if (radioGame == NULL)
        radioGame = malloc(sizeof(*radioGame));
    if (radioGame == NULL)
        return -ENOMEM;

    memset(radioGame, 0, sizeof(*radioGame));
    radioGame->lookAt = now;
    radioGame->quietAt = now;
    return 0;
}

int gameLink_host(const struct gameOffer *offer, const uint32_t now)
{
    pthread_mutex_lock(&mutex);
    const int ret = openLink(now);
    if (ret == 0)
        gameSession_host(&radioGame->session, offer, now ^ offer->seed, now);
    pthread_mutex_unlock(&mutex);

    return ret;
}

int gameLink_listen(const uint32_t now)
{
    pthread_mutex_lock(&mutex);
    const int ret = openLink(now);
    if (ret == 0)
        gameSession_listen(&radioGame->session, now);
    pthread_mutex_unlock(&mutex);

    return ret;
}

void gameLink_join(const uint32_t now)
{
    pthread_mutex_lock(&mutex);
    if (radioGame != NULL)
        gameSession_join(&radioGame->session, now);
    pthread_mutex_unlock(&mutex);
}

void gameLink_leave(void)
{
    pthread_mutex_lock(&mutex);
    if ((radioGame != NULL) && !radioGame->closing) {
        gameSession_leave(&radioGame->session);
        radioGame->closing = true;
        radioGame->freeAt = (uint32_t)getTick() + LEAVE_MS;
    }
    pthread_mutex_unlock(&mutex);
}

void gameLink_status(struct gameLinkStatus *status)
{
    memset(status, 0, sizeof(*status));
    pthread_mutex_lock(&mutex);
    if ((radioGame != NULL) && !radioGame->closing) {
        const struct gameSession *s = &radioGame->session;
        status->offer = s->offer;
        status->error = s->error;
        memcpy(status->peer, s->peer, sizeof(status->peer));
        status->state = s->state;
        status->tries = s->tries;
        status->host = s->host;
        status->busy = radioGame->busy;
        status->waiting = s->outFull;
    }
    pthread_mutex_unlock(&mutex);
}

int gameLink_send(const uint8_t *data, const size_t len, const uint32_t now)
{
    int ret = -ENOTCONN;

    pthread_mutex_lock(&mutex);
    if (radioGame != NULL)
        ret = gameSession_send(&radioGame->session, data, len, now);
    pthread_mutex_unlock(&mutex);

    return ret;
}

bool gameLink_take(uint8_t *data, size_t *len)
{
    pthread_mutex_lock(&mutex);
    const bool ret = (radioGame != NULL)
                  && gameSession_take(&radioGame->session, data, len);
    pthread_mutex_unlock(&mutex);

    return ret;
}

/*
 * Two radios answer each other within a second: the channel only has to be
 * quiet for a moment. rtx calls, so without the mutex.
 */
static bool channelQuiet(void)
{
#ifdef CONFIG_RSSI_CAL
    if (rtx_getRssi() >= state.settings.sqlDbm)
        return false;
#endif

    return !rtx_isTransmitting() && !rtx_rxActivity() && !rtx_rxSquelchOpen();
}

/*
 * Give the rtx thread the next packet, with the mutex taken.
 */
static void queueNext(const uint32_t now)
{
    struct linkPacket *tx = &radioGame->tx;

    tx->len = gameSession_next(&radioGame->session, tx->data, now);
    if (tx->len == 0)
        return;

    memcpy(tx->peer, radioGame->session.peer, sizeof(tx->peer));
    if (radioGame->session.state == GAME_SESSION_INVITING)
        tx->peer[0] = '\0';
    radioGame->quiet = 0;
}

void gameLink_poll(const uint32_t now)
{
    if (radioGame == NULL)
        return;

    const bool look = (int32_t)(now - radioGame->lookAt) >= 0;
    const bool quiet = look && channelQuiet();

    pthread_mutex_lock(&mutex);
    if (radioGame->rx.len > 0) {
        gameSession_packet(&radioGame->session, radioGame->rx.peer,
                           radioGame->rx.data, radioGame->rx.len, now);
        radioGame->rx.len = 0;
    }

    if (look) {
        radioGame->lookAt = now + QUIET_LOOK_MS;
        if (quiet)
            radioGame->quietAt = now;
        radioGame->busy = (now - radioGame->quietAt) >= BUSY_MS;
        radioGame->quiet = quiet ? (radioGame->quiet + 1) : 0;
        if (radioGame->quiet > QUIET_LOOKS)
            radioGame->quiet = QUIET_LOOKS;
    }
    if ((radioGame->tx.len == 0) && (radioGame->quiet >= QUIET_LOOKS))
        queueNext(now);

    if (radioGame->closing
        && (((radioGame->tx.len == 0) && !radioGame->session.leaving)
            || ((int32_t)(now - radioGame->freeAt) >= 0))) {
        free(radioGame);
        radioGame = NULL;
    }
    pthread_mutex_unlock(&mutex);
}

/*
 * A packet from the air for gameLink_poll().
 */
static void received(const char *peer, const uint8_t *data, const size_t len)
{
    if ((len == 0) || (len > GAME_PACKET_MAX))
        return;

    pthread_mutex_lock(&mutex);
    if ((radioGame != NULL) && (radioGame->rx.len == 0)) {
        strncpy(radioGame->rx.peer, peer, sizeof(radioGame->rx.peer) - 1);
        memcpy(radioGame->rx.data, data, len);
        radioGame->rx.len = len;
    }
    pthread_mutex_unlock(&mutex);
}

/*
 * Take the packet to send.
 */
static bool take(struct linkPacket *pkt)
{
    pthread_mutex_lock(&mutex);
    const bool ret = (radioGame != NULL) && (radioGame->tx.len > 0);
    if (ret) {
        *pkt = radioGame->tx;
        radioGame->tx.len = 0;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

/*
 * AX.25
 */

void gameLink_rxAx25(const struct ax25_address *destination,
                     const struct ax25_address *source,
                     const uint8_t *information, const size_t len)
{
    char peer[GAME_PEER_SIZE];

    (void)destination; // The number of the game tells whom it is for
    if ((len <= AX25_PREFIX_BYTES)
        || (memcmp(information, AX25_PREFIX, AX25_PREFIX_BYTES) != 0))
        return;

    if (source->ssid != 0)
        sniprintf(peer, sizeof(peer), "%s-%u", source->callsign, source->ssid);
    else
        sniprintf(peer, sizeof(peer), "%s", source->callsign);
    received(peer, information + AX25_PREFIX_BYTES, len - AX25_PREFIX_BYTES);
}

size_t gameLink_takeAx25(struct ax25_address *destination, uint8_t *information,
                         const size_t capacity)
{
    struct linkPacket pkt;

    if ((capacity < (AX25_PREFIX_BYTES + GAME_PACKET_MAX)) || !take(&pkt))
        return 0;

    memset(destination, 0, sizeof(*destination));
    if (pkt.peer[0] == '\0') {
        strncpy(destination->callsign, AX25_ALL, AX25_CALLSIGN_LENGTH);
    } else {
        const size_t call = strcspn(pkt.peer, "-");
        memcpy(destination->callsign, pkt.peer,
               (call < AX25_CALLSIGN_LENGTH) ? call : AX25_CALLSIGN_LENGTH);
        if (pkt.peer[call] == '-')
            destination->ssid = atoi(&pkt.peer[call + 1]) & AX25_SSID_MASK;
    }

    memcpy(information, AX25_PREFIX, AX25_PREFIX_BYTES);
    memcpy(information + AX25_PREFIX_BYTES, pkt.data, pkt.len);
    return AX25_PREFIX_BYTES + pkt.len;
}

/*
 * M17: base64 after the prefix
 */

bool gameLink_rxText(const char *source, const char *text)
{
    uint8_t data[GAME_PACKET_MAX];

    if (strncmp(text, TEXT_PREFIX, TEXT_PREFIX_BYTES) != 0)
        return false;

    const int len = base64_decode(text + TEXT_PREFIX_BYTES, data, sizeof(data));
    if (len > 0)
        received(source, data, len);
    return true;
}

bool gameLink_textPending(void)
{
    pthread_mutex_lock(&mutex);
    const bool ret = (radioGame != NULL) && (radioGame->tx.len > 0);
    pthread_mutex_unlock(&mutex);

    return ret;
}

bool gameLink_takeText(char destination[GAME_PEER_SIZE], char *text)
{
    struct linkPacket pkt;

    if (!take(&pkt))
        return false;

    memcpy(destination, pkt.peer, GAME_PEER_SIZE);
    memcpy(text, TEXT_PREFIX, TEXT_PREFIX_BYTES);
    base64_encode(pkt.data, pkt.len, text + TEXT_PREFIX_BYTES);
    return true;
}

/*
 * IP over DMR
 */

void gameLink_rxDmr(const struct dmrDataPacket *pkt, const uint32_t ownId)
{
    char peer[GAME_PEER_SIZE];
    const uint8_t *data;
    uint16_t port;
    size_t len;

    if ((pkt->src == ownId) || (!pkt->group && (pkt->dst != ownId))
        || !dmrUdp_unwrap(pkt, &port, &data, &len)
        || (port != GAME_LINK_UDP_PORT))
        return;

    sniprintf(peer, sizeof(peer), "%lu", (unsigned long)pkt->src);
    received(peer, data, len);
}

bool gameLink_takeDmr(struct dmrDataPacket *pkt, const uint32_t ownId,
                      const uint32_t contact, const bool isPrivate)
{
    struct linkPacket out;

    if (!take(&out))
        return false;

    const bool toAll = (out.peer[0] == '\0');
    const uint32_t dst = toAll ? contact : strtoul(out.peer, NULL, 10);
    memcpy(pkt->data + DMR_UDP_HEADER_BYTES, out.data, out.len);
    if (toAll && !isPrivate)
        dmrUdp_wrapGroup(pkt, out.len, ownId, dst, GAME_LINK_UDP_PORT, ipId++);
    else
        dmrUdp_wrap(pkt, out.len, ownId, dst, GAME_LINK_UDP_PORT, ipId++);
    return true;
}
