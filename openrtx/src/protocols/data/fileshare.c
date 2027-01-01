/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/fileshare.h"
#include <errno.h>
#include <string.h>
#include "core/crc.h"

#define SPARE_BIT 0x10 ///< In the number of a piece: a spare one.
#define BLOCK_SHIFT 5  ///< Block number above it, in the chunk field.
#define PIECE_MASK 0x1F

static void putLe32(uint8_t *p, const uint32_t v)
{
    for (size_t i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t getLe32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t pieceCount(const uint32_t bytes)
{
    return (uint16_t)((bytes + FILESHARE_PIECE - 1U) / FILESHARE_PIECE);
}

/*
 * Pieces of a block: all are full but the last one.
 */
static size_t blockPieces(const uint16_t count, const size_t block)
{
    const size_t left = count - (block * ERASURE_PIECES_MAX);
    return (left < ERASURE_PIECES_MAX) ? left : ERASURE_PIECES_MAX;
}

/*
 * Sender
 */

static size_t spares(const struct fileshareTx *tx, const size_t pieces)
{
    const size_t n = ((pieces * tx->percent) + 99U) / 100U;

    if (n < FILESHARE_SPARES_MIN)
        return FILESHARE_SPARES_MIN;

    return (n < ERASURE_SPARES_MAX) ? n : ERASURE_SPARES_MAX;
}

static void txFail(struct fileshareTx *tx, const int err)
{
    tx->state = FILEXFER_FAILED;
    tx->error = (int16_t)err;
}

int fileshareTx_begin(struct fileshareTx *tx, const struct filexferIo *io,
                      void *ctx, const char *name, const uint32_t size,
                      const uint16_t xfer, const uint8_t percent)
{
    size_t nameLen = strlen(name);
    uint32_t crc = 0;

    memset(tx, 0, sizeof(*tx));
    if (size > FILEXFER_SIZE_MAX)
        return -EFBIG;
    if (nameLen == 0)
        return -EINVAL;
    if (nameLen > FILEXFER_NAME_MAX)
        nameLen = FILEXFER_NAME_MAX;

    const int ret = filexfer_fileCrc(io, ctx, size, &crc);
    if (ret < 0)
        return ret;

    putLe32(tx->meta, size);
    putLe32(tx->meta + 4, crc);
    tx->meta[8] = (uint8_t)nameLen;
    memcpy(tx->meta + FILESHARE_META_BYTES, name, nameLen);

    tx->io = io;
    tx->ctx = ctx;
    tx->size = size;
    tx->metaLen = (uint8_t)(FILESHARE_META_BYTES + nameLen);
    tx->percent = percent;
    tx->xfer = xfer;
    tx->count = pieceCount(tx->metaLen + size);
    tx->state = FILEXFER_ACTIVE;
    for (size_t b = 0; (b * ERASURE_PIECES_MAX) < tx->count; b++) {
        const size_t pieces = blockPieces(tx->count, b);
        tx->total += pieces + spares(tx, pieces);
    }

    return 0;
}

/*
 * Read a piece: the file with its name before it, and zeros after it.
 */
static int readPiece(const struct fileshareTx *tx, const size_t index,
                     uint8_t *piece)
{
    uint32_t start = index * FILESHARE_PIECE;
    size_t used = 0;

    memset(piece, 0, FILESHARE_PIECE);
    if (index == 0) {
        memcpy(piece, tx->meta, tx->metaLen);
        used = tx->metaLen;
        start = tx->metaLen;
    }

    const uint32_t offset = start - tx->metaLen;
    const uint32_t left = tx->size - offset;
    const size_t room = FILESHARE_PIECE - used;
    const size_t want = (left < room) ? left : room;
    if (want == 0)
        return 0;

    const int got = tx->io->read(tx->ctx, offset, piece + used, want);
    if (got == (int)want)
        return 0;

    return (got < 0) ? got : -EIO;
}

size_t fileshareTx_next(struct fileshareTx *tx, uint8_t *out,
                        const size_t outSize)
{
    uint8_t body[FILESHARE_PIECE];
    uint8_t piece[FILESHARE_PIECE];
    size_t number = tx->piece;
    int ret = 0;

    if (tx->state != FILEXFER_ACTIVE)
        return 0;
    if (tx->sent >= tx->total) {
        tx->state = FILEXFER_DONE;
        return 0;
    }

    const size_t first = tx->block * ERASURE_PIECES_MAX;
    const size_t pieces = blockPieces(tx->count, tx->block);
    if (tx->piece < pieces) {
        ret = readPiece(tx, first + tx->piece, body);
    } else {
        const size_t spare = tx->piece - pieces;
        number = SPARE_BIT | spare;
        memset(body, 0, sizeof(body));
        for (size_t i = 0; (i < pieces) && (ret == 0); i++) {
            ret = readPiece(tx, first + i, piece);
            erasure_add(body, spare, piece, i, sizeof(body));
        }
    }
    if (ret < 0) {
        txFail(tx, ret);
        return 0;
    }

    const struct filexferHeader head = {
        .xfer = tx->xfer,
        .chunk = (uint16_t)((tx->block << BLOCK_SHIFT) | number),
        .count = tx->count,
        .type = FILESHARE_TYPE,
    };
    tx->sent++;
    tx->piece++;
    if (tx->piece >= (pieces + spares(tx, pieces))) {
        tx->piece = 0;
        tx->block++;
    }

    return filexfer_encode(out, outSize, &head, body, sizeof(body));
}

void fileshareTx_cancel(struct fileshareTx *tx)
{
    if (tx->state == FILEXFER_ACTIVE)
        txFail(tx, -ECANCELED);
}

/*
 * Receiver
 */

void fileshareRx_init(struct fileshareRx *rx, const struct filexferIo *io,
                      void *ctx)
{
    memset(rx, 0, sizeof(*rx));
    rx->io = io;
    rx->ctx = ctx;
}

static void rxFail(struct fileshareRx *rx, const int err)
{
    // The file is open once its name is known, in the first block
    if ((rx->state == FILEXFER_ACTIVE) && (rx->name[0] != '\0'))
        rx->io->close(rx->ctx, FILEXFER_DROP);

    rx->state = FILEXFER_FAILED;
    rx->error = (int16_t)err;
}

static void beginBlock(struct fileshareRx *rx, const uint8_t block)
{
    rx->block = block;
    erasure_begin(&rx->pieces, rx->data, blockPieces(rx->count, block),
                  FILESHARE_PIECE);
}

/*
 * What comes before the file, in the first piece.
 *
 * @return its bytes, or a negative errno value.
 */
static int openFile(struct fileshareRx *rx)
{
    char name[FILEXFER_NAME_MAX + 1];
    const size_t nameLen = rx->data[8];

    rx->size = getLe32(rx->data);
    rx->expect = getLe32(rx->data + 4);
    if ((nameLen == 0) || (nameLen > FILEXFER_NAME_MAX))
        return -EINVAL;

    const size_t metaLen = FILESHARE_META_BYTES + nameLen;
    if ((rx->size > FILEXFER_SIZE_MAX)
        || (pieceCount(metaLen + rx->size) != rx->count))
        return -EFBIG;

    const char *raw = (const char *)rx->data + FILESHARE_META_BYTES;
    if (filexfer_cleanName(name, raw, nameLen) == 0)
        return -EINVAL;

    const struct filexferOffer offer = {
        .name = name,
        .size = rx->size,
        .crc = rx->expect,
        .whole = true,
    };
    const int ret = rx->io->open(rx->ctx, &offer);
    if (ret < 0)
        return ret;

    memcpy(rx->name, name, sizeof(name));
    return (int)metaLen;
}

/*
 * A block is whole: write it, and end the file after the last one.
 */
static void takeBlock(struct fileshareRx *rx)
{
    size_t skip = 0;

    if (rx->block == 0) {
        const int ret = openFile(rx);
        if (ret < 0) {
            rxFail(rx, ret);
            return;
        }
        skip = (size_t)ret;
    }

    const uint32_t left = rx->size - rx->received;
    const size_t there = (rx->pieces.count * FILESHARE_PIECE) - skip;
    const size_t len = (left < there) ? left : there;
    if (len > 0) {
        const int ret = rx->io->write(rx->ctx, rx->data + skip, len);
        if (ret < 0) {
            rxFail(rx, ret);
            return;
        }
        rx->crc = crc_ieee32Update(rx->crc, rx->data + skip, len);
        rx->received += len;
    }

    const size_t next = rx->block + 1U;
    if ((next * ERASURE_PIECES_MAX) < rx->count) {
        beginBlock(rx, (uint8_t)next);
        return;
    }

    if ((rx->received != rx->size) || (rx->crc != rx->expect)) {
        rxFail(rx, -EBADMSG);
        return;
    }

    const int ret = rx->io->close(rx->ctx, FILEXFER_KEEP);
    rx->state = (ret < 0) ? FILEXFER_FAILED : FILEXFER_DONE;
    rx->error = (int16_t)ret;
}

bool fileshare_isPacket(const uint8_t *pkt, const size_t len)
{
    struct filexferHeader head;
    const uint8_t *body;
    size_t bodyLen;

    return (filexfer_decode(pkt, len, &head, &body, &bodyLen) == 0)
        && (head.type == FILESHARE_TYPE);
}

/*
 * Begin with the file a packet belongs to.
 *
 * @return false if there is no use in it.
 */
static bool begin(struct fileshareRx *rx, const struct filexferHeader *head,
                  const uint32_t peer)
{
    const size_t most = FILESHARE_META_BYTES + FILEXFER_NAME_MAX
                      + FILEXFER_SIZE_MAX;

    // Without the first block there is no name
    if ((head->chunk >> BLOCK_SHIFT) != 0)
        return false;
    if ((head->count == 0) || (head->count > pieceCount(most)))
        return false;

    rxFail(rx, -ECONNABORTED);
    memset(rx->name, 0, sizeof(rx->name));
    rx->peer = peer;
    rx->xfer = head->xfer;
    rx->count = head->count;
    rx->received = 0;
    rx->crc = 0;
    rx->error = 0;
    rx->state = FILEXFER_ACTIVE;
    beginBlock(rx, 0);
    return true;
}

void fileshareRx_packet(struct fileshareRx *rx, const uint32_t peer,
                        const uint32_t now, const uint8_t *pkt,
                        const size_t len)
{
    struct filexferHeader head;
    const uint8_t *body;
    size_t bodyLen;

    if ((filexfer_decode(pkt, len, &head, &body, &bodyLen) < 0)
        || (head.type != FILESHARE_TYPE) || (bodyLen != FILESHARE_PIECE))
        return;

    const bool same = (rx->state != FILEXFER_IDLE) && (rx->peer == peer)
                   && (rx->xfer == head.xfer) && (rx->count == head.count);
    if (!same) {
        // Others wait until this one is over
        if ((rx->state == FILEXFER_ACTIVE) && (rx->peer != peer))
            return;
        if (begin(rx, &head, peer) == false)
            return;
    }
    if (rx->state != FILEXFER_ACTIVE)
        return;

    rx->lastAt = now;
    const size_t block = head.chunk >> BLOCK_SHIFT;
    if (block > rx->block) {
        rxFail(rx, -EIO); // Too much was lost of the one before
        return;
    }
    if (block < rx->block)
        return;

    size_t index = head.chunk & PIECE_MASK;
    if (index & SPARE_BIT)
        index = rx->pieces.count + (index & ~SPARE_BIT);
    else if (index >= rx->pieces.count)
        return;

    if (erasure_receive(&rx->pieces, index, body) && erasure_solve(&rx->pieces))
        takeBlock(rx);
}

uint16_t fileshareRx_pieces(const struct fileshareRx *rx)
{
    const uint16_t before = rx->block * ERASURE_PIECES_MAX;

    return before + (uint16_t)__builtin_popcount(rx->pieces.there);
}

void fileshareRx_tick(struct fileshareRx *rx, const uint32_t now)
{
    if ((rx->state == FILEXFER_ACTIVE)
        && ((int32_t)(now - rx->lastAt) >= FILEXFER_IDLE_TIMEOUT_MS))
        rxFail(rx, -ETIMEDOUT);
}

void fileshareRx_cancel(struct fileshareRx *rx)
{
    if (rx->state == FILEXFER_ACTIVE)
        rxFail(rx, -ECANCELED);
}
