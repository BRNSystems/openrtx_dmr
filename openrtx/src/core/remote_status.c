/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/remote_status.h"
#include "core/dmr_net.h"
#include "core/gps.h"
#include "core/ip_packet.h"
#include "core/net_air.h"
#include "core/net_services.h"
#include "core/netcard.h"
#include "core/sha256.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define NONCE_MS 60000 ///< From the status to the proof.
#define MS_PER_S 1000
#define STATION_MAX 0xFFFFFF
#define FLAG_MORE 0x01 ///< The status: more with the password.

/*
 * Where things are in a datagram.
 */
#define TYPE 2
#define NONCE_A 3
#define NONCE_B (NONCE_A + REMOTE_STATUS_NONCE)
#define NONCES_END (NONCE_B + REMOTE_STATUS_NONCE)
#define MAC_BYTES 16
#define STATUS_BYTES 6
#define DETAILS_BYTES 14
#define RESULT (NONCE_A + REMOTE_STATUS_NONCE)
#define ALL_STATUS (RESULT + 1)
#define ALL_DETAILS (ALL_STATUS + STATUS_BYTES)
#define ALL_MAC (ALL_DETAILS + DETAILS_BYTES)

enum remoteType {
    TYPE_ASK = 1,
    TYPE_STATUS = 2,
    TYPE_PROVE = 3,
    TYPE_ALL = 4,
};

enum remoteLength {
    ASK_BYTES = NONCE_A + REMOTE_STATUS_NONCE,
    STATUS_LENGTH = NONCES_END + STATUS_BYTES,
    PROVE_BYTES = NONCES_END + MAC_BYTES,
    REFUSED_BYTES = RESULT + 2,
    ALL_BYTES = ALL_MAC + MAC_BYTES,
};

/**
 * The asking side, on the heap while the screen is open.
 */
struct client {
    struct remoteAnswer answer;
    uint32_t station;
    uint32_t at;                             ///< Asked or sent, tick in ms.
    uint8_t len;                             ///< Bytes of out.
    uint8_t rxLen;                           ///< Bytes of rx, 0: none.
    bool all;
    bool changed;                            ///< Something new to show.
    uint8_t nonces[2 * REMOTE_STATUS_NONCE]; ///< Ours, theirs.
    uint8_t out[PROVE_BYTES];                ///< The payload to send.
    uint8_t rx[REMOTE_STATUS_MAX];           ///< The one received.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct client *cl; ///< Under the mutex.

static void putHeader(uint8_t *out, const uint8_t type)
{
    out[0] = 'R';
    out[1] = 'S';
    out[TYPE] = type;
}

static bool isType(const uint8_t *data, const size_t len, const uint8_t type,
                   const size_t expected)
{
    return (len == expected) && (data[0] == 'R') && (data[1] == 'S')
        && (data[TYPE] == type);
}

static void makeNonce(uint8_t *nonce)
{
    for (size_t i = 0; i < REMOTE_STATUS_NONCE; i += sizeof(uint32_t))
        putLe32(nonce + i, netServices_random());
}

/*
 * HMAC with the key of one exchange.
 *
 * @param asked: DMR ID of the asked radio.
 * @param nonces: both, as in a proof.
 * @param mac: SHA256_BYTES bytes.
 */
static void makeMac(const uint32_t asked, const uint8_t *nonces,
                    const void *data, const size_t len, uint8_t *mac)
{
    static const char label[] = "OpenRTX remote status";
    const char *password = state.settings.netPassword;
    struct hmacSha256 ctx;
    uint8_t id[4];

    putLe32(id, asked);
    hmacSha256_init(&ctx, password, strlen(password));
    hmacSha256_update(&ctx, label, sizeof(label) - 1);
    hmacSha256_update(&ctx, id, sizeof(id));
    hmacSha256_update(&ctx, nonces, 2 * REMOTE_STATUS_NONCE);
    hmacSha256_final(&ctx, mac);

    hmacSha256_init(&ctx, mac, SHA256_BYTES);
    hmacSha256_update(&ctx, data, len);
    hmacSha256_final(&ctx, mac);
}

static void makeProof(const uint32_t asked, const uint8_t *nonces, uint8_t *mac)
{
    makeMac(asked, nonces, "ask", 3, mac);
}

/*
 * The asked side
 */

static bool tellsAll(void)
{
    return (state.settings.remoteStatus == REMOTE_STATUS_ALL)
        && (state.settings.netPassword[0] != '\0');
}

static void putStatus(uint8_t *out)
{
    out[0] = tellsAll() ? FLAG_MORE : 0;
    out[1] = state.channel.mode;
    putLe32(out + 2, (uint32_t)(getTick() / MS_PER_S));
}

static void putDetails(uint8_t *out)
{
    const gps_t gps = state.gps_data;

    memset(out, 0, DETAILS_BYTES);
    putLe16(out, state.v_bat);
    out[2] = state.charge;
    if (gps_hasPosition(&gps) == false)
        return;
    out[3] = 1;
    putLe32(out + 4, gps.latitude);
    putLe32(out + 8, gps.longitude);
    putLe16(out + 12, gps.altitude);
}

static int giveStatus(struct remoteServer *s, const uint8_t *data,
                      const uint32_t now, uint8_t *out)
{
    // Kept for a while: others asking must not spoil a proof on its way
    if ((s->hasNonce == false) || ((now - s->nonceAt) >= NONCE_MS)) {
        makeNonce(s->nonce);
        s->nonceAt = now;
        s->hasNonce = true;
    }

    putHeader(out, TYPE_STATUS);
    memcpy(out + NONCE_A, data + NONCE_A, REMOTE_STATUS_NONCE);
    memcpy(out + NONCE_B, s->nonce, REMOTE_STATUS_NONCE);
    putStatus(out + NONCES_END);
    return STATUS_LENGTH;
}

static int refuse(const struct remoteServer *s, const uint8_t result,
                  const uint32_t now, uint8_t *out)
{
    out[RESULT] = result;
    out[RESULT + 1] = (netAuth_wait(&s->limit, now) + MS_PER_S - 1) / MS_PER_S;
    return REFUSED_BYTES;
}

static int giveAll(struct remoteServer *s, const uint8_t *data,
                   const uint32_t now, uint8_t *out)
{
    const uint32_t own = netAir_id(); // The one that was asked
    uint8_t mac[SHA256_BYTES];

    putHeader(out, TYPE_ALL);
    memcpy(out + NONCE_A, data + NONCE_A, REMOTE_STATUS_NONCE);
    if (netAuth_wait(&s->limit, now) != 0)
        return refuse(s, NET_AUTH_WAIT, now, out);

    makeProof(own, data + NONCE_A, mac);
    if (!sha256_same(mac, data + NONCES_END, MAC_BYTES)) {
        netAuth_failed(&s->limit, now);
        return refuse(s, NET_AUTH_REFUSED, now, out);
    }

    s->limit.failures = 0;
    s->hasNonce = false;
    out[RESULT] = NET_AUTH_ACCEPTED;
    putStatus(out + ALL_STATUS);
    putDetails(out + ALL_DETAILS);
    makeMac(own, data + NONCE_A, out, ALL_MAC, mac);
    memcpy(out + ALL_MAC, mac, MAC_BYTES);
    return ALL_BYTES;
}

int remoteStatus_serve(struct remoteServer *s, const uint8_t *data,
                       const size_t len, const uint32_t now, uint8_t *out)
{
    if (state.settings.remoteStatus == REMOTE_STATUS_OFF)
        return 0;
    if (isType(data, len, TYPE_ASK, ASK_BYTES))
        return giveStatus(s, data, now, out);
    if (!isType(data, len, TYPE_PROVE, PROVE_BYTES) || !tellsAll())
        return 0;

    // An old nonce is no wrong password: here is a new one
    if ((s->hasNonce == false) || ((now - s->nonceAt) >= NONCE_MS)
        || (memcmp(data + NONCE_B, s->nonce, REMOTE_STATUS_NONCE) != 0))
        return giveStatus(s, data, now, out);

    return giveAll(s, data, now, out);
}

/*
 * The asking side
 */

int remoteStatus_open(void)
{
    struct client *fresh = calloc(1, sizeof(*fresh));

    if (fresh == NULL)
        return -ENOMEM;

    pthread_mutex_lock(&mutex);
    free(cl);
    cl = fresh;
    pthread_mutex_unlock(&mutex);
    return 0;
}

void remoteStatus_close(void)
{
    pthread_mutex_lock(&mutex);
    free(cl);
    cl = NULL;
    pthread_mutex_unlock(&mutex);
}

int remoteStatus_ask(const uint32_t station, const bool all, const uint32_t now)
{
    const int ret = dmrNet_check();
    uint8_t nonce[REMOTE_STATUS_NONCE];

    if (ret != 0)
        return ret;
    if ((station == 0) || (station > STATION_MAX)
        || (station == state.settings.dmr_id))
        return -EINVAL;
    if (all && (state.settings.netPassword[0] == '\0'))
        return -ENODATA;

    makeNonce(nonce);
    pthread_mutex_lock(&mutex);
    if (cl != NULL) {
        memset(cl, 0, sizeof(*cl));
        cl->station = station;
        cl->all = all;
        cl->at = now;
        memcpy(cl->nonces, nonce, sizeof(nonce));
        putHeader(cl->out, TYPE_ASK);
        memcpy(cl->out + NONCE_A, nonce, sizeof(nonce));
        cl->len = ASK_BYTES;
        cl->answer.state = REMOTE_WAITING;
    }
    pthread_mutex_unlock(&mutex);

    return 0;
}

void remoteStatus_get(struct remoteAnswer *answer)
{
    memset(answer, 0, sizeof(*answer));
    pthread_mutex_lock(&mutex);
    if (cl != NULL)
        *answer = cl->answer;
    pthread_mutex_unlock(&mutex);
}

static void done(const int error)
{
    cl->answer.state = REMOTE_DONE;
    cl->answer.error = error;
    cl->changed = true;
}

static void readStatus(const uint8_t *data)
{
    cl->answer.mode = data[1];
    cl->answer.uptime = getLe32(data + 2);
    cl->answer.hasStatus = true;
    cl->changed = true;
}

/*
 * The first answer. For the rest the password has to be proven, once.
 */
static void statusCame(const uint32_t now)
{
    const uint8_t *status = cl->rx + NONCES_END;
    uint8_t mac[SHA256_BYTES];

    if (cl->out[TYPE] != TYPE_ASK) {
        done(-ESTALE);
        return;
    }
    readStatus(status);
    if (cl->all == false) {
        done(0);
        return;
    }
    if ((status[0] & FLAG_MORE) == 0) {
        done(-EOPNOTSUPP);
        return;
    }

    memcpy(cl->nonces + REMOTE_STATUS_NONCE, cl->rx + NONCE_B,
           REMOTE_STATUS_NONCE);
    makeProof(cl->station, cl->nonces, mac);
    putHeader(cl->out, TYPE_PROVE);
    memcpy(cl->out + NONCE_A, cl->nonces, sizeof(cl->nonces));
    memcpy(cl->out + NONCES_END, mac, MAC_BYTES);
    cl->len = PROVE_BYTES;
    cl->at = now;
    cl->answer.state = REMOTE_WAITING;
}

static void allCame(void)
{
    const uint8_t *details = cl->rx + ALL_DETAILS;
    struct remoteAnswer *answer = &cl->answer;
    uint8_t mac[SHA256_BYTES];

    // Forged: the right one may still come
    makeMac(cl->station, cl->nonces, cl->rx, ALL_MAC, mac);
    if ((cl->rx[RESULT] != NET_AUTH_ACCEPTED)
        || !sha256_same(mac, cl->rx + ALL_MAC, MAC_BYTES))
        return;

    readStatus(cl->rx + ALL_STATUS);
    answer->battery = getLe16(details);
    answer->percent = details[2];
    answer->hasPosition = (details[3] != 0);
    answer->latitude = (int32_t)getLe32(details + 4);
    answer->longitude = (int32_t)getLe32(details + 8);
    answer->altitude = (int16_t)getLe16(details + 12);
    answer->hasDetails = true;
    done(0);
}

static void received(const uint32_t now)
{
    const size_t len = cl->rxLen;

    cl->rxLen = 0;
    if ((cl->answer.state != REMOTE_SENT) || (len < REFUSED_BYTES)
        || (memcmp(cl->rx + NONCE_A, cl->nonces, REMOTE_STATUS_NONCE) != 0))
        return;

    if (isType(cl->rx, len, TYPE_STATUS, STATUS_LENGTH))
        statusCame(now);
    else if (cl->out[TYPE] != TYPE_PROVE)
        return;
    else if (isType(cl->rx, len, TYPE_ALL, ALL_BYTES))
        allCame();
    else if (isType(cl->rx, len, TYPE_ALL, REFUSED_BYTES))
        done((cl->rx[RESULT] == NET_AUTH_WAIT) ? -EAGAIN : -EACCES);
}

bool remoteStatus_poll(const uint32_t now)
{
    const int check = (cl != NULL) ? dmrNet_check() : 0;
    bool changed = false;

    pthread_mutex_lock(&mutex);
    if (cl != NULL) {
        const uint8_t asking = cl->answer.state;

        if (cl->rxLen != 0)
            received(now);
        else if ((asking == REMOTE_SENT)
                 && ((int32_t)(now - cl->at) >= REMOTE_STATUS_TIMEOUT_MS))
            done(-ETIMEDOUT);
        else if ((asking == REMOTE_WAITING) && (check != 0))
            done(check);
        changed = cl->changed;
        cl->changed = false;
    }
    pthread_mutex_unlock(&mutex);

    return changed;
}

bool remoteStatus_takeTx(struct dmrDataPacket *pkt, const uint32_t ownId,
                         const uint32_t now)
{
    bool taken = false;

    pthread_mutex_lock(&mutex);
    if ((cl != NULL) && (cl->answer.state == REMOTE_WAITING)) {
        memset(pkt, 0, sizeof(*pkt));
        memcpy(pkt->data + IP_PACKET_HEADER + IP_PACKET_UDP_HEADER, cl->out,
               cl->len);
        ipPacket_finishUdp(pkt, ownId, NETCARD_IP(cl->station),
                           REMOTE_STATUS_PORT, REMOTE_STATUS_PORT, cl->len);
        cl->at = now;
        cl->answer.state = REMOTE_SENT;
        cl->changed = true;
        taken = true;
    }
    pthread_mutex_unlock(&mutex);

    return taken;
}

void remoteStatus_rx(const struct dmrDataPacket *pkt, const uint32_t ownId)
{
    const uint8_t *data;

    if ((cl == NULL) || pkt->group || (pkt->sap != DMR_SAP_IP)
        || (pkt->dst != ownId))
        return;
    const size_t size = ipPacket_length(pkt, ownId);
    if ((size == 0) || (pkt->data[IP_PACKET_PROTO] != IP_PROTO_UDP))
        return;
    const int len = ipPacket_udp(pkt->data, size, &data);
    if ((len <= 0) || (len > REMOTE_STATUS_MAX)
        || (getBe16(pkt->data + IP_PACKET_HEADER) != REMOTE_STATUS_PORT))
        return;

    pthread_mutex_lock(&mutex);
    if ((cl != NULL) && (pkt->src == cl->station) && (cl->rxLen == 0)) {
        memcpy(cl->rx, data, len);
        cl->rxLen = len;
    }
    pthread_mutex_unlock(&mutex);
}
