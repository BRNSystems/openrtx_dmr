/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FILEXFER_V1_HPP
#define FILEXFER_V1_HPP

#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstring>

#include "core/crc.h"
#include "protocols/data/filexfer.h"

/*
 * The file transfer engines of the first version, before resuming and
 * packing, as they were: for the tests that both versions understand each
 * other. Not to be changed.
 */
// clang-format off
namespace v1 {

enum filexferType {
    FILEXFER_DATA = 0,
    FILEXFER_ACK,
    FILEXFER_NAK,
};

enum filexferState {
    FILEXFER_IDLE = 0,
    FILEXFER_ACTIVE,
    FILEXFER_DONE,
    FILEXFER_FAILED,
};

struct filexferIo {
        int (*read)(void *ctx, uint32_t offset, void *buf, size_t len);

        int (*open)(void *ctx, const char *name, uint32_t size);

        int (*write)(void *ctx, const void *buf, size_t len);

        int (*close)(void *ctx, bool keep);
};

struct filexferHeader {
    uint16_t xfer;
    uint16_t chunk;
    uint16_t count;
    uint8_t type;
};

struct filexferTx {
    const struct filexferIo *io;
    void *ctx;
    uint32_t size;
    uint32_t crc;
    uint32_t sentAt;
    char name[FILEXFER_NAME_MAX + 1];
    uint16_t xfer;
    uint16_t count;
    uint16_t chunk;
    uint8_t retries;
    uint8_t state;
    bool sent;
    int16_t error;
};

struct filexferRx {
    const struct filexferIo *io;
    void *ctx;
    uint32_t size;
    uint32_t crc;
    uint32_t expect;
    uint32_t received;
    uint32_t lastAt;
    uint32_t peer;
    char name[FILEXFER_NAME_MAX + 1];
    uint16_t xfer;
    uint16_t count;
    uint16_t next;
    uint8_t state;
    bool complete;
    int16_t error;
};

size_t filexfer_encode(uint8_t *out, const size_t outSize,
                       const struct filexferHeader *head, const void *payload,
                       const size_t len);

int filexfer_decode(const uint8_t *pkt, const size_t len,
                    struct filexferHeader *head, const uint8_t **payload,
                    size_t *payloadLen);

uint16_t filexfer_chunkCount(const uint32_t size);

size_t filexfer_cleanName(char *out, const char *name, const size_t len);

int filexfer_fileCrc(const struct filexferIo *io, void *ctx,
                     const uint32_t size, uint32_t *crc);

int filexferTx_begin(struct filexferTx *tx, const struct filexferIo *io,
                     void *ctx, const char *name, const uint32_t size,
                     const uint16_t xfer);

size_t filexferTx_next(struct filexferTx *tx, const uint32_t now, uint8_t *out,
                       const size_t outSize);

void filexferTx_packet(struct filexferTx *tx, const uint8_t *pkt,
                       const size_t len);

void filexferTx_cancel(struct filexferTx *tx);

void filexferRx_init(struct filexferRx *rx, const struct filexferIo *io,
                     void *ctx);

size_t filexferRx_packet(struct filexferRx *rx, const uint32_t peer,
                         const uint32_t now, const uint8_t *pkt,
                         const size_t len, uint8_t *reply,
                         const size_t replySize);

void filexferRx_tick(struct filexferRx *rx, const uint32_t now);

void filexferRx_cancel(struct filexferRx *rx);

#define MAGIC_0 'R'
#define MAGIC_1 'F'

/*
 * Offsets in the packet, docs/specs/file-transfer.md.
 */
enum field {
    OFF_TYPE = 2,
    OFF_XFER = 3,
    OFF_CHUNK = 5,
    OFF_COUNT = 7,
    OFF_CRC = 9,
};

static void putLe16(uint8_t *p, const uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static uint16_t getLe16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static void putLe32(uint8_t *p, const uint32_t v)
{
    putLe16(p, (uint16_t)v);
    putLe16(p + 2, (uint16_t)(v >> 16));
}

static uint32_t getLe32(const uint8_t *p)
{
    return getLe16(p) | ((uint32_t)getLe16(p + 2) << 16);
}

static uint16_t packetCrc(const uint8_t *pkt, const size_t len)
{
    const uint16_t crc = crc_ccitt(pkt, OFF_CRC);

    return crc_ccittUpdate(crc, pkt + FILEXFER_HEADER,
                           len - FILEXFER_HEADER);
}

/*
 * Time difference, in ms, that survives the counter wrapping.
 */
static int32_t since(const uint32_t now, const uint32_t then)
{
    return (int32_t)(now - then);
}

size_t filexfer_encode(uint8_t *out, const size_t outSize,
                       const struct filexferHeader *head, const void *payload,
                       const size_t len)
{
    if ((FILEXFER_HEADER + len) > outSize)
        return 0;

    out[0] = MAGIC_0;
    out[1] = MAGIC_1;
    out[OFF_TYPE] = head->type;
    putLe16(out + OFF_XFER, head->xfer);
    putLe16(out + OFF_CHUNK, head->chunk);
    putLe16(out + OFF_COUNT, head->count);
    if (len > 0)
        memcpy(out + FILEXFER_HEADER, payload, len);
    putLe16(out + OFF_CRC, packetCrc(out, FILEXFER_HEADER + len));

    return FILEXFER_HEADER + len;
}

int filexfer_decode(const uint8_t *pkt, const size_t len,
                    struct filexferHeader *head, const uint8_t **payload,
                    size_t *payloadLen)
{
    if ((len < FILEXFER_HEADER) || (pkt[0] != MAGIC_0) || (pkt[1] != MAGIC_1))
        return -EINVAL;
    if (getLe16(pkt + OFF_CRC) != packetCrc(pkt, len))
        return -EBADMSG;

    head->type = pkt[OFF_TYPE];
    head->xfer = getLe16(pkt + OFF_XFER);
    head->chunk = getLe16(pkt + OFF_CHUNK);
    head->count = getLe16(pkt + OFF_COUNT);
    *payload = pkt + FILEXFER_HEADER;
    *payloadLen = len - FILEXFER_HEADER;

    return 0;
}

uint16_t filexfer_chunkCount(const uint32_t size)
{
    return (uint16_t)(1U + ((size + FILEXFER_CHUNK - 1U) / FILEXFER_CHUNK));
}

size_t filexfer_cleanName(char *out, const char *name, const size_t len)
{
    size_t n = 0;

    for (size_t i = 0; (i < len) && (n < FILEXFER_NAME_MAX); i++) {
        const unsigned char c = (unsigned char)name[i];
        if (c == '\0')
            break;
        const bool plain = isalnum(c) || (c == '.') || (c == '_')
                        || (c == '-');
        const bool keep = plain && ((n > 0) || (c != '.'));
        out[n] = keep ? (char)c : '_';
        n++;
    }
    out[n] = '\0';

    return n;
}

int filexfer_fileCrc(const struct filexferIo *io, void *ctx,
                     const uint32_t size, uint32_t *crc)
{
    uint8_t buf[FILEXFER_CHUNK];
    uint32_t sum = 0;

    for (uint32_t off = 0; off < size;) {
        const uint32_t want = ((size - off) < sizeof(buf)) ? (size - off) :
                                                             sizeof(buf);
        const int got = io->read(ctx, off, buf, want);
        if (got < 0)
            return got;
        if (got == 0)
            return -EIO;
        sum = crc_ieee32Update(sum, buf, (size_t)got);
        off += (uint32_t)got;
    }

    *crc = sum;
    return 0;
}

/*
 * Sender
 */

static void txFail(struct filexferTx *tx, const int err)
{
    tx->state = FILEXFER_FAILED;
    tx->error = (int16_t)err;
}

int filexferTx_begin(struct filexferTx *tx, const struct filexferIo *io,
                     void *ctx, const char *name, const uint32_t size,
                     const uint16_t xfer)
{
    memset(tx, 0, sizeof(*tx));
    if (size > FILEXFER_SIZE_MAX)
        return -EFBIG;

    tx->io = io;
    tx->ctx = ctx;
    tx->size = size;
    tx->xfer = xfer;
    tx->count = filexfer_chunkCount(size);
    strncpy(tx->name, name, FILEXFER_NAME_MAX);

    const int ret = filexfer_fileCrc(io, ctx, size, &tx->crc);
    if (ret < 0)
        return ret;

    tx->state = FILEXFER_ACTIVE;
    return 0;
}

/*
 * The packet of the current chunk.
 */
static size_t buildChunk(struct filexferTx *tx, uint8_t *out,
                         const size_t outSize)
{
    struct filexferHeader head = { tx->xfer, tx->chunk, tx->count, FILEXFER_DATA };
    uint8_t body[FILEXFER_CHUNK];
    size_t len;

    if (tx->chunk == 0) {
        const size_t nameLen = strlen(tx->name);
        putLe32(body, tx->size);
        putLe32(body + 4, tx->crc);
        memcpy(body + FILEXFER_META_BYTES, tx->name, nameLen);
        len = FILEXFER_META_BYTES + nameLen;
    } else {
        const uint32_t off = (uint32_t)(tx->chunk - 1U) * FILEXFER_CHUNK;
        const uint32_t left = tx->size - off;
        const uint32_t want = (left < FILEXFER_CHUNK) ? left : FILEXFER_CHUNK;
        const int got = tx->io->read(tx->ctx, off, body, want);

        if (got != (int)want) {
            txFail(tx, (got < 0) ? got : -EIO);
            return 0;
        }
        len = want;
    }

    return filexfer_encode(out, outSize, &head, body, len);
}

size_t filexferTx_next(struct filexferTx *tx, const uint32_t now, uint8_t *out,
                       const size_t outSize)
{
    if (tx->state != FILEXFER_ACTIVE)
        return 0;

    if (tx->sent) {
        if (since(now, tx->sentAt) < FILEXFER_ACK_TIMEOUT_MS)
            return 0;
        tx->retries++;
    }
    if (tx->retries > FILEXFER_RETRIES) {
        txFail(tx, -ETIMEDOUT);
        return 0;
    }

    const size_t len = buildChunk(tx, out, outSize);
    tx->sent = (len > 0);
    tx->sentAt = now;

    return len;
}

void filexferTx_packet(struct filexferTx *tx, const uint8_t *pkt,
                       const size_t len)
{
    struct filexferHeader head;
    const uint8_t *payload;
    size_t payloadLen;

    if ((tx->state != FILEXFER_ACTIVE)
        || (filexfer_decode(pkt, len, &head, &payload, &payloadLen) < 0)
        || (head.xfer != tx->xfer))
        return;

    if ((head.type == FILEXFER_NAK) && (head.chunk == FILEXFER_ABORT)) {
        txFail(tx, -ECONNABORTED);
    } else if ((head.type == FILEXFER_NAK) && (head.chunk == tx->chunk)) {
        tx->retries++;
        tx->sent = false; // Send it again at once
    } else if ((head.type == FILEXFER_ACK) && (head.chunk == tx->chunk)) {
        tx->chunk++;
        tx->retries = 0;
        tx->sent = false;
        if (tx->chunk >= tx->count)
            tx->state = FILEXFER_DONE;
    }
}

void filexferTx_cancel(struct filexferTx *tx)
{
    if (tx->state == FILEXFER_ACTIVE)
        txFail(tx, -ECANCELED);
}

/*
 * Receiver
 */

void filexferRx_init(struct filexferRx *rx, const struct filexferIo *io,
                     void *ctx)
{
    memset(rx, 0, sizeof(*rx));
    rx->io = io;
    rx->ctx = ctx;
}

static size_t answer(const struct filexferRx *rx, const uint16_t xfer,
                     const uint8_t type, const uint16_t chunk, uint8_t *reply,
                     const size_t replySize)
{
    const struct filexferHeader head = { xfer, chunk, rx->count, type };

    return filexfer_encode(reply, replySize, &head, NULL, 0);
}

static void rxFail(struct filexferRx *rx, const int err)
{
    if (rx->state == FILEXFER_ACTIVE)
        rx->io->close(rx->ctx, false);

    rx->state = FILEXFER_FAILED;
    rx->error = (int16_t)err;
}

static size_t rxAbort(struct filexferRx *rx, const uint16_t xfer, const int err,
                      uint8_t *reply, const size_t replySize)
{
    rxFail(rx, err);
    return answer(rx, xfer, FILEXFER_NAK, FILEXFER_ABORT, reply, replySize);
}

/*
 * The last chunk is in: the file is kept if its size and CRC-32 match.
 */
static size_t rxFinish(struct filexferRx *rx, const uint16_t xfer,
                       uint8_t *reply, const size_t replySize)
{
    if ((rx->received != rx->size) || (rx->crc != rx->expect))
        return rxAbort(rx, xfer, -EBADMSG, reply, replySize);

    const int ret = rx->io->close(rx->ctx, true);
    if (ret < 0) {
        rx->state = FILEXFER_FAILED;
        rx->error = (int16_t)ret;
        return answer(rx, xfer, FILEXFER_NAK, FILEXFER_ABORT, reply,
                      replySize);
    }

    rx->state = FILEXFER_DONE;
    rx->complete = true;
    return answer(rx, xfer, FILEXFER_ACK, rx->count - 1U, reply, replySize);
}

/*
 * A start: size, CRC-32 and name.
 */
static size_t rxStart(struct filexferRx *rx, const struct filexferHeader *head,
                      const uint8_t *body, const size_t bodyLen,
                      const uint32_t peer, const uint32_t now, uint8_t *reply,
                      const size_t replySize)
{
    uint32_t size = 0;
    char name[FILEXFER_NAME_MAX + 1];
    size_t nameLen = 0;

    memset(rx->name, 0, sizeof(rx->name));
    rx->xfer = head->xfer;
    rx->count = head->count;
    rx->peer = peer;
    rx->received = 0;
    rx->crc = 0;
    rx->error = 0;
    rx->state = FILEXFER_IDLE;
    rx->complete = false;

    if (bodyLen > FILEXFER_META_BYTES) {
        size = getLe32(body);
        rx->expect = getLe32(body + 4);
        nameLen = filexfer_cleanName(name, (const char *)body
                                               + FILEXFER_META_BYTES,
                                     bodyLen - FILEXFER_META_BYTES);
    }
    if (nameLen == 0)
        return rxAbort(rx, head->xfer, -EINVAL, reply, replySize);
    if ((size > FILEXFER_SIZE_MAX)
        || (head->count != filexfer_chunkCount(size)))
        return rxAbort(rx, head->xfer, -EFBIG, reply, replySize);

    const int ret = rx->io->open(rx->ctx, name, size);
    if (ret < 0)
        return rxAbort(rx, head->xfer, ret, reply, replySize);

    memcpy(rx->name, name, nameLen + 1);
    rx->size = size;
    rx->next = 1;
    rx->lastAt = now;
    rx->state = FILEXFER_ACTIVE;
    if (rx->count == 1)
        return rxFinish(rx, head->xfer, reply, replySize);

    return answer(rx, head->xfer, FILEXFER_ACK, 0, reply, replySize);
}

/*
 * The chunk expected: its bytes written, the file checked after the last.
 */
static size_t rxChunk(struct filexferRx *rx, const struct filexferHeader *head,
                      const uint8_t *body, const size_t bodyLen,
                      const uint32_t now, uint8_t *reply,
                      const size_t replySize)
{
    const uint32_t left = rx->size - rx->received;
    const uint32_t want = (left < FILEXFER_CHUNK) ? left : FILEXFER_CHUNK;

    if (bodyLen != want)
        return rxAbort(rx, head->xfer, -EMSGSIZE, reply, replySize);

    const int ret = rx->io->write(rx->ctx, body, bodyLen);
    if (ret < 0)
        return rxAbort(rx, head->xfer, ret, reply, replySize);

    rx->crc = crc_ieee32Update(rx->crc, body, bodyLen);
    rx->received += (uint32_t)bodyLen;
    rx->next++;
    rx->lastAt = now;
    if (rx->next == rx->count)
        return rxFinish(rx, head->xfer, reply, replySize);

    return answer(rx, head->xfer, FILEXFER_ACK, head->chunk, reply, replySize);
}

/*
 * The last chunk of the file received last, sent again: our ACK was lost.
 */
static bool rxRepeated(const struct filexferRx *rx,
                       const struct filexferHeader *head, const uint32_t peer,
                       const uint32_t now)
{
    return rx->complete && (peer == rx->peer) && (head->xfer == rx->xfer)
        && (head->count == rx->count) && (head->chunk == (rx->count - 1U))
        && (since(now, rx->lastAt) < FILEXFER_IDLE_TIMEOUT_MS);
}

size_t filexferRx_packet(struct filexferRx *rx, const uint32_t peer,
                         const uint32_t now, const uint8_t *pkt,
                         const size_t len, uint8_t *reply,
                         const size_t replySize)
{
    struct filexferHeader head;
    const uint8_t *body;
    size_t bodyLen;

    if ((filexfer_decode(pkt, len, &head, &body, &bodyLen) < 0)
        || (head.type != FILEXFER_DATA) || (head.count == 0)
        || (head.chunk >= head.count))
        return 0;

    if (rx->state != FILEXFER_ACTIVE) {
        if (rxRepeated(rx, &head, peer, now))
            return answer(rx, head.xfer, FILEXFER_ACK, head.chunk, reply,
                          replySize);
        if (head.chunk != 0)
            return 0;
        return rxStart(rx, &head, body, bodyLen, peer, now, reply, replySize);
    }

    if ((peer != rx->peer) || (head.xfer != rx->xfer)
        || (head.count != rx->count))
        return 0;

    if (head.chunk < rx->next) // Our ACK was lost
        return answer(rx, head.xfer, FILEXFER_ACK, head.chunk, reply,
                      replySize);
    if (head.chunk > rx->next)
        return 0;

    return rxChunk(rx, &head, body, bodyLen, now, reply, replySize);
}

void filexferRx_tick(struct filexferRx *rx, const uint32_t now)
{
    if ((rx->state == FILEXFER_ACTIVE)
        && (since(now, rx->lastAt) >= FILEXFER_IDLE_TIMEOUT_MS))
        rxFail(rx, -ETIMEDOUT);
}

void filexferRx_cancel(struct filexferRx *rx)
{
    if (rx->state == FILEXFER_ACTIVE)
        rxFail(rx, -ECANCELED);
}

} // namespace v1
// clang-format on

#endif // FILEXFER_V1_HPP
