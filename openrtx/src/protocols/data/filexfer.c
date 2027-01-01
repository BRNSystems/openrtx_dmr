/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/filexfer.h"
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "core/crc.h"
#include "core/lzpack.h"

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

uint16_t filexfer_progress(const uint32_t bytes)
{
    return filexfer_chunkCount(bytes);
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

/*
 * End a transfer, done or failed.
 */
static void txEnd(struct filexferTx *tx, const uint8_t result, const int err)
{
    free(tx->pack);
    tx->pack = NULL;
    tx->state = result;
    tx->error = (int16_t)err;
}

void filexferTx_fail(struct filexferTx *tx, const int err)
{
    if (tx->state == FILEXFER_ACTIVE)
        txEnd(tx, FILEXFER_FAILED, err);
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

    // Without the memory it goes as it is
    tx->pack = malloc(LZPACK_BUFFER);
    tx->state = FILEXFER_ACTIVE;
    return 0;
}

void filexferTx_again(struct filexferTx *tx, const uint32_t now,
                      const uint32_t wait)
{
    if (tx->state != FILEXFER_FAILED)
        return;

    tx->pack = malloc(LZPACK_BUFFER);
    tx->chunk = 0;
    tx->covers = 0;
    tx->error = 0;
    // As sent before, so that it is sent when its answer is overdue
    tx->sent = true;
    tx->sentAt = now + wait - FILEXFER_ACK_TIMEOUT_MS;
    tx->retries = FILEXFER_RETRIES - 1;
    tx->state = FILEXFER_ACTIVE;
}

/*
 * The start: what the file is. A version before reads no further than the NUL.
 */
static size_t buildStart(const struct filexferTx *tx, uint8_t *body)
{
    const size_t nameLen = strlen(tx->name);
    size_t len = FILEXFER_META_BYTES + nameLen;

    putLe32(body, tx->size);
    putLe32(body + 4, tx->crc);
    memcpy(body + FILEXFER_META_BYTES, tx->name, nameLen);
    body[len++] = '\0';
    body[len++] = (tx->pack != NULL) ? FILEXFER_CAN_PACK : 0;

    return len;
}

/*
 * Pack what follows of the file, if that takes more of it along than a chunk as
 * it is.
 *
 * @return the bytes of body, 0 for not packed, or a negative errno value.
 */
static int buildPacked(struct filexferTx *tx, uint8_t *body)
{
    const uint32_t known = (tx->offset < LZPACK_WINDOW) ? tx->offset :
                                                          LZPACK_WINDOW;
    const uint32_t left = tx->size - tx->offset;
    const uint32_t more = (left < LZPACK_BLOCK) ? left : LZPACK_BLOCK;
    size_t len = 0;

    const int got = tx->io->read(tx->ctx, tx->offset - known, tx->pack,
                                 known + more);
    if (got != (int)(known + more))
        return (got < 0) ? got : -EIO;

    const size_t used = lzpack_pack(tx->pack, known, known + more, body,
                                    FILEXFER_CHUNK, &len);
    const bool worth = (used > FILEXFER_CHUNK)
                    || ((used == left) && (len < used));
    if (!worth)
        return 0;

    tx->covers = (uint16_t)used;
    return (int)len;
}

/*
 * The packet of the current chunk.
 */
static size_t buildChunk(struct filexferTx *tx, uint8_t *out,
                         const size_t outSize)
{
    struct filexferHeader head = {
        .xfer = tx->xfer,
        .chunk = tx->chunk,
        .count = tx->count,
        .type = FILEXFER_DATA,
    };
    uint8_t body[FILEXFER_CHUNK];
    size_t len;

    if (tx->chunk == 0) {
        len = buildStart(tx, body);
        return filexfer_encode(out, outSize, &head, body, len);
    }

    int got = tx->packing ? buildPacked(tx, body) : 0;
    if (got > 0) {
        head.type = FILEXFER_PACKED;
        len = (size_t)got;
    } else if (got == 0) {
        const uint32_t left = tx->size - tx->offset;

        len = (left < FILEXFER_CHUNK) ? left : FILEXFER_CHUNK;
        got = tx->io->read(tx->ctx, tx->offset, body, len);
        if ((got >= 0) && (got != (int)len))
            got = -EIO;
        tx->covers = (uint16_t)len;
    }
    if (got < 0) {
        txEnd(tx, FILEXFER_FAILED, got);
        return 0;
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
        txEnd(tx, FILEXFER_FAILED, -ETIMEDOUT);
        return 0;
    }

    const size_t len = buildChunk(tx, out, outSize);
    tx->sent = (len > 0);
    tx->sentAt = now;

    return len;
}

/*
 * The start was acknowledged: go on with what the receiver has not got. One of
 * a version before says nothing, and has nothing.
 */
static void txStarted(struct filexferTx *tx, const uint8_t *body,
                      const size_t len)
{
    uint32_t next = 1;
    uint32_t offset = 0;
    bool packing = false;

    if (len >= FILEXFER_RESUME_BYTES) {
        next = getLe16(body);
        packing = (body[2] & FILEXFER_CAN_PACK) != 0;
        offset = getLe32(body + 3);
    }
    if ((next == 0) || (offset > tx->size) || (packing && (tx->pack == NULL)))
        return;

    tx->chunk = (uint16_t)next;
    tx->offset = offset;
    tx->packing = packing;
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
        txEnd(tx, FILEXFER_FAILED, -ECONNABORTED);
    } else if ((head.type == FILEXFER_NAK) && (head.chunk == tx->chunk)) {
        tx->retries++;
        tx->sent = false; // Send it again at once
    } else if ((head.type == FILEXFER_ACK) && (head.chunk == tx->chunk)) {
        if (tx->chunk == 0) {
            txStarted(tx, payload, payloadLen);
        } else {
            tx->chunk++;
            tx->offset += tx->covers;
        }
        if (tx->chunk == 0)
            return; // Its answer made no sense

        tx->retries = 0;
        tx->sent = false;
        if (tx->offset >= tx->size)
            txEnd(tx, FILEXFER_DONE, 0);
    }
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
    const struct filexferHeader head = {
        .xfer = xfer,
        .chunk = chunk,
        .count = rx->count,
        .type = type,
    };
    uint8_t body[FILEXFER_RESUME_BYTES];
    size_t len = 0;

    // The start: where to go on
    if ((type == FILEXFER_ACK) && (chunk == 0) && rx->extended) {
        putLe16(body, rx->next);
        body[2] = (rx->pack != NULL) ? FILEXFER_CAN_PACK : 0;
        putLe32(body + 3, rx->received);
        len = sizeof(body);
    }

    return filexfer_encode(reply, replySize, &head, body, len);
}

static void rxEnd(struct filexferRx *rx, const uint8_t result, const int err)
{
    free(rx->pack);
    rx->pack = NULL;
    rx->state = result;
    rx->error = (int16_t)err;
}

static void rxFail(struct filexferRx *rx, const int err, const uint8_t how)
{
    if (rx->state == FILEXFER_ACTIVE)
        rx->io->close(rx->ctx, how);

    rxEnd(rx, FILEXFER_FAILED, err);
}

static size_t rxAbort(struct filexferRx *rx, const uint16_t xfer, const int err,
                      uint8_t *reply, const size_t replySize)
{
    rxFail(rx, err, FILEXFER_DROP);
    return answer(rx, xfer, FILEXFER_NAK, FILEXFER_ABORT, reply, replySize);
}

/*
 * All bytes are in: the file is kept if its CRC-32 matches.
 */
static size_t rxFinish(struct filexferRx *rx,
                       const struct filexferHeader *head, uint8_t *reply,
                       const size_t replySize)
{
    if (rx->crc != rx->expect)
        return rxAbort(rx, head->xfer, -EBADMSG, reply, replySize);

    const int ret = rx->io->close(rx->ctx, FILEXFER_KEEP);
    if (ret < 0) {
        rxEnd(rx, FILEXFER_FAILED, ret);
        return answer(rx, head->xfer, FILEXFER_NAK, FILEXFER_ABORT, reply,
                      replySize);
    }

    rxEnd(rx, FILEXFER_DONE, 0);
    rx->complete = true;
    return answer(rx, head->xfer, FILEXFER_ACK, head->chunk, reply, replySize);
}

/*
 * Go on after the bytes of the file that are there: their CRC-32, and the last
 * of them to unpack with.
 */
static int rxResume(struct filexferRx *rx, const uint32_t have)
{
    const int ret = filexfer_fileCrc(rx->io, rx->ctx, have, &rx->crc);

    rx->received = have;
    rx->known = 0;
    if ((ret < 0) || (rx->pack == NULL) || (have == 0))
        return ret;

    rx->known = (have < LZPACK_WINDOW) ? have : LZPACK_WINDOW;
    const int got = rx->io->read(rx->ctx, have - rx->known, rx->pack,
                                 rx->known);
    return (got == (int)rx->known) ? 0 : -EIO;
}

/*
 * What the start says. Returns 0, or a negative errno value.
 */
static int rxReadStart(struct filexferRx *rx, const struct filexferHeader *head,
                       const uint8_t *body, const size_t bodyLen)
{
    if (bodyLen <= FILEXFER_META_BYTES)
        return -EINVAL;

    const char *raw = (const char *)body + FILEXFER_META_BYTES;
    const size_t rawLen = bodyLen - FILEXFER_META_BYTES;
    const char *end = memchr(raw, '\0', rawLen);

    rx->size = getLe32(body);
    rx->expect = getLe32(body + 4);
    if (filexfer_cleanName(rx->name, raw, rawLen) == 0)
        return -EINVAL;
    if ((rx->size > FILEXFER_SIZE_MAX)
        || (head->count != filexfer_chunkCount(rx->size)))
        return -EFBIG;

    // Nothing after the name: a version before
    rx->extended = (end != NULL) && ((size_t)(end - raw) < (rawLen - 1U));
    if (rx->extended && ((end[1] & FILEXFER_CAN_PACK) != 0))
        rx->pack = malloc(LZPACK_BUFFER);

    return 0;
}

/*
 * A start: size, CRC-32 and name.
 */
static size_t rxStart(struct filexferRx *rx, const struct filexferHeader *head,
                      const uint8_t *body, const size_t bodyLen,
                      const uint32_t peer, const uint32_t now, uint8_t *reply,
                      const size_t replySize)
{
    const struct filexferIo *io = rx->io;
    void *ctx = rx->ctx;

    memset(rx, 0, sizeof(*rx));
    rx->io = io;
    rx->ctx = ctx;
    rx->xfer = head->xfer;
    rx->count = head->count;
    rx->peer = peer;
    rx->lastAt = now;
    rx->next = 1;

    int ret = rxReadStart(rx, head, body, bodyLen);
    if (ret < 0)
        return rxAbort(rx, head->xfer, ret, reply, replySize);

    const struct filexferOffer offer = {
        .name = rx->name,
        .size = rx->size,
        .crc = rx->expect,
        .whole = false,
    };
    ret = io->open(ctx, &offer);
    if (ret == -EEXIST) {
        // There from a transfer whose end the sender did not hear
        rx->received = rx->size;
        rxEnd(rx, FILEXFER_DONE, 0);
        rx->complete = true;
        return answer(rx, head->xfer, FILEXFER_ACK, 0, reply, replySize);
    }
    if (ret < 0)
        return rxAbort(rx, head->xfer, ret, reply, replySize);

    rx->state = FILEXFER_ACTIVE;
    ret = rxResume(rx, (uint32_t)ret);
    if (ret < 0)
        return rxAbort(rx, head->xfer, ret, reply, replySize);

    // A version before sends all of it: what is there is not written again
    if (rx->pack == NULL)
        rx->next = filexfer_chunkCount(rx->received);
    if (rx->received == rx->size)
        return rxFinish(rx, head, reply, replySize);

    return answer(rx, head->xfer, FILEXFER_ACK, 0, reply, replySize);
}

/*
 * The bytes of a chunk, behind those known in the buffer if there is one.
 *
 * @return their number, or a negative errno value.
 */
static int rxBytes(struct filexferRx *rx, const struct filexferHeader *head,
                   const uint8_t *body, const size_t bodyLen,
                   const uint8_t **bytes)
{
    const uint32_t left = rx->size - rx->received;
    const uint32_t want = (left < FILEXFER_CHUNK) ? left : FILEXFER_CHUNK;

    *bytes = body;
    if (head->type == FILEXFER_DATA) {
        if (bodyLen != want)
            return -EMSGSIZE;
        if (rx->pack != NULL)
            memcpy(rx->pack + rx->known, body, bodyLen);
        return (int)bodyLen;
    }

    if (rx->pack == NULL)
        return -EINVAL;

    const int len = (int)lzpack_unpack(body, bodyLen, rx->pack, rx->known,
                                       LZPACK_BUFFER);
    *bytes = rx->pack + rx->known;
    if ((len == 0) || (len > (int)left))
        return -EMSGSIZE;

    return len;
}

/*
 * The chunk expected: its bytes written, the file checked after the last.
 */
static size_t rxChunk(struct filexferRx *rx, const struct filexferHeader *head,
                      const uint8_t *body, const size_t bodyLen,
                      const uint32_t now, uint8_t *reply,
                      const size_t replySize)
{
    const uint8_t *bytes;
    int ret = rxBytes(rx, head, body, bodyLen, &bytes);

    const size_t len = (ret > 0) ? (size_t)ret : 0;
    if (ret >= 0)
        ret = rx->io->write(rx->ctx, bytes, len);
    if (ret < 0)
        return rxAbort(rx, head->xfer, ret, reply, replySize);

    rx->crc = crc_ieee32Update(rx->crc, bytes, len);
    rx->received += (uint32_t)len;
    rx->next++;
    rx->lastAt = now;
    if (rx->received == rx->size)
        return rxFinish(rx, head, reply, replySize);

    if (rx->pack != NULL) {
        // The last bytes to the front, for the next chunk
        const size_t total = rx->known + len;
        rx->known = (total < LZPACK_WINDOW) ? (uint16_t)total : LZPACK_WINDOW;
        memmove(rx->pack, rx->pack + total - rx->known, rx->known);
    }

    return answer(rx, head->xfer, FILEXFER_ACK, head->chunk, reply, replySize);
}

/*
 * A chunk of the file received last, sent again: our ACK was lost, or a version
 * before does not know that the file was there.
 */
static bool rxRepeated(const struct filexferRx *rx,
                       const struct filexferHeader *head, const uint32_t peer,
                       const uint32_t now)
{
    return rx->complete && (peer == rx->peer) && (head->xfer == rx->xfer)
        && (head->count == rx->count)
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
        || ((head.type != FILEXFER_DATA) && (head.type != FILEXFER_PACKED))
        || (head.count == 0)
        || (head.chunk >= head.count))
        return 0;

    if (rx->state != FILEXFER_ACTIVE) {
        if (rxRepeated(rx, &head, peer, now)) {
            rx->lastAt = now;
            return answer(rx, head.xfer, FILEXFER_ACK, head.chunk, reply,
                          replySize);
        }
        if (head.chunk != 0)
            return 0;
        return rxStart(rx, &head, body, bodyLen, peer, now, reply, replySize);
    }

    // Its sender began anew: a break, or another file
    if ((peer == rx->peer) && (head.xfer != rx->xfer) && (head.chunk == 0)) {
        rxFail(rx, -ECONNABORTED, FILEXFER_PAUSE);
        return rxStart(rx, &head, body, bodyLen, peer, now, reply, replySize);
    }

    if ((peer != rx->peer) || (head.xfer != rx->xfer)
        || (head.count != rx->count))
        return 0;

    if (head.chunk < rx->next) { // Our ACK was lost
        rx->lastAt = now;
        return answer(rx, head.xfer, FILEXFER_ACK, head.chunk, reply,
                      replySize);
    }
    if (head.chunk > rx->next)
        return 0;

    return rxChunk(rx, &head, body, bodyLen, now, reply, replySize);
}

void filexferRx_tick(struct filexferRx *rx, const uint32_t now)
{
    if ((rx->state == FILEXFER_ACTIVE)
        && (since(now, rx->lastAt) >= FILEXFER_IDLE_TIMEOUT_MS))
        rxFail(rx, -ETIMEDOUT, FILEXFER_PAUSE);
}

void filexferRx_cancel(struct filexferRx *rx)
{
    if (rx->state == FILEXFER_ACTIVE)
        rxFail(rx, -ECANCELED, FILEXFER_DROP);
}
