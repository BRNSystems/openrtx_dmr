/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/xfer.h"
#include "protocols/data/dmr_udp.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/file_browser.h"
#include "core/fs.h"
#include "core/fs_path.h"
#include "core/state.h"
#include "protocols/data/fileshare.h"
#include "rtx/rtx.h"

#define PART_SUFFIX ".part"

/**
 * A packet waiting for the other thread.
 */
struct xferPacket {
    uint32_t peer;                      ///< Sender, or destination.
    uint16_t len;                       ///< Bytes of data.
    bool full;                          ///< Holds a packet.
    bool group;                         ///< For, or sent to, a talkgroup.
    uint8_t data[FILEXFER_PACKET_MAX];
};

/*
 * The buffers, on the heap while a transfer runs or receiving is on.
 */
struct xferSession {
    struct filexferTx tx;
    struct filexferRx rx;
    struct fileshareTx share;            ///< Instead of tx, for many.
    struct fileshareRx *shareRx;         ///< Allocated by its first packet.
    struct xferPacket txOut;             ///< To the radio.
    struct xferPacket rxIn;              ///< From the radio.
    struct fsFile *file;                 ///< The source, or the part file.
    uint32_t dst;                        ///< Receiver of our send.
    bool sending;                        ///< tx or share is in use.
    bool sharing;                        ///< It is share.
    bool txFailed;                       ///< The radio could not send.
    int16_t txError;                     ///< Why.
    char final[FS_PATH_MAX + 1];         ///< Path of the received file.
    char part[FS_PATH_MAX + 1 + sizeof(PART_SUFFIX)]; ///< While it arrives.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t work = PTHREAD_MUTEX_INITIALIZER; ///< One at a time.
static struct xferSession *xs; ///< Under mutex, freed only by xfer_poll().
static struct xferStatus last; ///< Under mutex.
static bool cancelAsked;       ///< Under mutex, done by xfer_poll().

/*
 * The sender's file.
 */
static int sourceRead(void *ctx, uint32_t offset, void *buf, size_t len)
{
    struct xferSession *s = ctx;
    int ret = fs_seek(s->file, offset);

    return (ret < 0) ? ret : fs_read(s->file, buf, len);
}

static int sinkOpen(void *ctx, const char *name, uint32_t size);
static int sinkWrite(void *ctx, const void *buf, size_t len);
static int sinkClose(void *ctx, bool keep);

static const struct filexferIo sourceIo = {
    .read = sourceRead,
};

static const struct filexferIo sinkIo = {
    .open = sinkOpen,
    .write = sinkWrite,
    .close = sinkClose,
};

/*
 * "name" to "name-N" before the last dot, N from 1, until it is free.
 */
static int uniquePath(char *path, const size_t size, const char *name)
{
    struct fsInfo info;
    const char *dot = strrchr(name, '.');
    const int stem = ((dot != NULL) && (dot != name)) ? (int)(dot - name) :
                                                        (int)strlen(name);

    int ret = fspath_join(path, size, XFER_INBOX, name);
    for (int n = 1; (ret == 0) && (fs_stat(path, &info) == 0); n++) {
        if (n > XFER_UNIQUE_MAX)
            return -EEXIST;
        snprintf(path, size, "%s/%.*s-%d%s", XFER_INBOX, stem, name, n,
                 name + stem);
    }

    return ret;
}

static int sinkOpen(void *ctx, const char *name, uint32_t size)
{
    struct xferSession *s = ctx;
    uint32_t free = 0;

    int ret = fs_isMounted() ? 0 : -ENODEV;
    if (ret == 0)
        ret = fbrowser_freeBytes(&free);
    if ((ret == 0) && (free < (size + XFER_FREE_MARGIN)))
        ret = -ENOSPC;
    if (ret == 0) {
        ret = fs_mkdir(XFER_INBOX);
        ret = (ret == -EEXIST) ? 0 : ret;
    }
    if (ret == 0)
        ret = uniquePath(s->final, sizeof(s->final), name);
    if (ret < 0)
        return ret;

    snprintf(s->part, sizeof(s->part), "%s" PART_SUFFIX, s->final);
    return fs_open(&s->file, s->part, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
}

static int sinkWrite(void *ctx, const void *buf, size_t len)
{
    struct xferSession *s = ctx;
    const int ret = fs_write(s->file, buf, len);

    if (ret < 0)
        return ret;

    return (ret == (int)len) ? 0 : -ENOSPC;
}

static int sinkClose(void *ctx, bool keep)
{
    struct xferSession *s = ctx;
    int ret = fs_close(s->file);

    s->file = NULL;
    if (keep && (ret == 0))
        ret = fs_rename(s->part, s->final);
    if (!keep || (ret < 0))
        fs_remove(s->part);

    return ret;
}

/*
 * Status
 */

static void setStatus(const struct xferSession *s, const uint8_t state,
                      const int err)
{
    pthread_mutex_lock(&mutex);
    last.state = state;
    last.error = (int16_t)err;
    last.group = false;
    if (s->sending && s->sharing) {
        last.direction = XFER_SEND;
        last.group = true;
        last.peer = s->dst;
        last.chunk = s->share.sent;
        last.count = s->share.total;
        last.retries = 0;
        strncpy(last.name, s->tx.name, sizeof(last.name) - 1);
    } else if (s->sending) {
        last.direction = XFER_SEND;
        last.peer = s->dst;
        last.chunk = s->tx.chunk;
        last.count = s->tx.count;
        last.retries = s->tx.retries;
        strncpy(last.name, s->tx.name, sizeof(last.name) - 1);
    } else {
        last.direction = XFER_RECEIVE;
        last.peer = s->rx.peer;
        last.chunk = s->rx.next;
        last.count = s->rx.count;
        last.retries = 0;
        strncpy(last.name, s->rx.name, sizeof(last.name) - 1);
    }
    if ((state == FILEXFER_DONE) || (state == FILEXFER_FAILED))
        last.generation++;
    pthread_mutex_unlock(&mutex);
}

static bool busy(void)
{
    return (last.state == FILEXFER_ACTIVE);
}

void xfer_status(struct xferStatus *status)
{
    pthread_mutex_lock(&mutex);
    *status = last;
    pthread_mutex_unlock(&mutex);
}

void xfer_dismiss(void)
{
    pthread_mutex_lock(&mutex);
    if (last.state != FILEXFER_ACTIVE)
        last.state = FILEXFER_IDLE;
    pthread_mutex_unlock(&mutex);
}

/*
 * Start and end
 */

static int sendLocked(const char *path, const uint32_t dst, const uint32_t now,
                      const int sparePercent);

int xfer_send(const char *path, const uint32_t dst, const uint32_t now)
{
    pthread_mutex_lock(&work);
    const int ret = sendLocked(path, dst, now, 0);
    pthread_mutex_unlock(&work);

    return ret;
}

int xfer_share(const char *path, const uint32_t group, const uint8_t percent,
               const uint32_t now)
{
    pthread_mutex_lock(&work);
    const int ret = sendLocked(path, group, now, percent);
    pthread_mutex_unlock(&work);

    return ret;
}

/*
 * The name is kept in tx for the status in both cases.
 */
static int beginTx(struct xferSession *s, const char *path, const uint32_t size,
                   const uint32_t now, const int sparePercent)
{
    const char *name = fspath_name(path);

    if (sparePercent == 0)
        return filexferTx_begin(&s->tx, &sourceIo, s, name, size,
                                (uint16_t)now);

    memset(s->tx.name, 0, sizeof(s->tx.name));
    strncpy(s->tx.name, name, FILEXFER_NAME_MAX);
    return fileshareTx_begin(&s->share, &sourceIo, s, name, size, (uint16_t)now,
                             (uint8_t)sparePercent);
}

static bool receiving(const struct xferSession *s)
{
    return (s->rx.state == FILEXFER_ACTIVE)
        || ((s->shareRx != NULL) && (s->shareRx->state == FILEXFER_ACTIVE));
}

/*
 * Send to a radio, or with spare pieces to a talkgroup.
 */
static int sendLocked(const char *path, const uint32_t dst, const uint32_t now,
                      const int sparePercent)
{
    struct fsInfo info;
    struct xferSession *s;
    int ret;

    pthread_mutex_lock(&mutex);
    ret = busy() ? -EBUSY : 0;
    pthread_mutex_unlock(&mutex);
    if (ret < 0)
        return ret;

    ret = fs_stat(path, &info);
    if (ret < 0)
        return ret;
    if ((info.type != FS_TYPE_FILE) || (dst == 0))
        return -EINVAL;
    if (info.size > FILEXFER_SIZE_MAX)
        return -EFBIG;

    // The session of the receiver may be there already
    s = xs;
    if (s == NULL) {
        s = calloc(1, sizeof(*s));
        if (s == NULL)
            return -ENOMEM;
        filexferRx_init(&s->rx, &sinkIo, s);
    } else if (receiving(s)) {
        return -EBUSY;
    }

    ret = fs_open(&s->file, path, FS_O_READ);
    if (ret == 0)
        ret = beginTx(s, path, info.size, now, sparePercent);
    if (ret < 0) {
        if (s->file != NULL)
            fs_close(s->file);
        s->file = NULL;
        if (xs == NULL)
            free(s);
        return ret;
    }

    s->dst = dst;
    s->sending = true;
    s->sharing = (sparePercent != 0);
    s->txFailed = false;
    s->txOut.full = false;
    s->rxIn.full = false;
    setStatus(s, FILEXFER_ACTIVE, 0);
    pthread_mutex_lock(&mutex);
    xs = s;
    pthread_mutex_unlock(&mutex);

    return 0;
}

void xfer_cancel(void)
{
    pthread_mutex_lock(&mutex);
    cancelAsked = busy();
    pthread_mutex_unlock(&mutex);
}

/*
 * Poll
 */

static void queueTx(struct xferSession *s, const uint32_t peer,
                    const bool group, const uint8_t *data, const size_t len)
{
    pthread_mutex_lock(&mutex);
    memcpy(s->txOut.data, data, len);
    s->txOut.len = (uint16_t)len;
    s->txOut.peer = peer;
    s->txOut.group = group;
    s->txOut.full = true;
    pthread_mutex_unlock(&mutex);
}

static bool txFree(struct xferSession *s)
{
    pthread_mutex_lock(&mutex);
    const bool ret = !s->txOut.full;
    pthread_mutex_unlock(&mutex);

    return ret;
}

static bool takeRx(struct xferSession *s, struct xferPacket *out)
{
    pthread_mutex_lock(&mutex);
    const bool ret = s->rxIn.full;
    if (ret) {
        *out = s->rxIn;
        s->rxIn.full = false;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

static void endSend(struct xferSession *s, const uint8_t result, const int err)
{
    fs_close(s->file);
    s->file = NULL;
    setStatus(s, result, err);
    pthread_mutex_lock(&mutex);
    s->sending = false;
    s->txFailed = false;
    // A chunk not yet sent is of no use now
    s->txOut.full = false;
    pthread_mutex_unlock(&mutex);
}

static void pollSend(struct xferSession *s, const uint32_t now)
{
    struct xferPacket in;
    uint8_t pkt[FILEXFER_PACKET_MAX];

    if (takeRx(s, &in) && (in.peer == s->dst))
        filexferTx_packet(&s->tx, in.data, in.len);

    pthread_mutex_lock(&mutex);
    if (s->txFailed && (s->tx.state == FILEXFER_ACTIVE)) {
        s->tx.state = FILEXFER_FAILED;
        s->tx.error = s->txError;
    }
    pthread_mutex_unlock(&mutex);

    if ((s->tx.state == FILEXFER_ACTIVE) && txFree(s)) {
        const size_t len = filexferTx_next(&s->tx, now, pkt, sizeof(pkt));
        if (len > 0)
            queueTx(s, s->dst, false, pkt, len);
    }

    if (s->tx.state == FILEXFER_ACTIVE) {
        setStatus(s, FILEXFER_ACTIVE, 0);
        return;
    }

    endSend(s, s->tx.state, s->tx.error);
}

/*
 * As pollSend(), for many: nobody answers.
 */
static void pollShare(struct xferSession *s)
{
    struct fileshareTx *tx = &s->share;
    uint8_t pkt[FILEXFER_PACKET_MAX];

    pthread_mutex_lock(&mutex);
    if (s->txFailed && (tx->state == FILEXFER_ACTIVE)) {
        tx->state = FILEXFER_FAILED;
        tx->error = s->txError;
    }
    pthread_mutex_unlock(&mutex);

    if ((tx->state == FILEXFER_ACTIVE) && txFree(s)) {
        const size_t len = fileshareTx_next(tx, pkt, sizeof(pkt));
        if (len > 0)
            queueTx(s, s->dst, true, pkt, len);
    }

    if (tx->state == FILEXFER_ACTIVE)
        setStatus(s, FILEXFER_ACTIVE, 0);
    else
        endSend(s, tx->state, tx->error);
}

/*
 * Tell the state of the file for many that arrives, or has just ended.
 */
static void showShare(const struct xferSession *s)
{
    const struct fileshareRx *rx = s->shareRx;
    const bool done = (rx->state == FILEXFER_DONE);

    pthread_mutex_lock(&mutex);
    last.state = rx->state;
    last.error = rx->error;
    last.direction = XFER_RECEIVE;
    last.group = true;
    last.peer = rx->peer;
    last.count = rx->count;
    last.chunk = done ? rx->count : fileshareRx_pieces(rx);
    last.retries = 0;
    memset(last.name, 0, sizeof(last.name));
    strncpy(last.name, done ? fspath_name(s->final) : rx->name,
            sizeof(last.name) - 1);
    if (rx->state != FILEXFER_ACTIVE)
        last.generation++;
    pthread_mutex_unlock(&mutex);
}

static bool sharedArriving(const struct xferSession *s)
{
    return (s->shareRx != NULL) && (s->shareRx->state == FILEXFER_ACTIVE);
}

/*
 * A packet of a file for many. Its buffer is there from the first one until
 * receiving is switched off: it remembers which file has ended.
 */
static void receiveShare(struct xferSession *s, const struct xferPacket *in,
                         const uint32_t now, const bool rxEnabled)
{
    // The file and its paths are of one transfer at a time
    if ((!rxEnabled && !sharedArriving(s)) || (s->rx.state == FILEXFER_ACTIVE))
        return;

    if (s->shareRx == NULL) {
        s->shareRx = malloc(sizeof(*s->shareRx));
        if (s->shareRx == NULL)
            return;
        fileshareRx_init(s->shareRx, &sinkIo, s);
    }

    const uint8_t before = s->shareRx->state;
    fileshareRx_packet(s->shareRx, in->peer, now, in->data, in->len);
    if ((before != FILEXFER_ACTIVE) && !sharedArriving(s))
        return;

    showShare(s);
}

static void pollReceive(struct xferSession *s, const uint32_t now,
                        const bool rxEnabled)
{
    struct xferPacket in;
    uint8_t reply[FILEXFER_HEADER];

    // Packets wait until the answer has room, and are dropped when the
    // setting is off and no file is arriving
    if (!takeRx(s, &in))
        in.len = 0;
    if ((in.len > 0) && in.group) {
        receiveShare(s, &in, now, rxEnabled);
    } else if ((in.len > 0) && (rxEnabled || (s->rx.state == FILEXFER_ACTIVE))
               && !sharedArriving(s) && txFree(s)) {
        const size_t len = filexferRx_packet(&s->rx, in.peer, now, in.data,
                                             in.len, reply, sizeof(reply));
        if (len > 0)
            queueTx(s, in.peer, false, reply, len);
    }

    if (sharedArriving(s)) {
        fileshareRx_tick(s->shareRx, now);
        if (!sharedArriving(s))
            showShare(s);
        return;
    }

    filexferRx_tick(&s->rx, now);
    if (s->rx.state == FILEXFER_ACTIVE) {
        setStatus(s, FILEXFER_ACTIVE, 0);
    } else if (s->rx.state != FILEXFER_IDLE) {
        if (s->rx.state == FILEXFER_DONE) {
            strncpy(s->rx.name, fspath_name(s->final), FILEXFER_NAME_MAX);
            s->rx.name[FILEXFER_NAME_MAX] = '\0';
        }
        setStatus(s, s->rx.state, s->rx.error);
        s->rx.state = FILEXFER_IDLE;
    }
}

static void pollLocked(const uint32_t now, const bool rxEnabled);

void xfer_poll(const uint32_t now, const bool rxEnabled)
{
    pthread_mutex_lock(&work);
    pollLocked(now, rxEnabled);
    pthread_mutex_unlock(&work);
}

static void pollLocked(const uint32_t now, const bool rxEnabled)
{
    struct xferSession *s = xs;

    if (s == NULL) {
        if (!rxEnabled)
            return;
        s = calloc(1, sizeof(*s));
        if (s == NULL)
            return;
        filexferRx_init(&s->rx, &sinkIo, s);
        pthread_mutex_lock(&mutex);
        xs = s;
        pthread_mutex_unlock(&mutex);
    }

    pthread_mutex_lock(&mutex);
    const bool cancel = cancelAsked;
    cancelAsked = false;
    pthread_mutex_unlock(&mutex);
    if (cancel && s->sending && s->sharing)
        fileshareTx_cancel(&s->share);
    else if (cancel && s->sending)
        filexferTx_cancel(&s->tx);
    else if (cancel && sharedArriving(s)) {
        fileshareRx_cancel(s->shareRx);
        showShare(s);
    }
    else if (cancel)
        filexferRx_cancel(&s->rx);

    if (s->sending && s->sharing)
        pollShare(s);
    else if (s->sending)
        pollSend(s, now);
    else
        pollReceive(s, now, rxEnabled);

    // Nothing to do and nothing wanted: the buffers go, after the last ACK
    const bool active = s->sending || receiving(s);
    if (!rxEnabled && !active && txFree(s)) {
        pthread_mutex_lock(&mutex);
        xs = NULL;
        pthread_mutex_unlock(&mutex);
        free(s->shareRx);
        free(s);
    }
}

/*
 * The rtx thread's side
 */

void xfer_rxPacket(const struct dmrDataPacket *pkt, const uint32_t ownId)
{
    const uint8_t *data = pkt->data;
    size_t len = pkt->len;
    uint16_t port = 0;

    if (pkt->sap != DMR_SAP_PROPRIETARY) {
        if (!dmrUdp_unwrap(pkt, &port, &data, &len) || (port != XFER_UDP_PORT))
            return;
    }

    if ((!pkt->group && (pkt->dst != ownId)) || (pkt->src == ownId)
        || (len < FILEXFER_HEADER) || (len > FILEXFER_PACKET_MAX)
        || (data[0] != 'R') || (data[1] != 'F'))
        return;

    // Talkgroups get files for many, single radios the others
    if (pkt->group != fileshare_isPacket(data, len))
        return;

    pthread_mutex_lock(&mutex);
    if ((xs != NULL) && !xs->rxIn.full) {
        memcpy(xs->rxIn.data, data, len);
        xs->rxIn.len = len;
        xs->rxIn.peer = pkt->src;
        xs->rxIn.group = pkt->group;
        xs->rxIn.full = true;
    }
    pthread_mutex_unlock(&mutex);
}

bool xfer_takeTx(struct dmrDataPacket *pkt)
{
    bool ret = false;

    pthread_mutex_lock(&mutex);
    if ((xs != NULL) && xs->txOut.full) {
        pkt->dst = xs->txOut.peer;
        pkt->len = xs->txOut.len;
        pkt->sap = DMR_SAP_PROPRIETARY;
        pkt->group = xs->txOut.group;
        pkt->format = DMR_DATA_UNCONFIRMED;
        pkt->rate = DMR_DATA_RATE12;
        pkt->reply = !xs->sending;
        memcpy(pkt->data, xs->txOut.data, xs->txOut.len);
        xs->txOut.full = false;
        ret = true;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

void xfer_toUdp(struct dmrDataPacket *pkt, const uint32_t ownId)
{
    static uint16_t ipId;
    const size_t len = pkt->len;

    memmove(pkt->data + DMR_UDP_HEADER_BYTES, pkt->data, len);
    if (pkt->group)
        dmrUdp_wrapGroup(pkt, len, ownId, pkt->dst, XFER_UDP_PORT, ipId++);
    else
        dmrUdp_wrap(pkt, len, ownId, pkt->dst, XFER_UDP_PORT, ipId++);
}

void xfer_txFailed(const int err)
{
    pthread_mutex_lock(&mutex);
    if (xs != NULL) {
        xs->txFailed = true;
        xs->txError = (int16_t)err;
    }
    pthread_mutex_unlock(&mutex);
}

int xfer_canSend(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    const uint8_t mode = state.channel.mode;

    // Not DMR2
    const bool isTuned = (status.opMode == mode) || (status.rxAllHome == mode);
    if (!isTuned || (mode == OPMODE_DMR2)
        || !rtx_carriesIp(mode))
        return -ENOTSUP;
    if (status.opStatus == TX)
        return -EBUSY;
    // Not uiTxDisable: the screens that send a file block the PTT
    if ((status.txDisable != 0) || state.channel.rx_only || state.txDisable
        || (state.settings.dmr_id == 0)
        || (state.settings.dmr_id > 0xFFFFFF))
        return -EPERM;

    return 0;
}
