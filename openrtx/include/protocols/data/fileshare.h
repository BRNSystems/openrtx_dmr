/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FILESHARE_H
#define FILESHARE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/erasure.h"
#include "protocols/data/filexfer.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * One file to many radios, docs/specs/file-transfer.md: nobody answers, so
 * spare pieces are sent too, and a block of the file is whole again from any of
 * its pieces, as many as it has. Packets as those of filexfer.h, of the type
 * FILESHARE_TYPE.
 */

#define FILESHARE_TYPE 3 ///< Packet type, after those of enum filexferType.
#define FILESHARE_PIECE FILEXFER_CHUNK ///< Bytes of a piece.
#define FILESHARE_META_BYTES 9 ///< Size, CRC-32 and length before the name.
#define FILESHARE_SPARES_MIN 2 ///< Spare pieces of a short block.

/**
 * The sending side.
 */
struct fileshareTx {
    const struct filexferIo *io; ///< The file.
    void *ctx;                   ///< Argument of io.
    uint32_t size;               ///< Bytes of the file.
    uint8_t meta[FILESHARE_META_BYTES + FILEXFER_NAME_MAX]; ///< Before it.
    uint8_t metaLen;                                        ///< Its bytes.
    uint8_t percent; ///< Spare pieces, of the block.
    uint8_t block;   ///< Block being sent.
    uint8_t piece;   ///< Next piece of it.
    uint8_t state;   ///< enum filexferState.
    uint16_t xfer;   ///< Transfer id.
    uint16_t count;  ///< Pieces, without spare ones.
    uint16_t sent;   ///< Packets made.
    uint16_t total;  ///< Packets to make.
    int16_t error;   ///< Negative errno of a failure.
};

/**
 * The receiving side. Large: on the heap.
 */
struct fileshareRx {
    const struct filexferIo *io;      ///< The file.
    void *ctx;                        ///< Argument of io.
    struct erasureBlock pieces;       ///< Block being received.
    uint32_t size;                    ///< Bytes of the file.
    uint32_t expect;                  ///< CRC-32 announced.
    uint32_t crc;                     ///< CRC-32 so far.
    uint32_t received;                ///< Bytes written.
    uint32_t lastAt;                  ///< Time of the last packet.
    uint32_t peer;                    ///< Sender, as the caller names it.
    uint16_t xfer;                    ///< Transfer id.
    uint16_t count;                   ///< Pieces, without spare ones.
    uint8_t block;                    ///< Number of the block.
    uint8_t state;                    ///< enum filexferState.
    int16_t error;                    ///< Negative errno of a failure.
    char name[FILEXFER_NAME_MAX + 1]; ///< Cleaned name.
    uint8_t data[ERASURE_PIECES_MAX * FILESHARE_PIECE]; ///< Of the block.
};

/**
 * Start sending a file. Reads it once for its CRC.
 *
 * @param tx: engine.
 * @param io: file reader, which must stay valid.
 * @param ctx: argument of io.
 * @param name: name to carry, cut at FILEXFER_NAME_MAX characters.
 * @param size: bytes of the file, at most FILEXFER_SIZE_MAX.
 * @param xfer: transfer id.
 * @param percent: spare pieces for each 100, up to 100.
 * @return 0, -EFBIG, -EINVAL without a name, or the error of the read.
 */
int fileshareTx_begin(struct fileshareTx *tx, const struct filexferIo *io,
                      void *ctx, const char *name, const uint32_t size,
                      const uint16_t xfer, const uint8_t percent);

/**
 * Make the next packet.
 *
 * @param tx: engine.
 * @param out: destination.
 * @param outSize: bytes of out, at least FILEXFER_PACKET_MAX.
 * @return the bytes of the packet; 0 at the end, see the state.
 */
size_t fileshareTx_next(struct fileshareTx *tx, uint8_t *out,
                        const size_t outSize);

/**
 * Give up.
 */
void fileshareTx_cancel(struct fileshareTx *tx);

/**
 * Prepare a receiver, nothing started.
 *
 * @param rx: engine.
 * @param io: file writer, which must stay valid.
 * @param ctx: argument of io.
 */
void fileshareRx_init(struct fileshareRx *rx, const struct filexferIo *io,
                      void *ctx);

/**
 * @return true if a received packet is one of a file for many.
 */
bool fileshare_isPacket(const uint8_t *pkt, const size_t len);

/**
 * A packet received. One of the first block, while no file arrives, begins a
 * transfer; the rest of one that has ended is ignored.
 *
 * @param rx: engine.
 * @param peer: who sent it.
 * @param now: time in ms.
 * @param pkt: the packet.
 * @param len: its bytes.
 */
void fileshareRx_packet(struct fileshareRx *rx, const uint32_t peer,
                        const uint32_t now, const uint8_t *pkt,
                        const size_t len);

/**
 * @return pieces of the file there so far, for a progress bar.
 */
uint16_t fileshareRx_pieces(const struct fileshareRx *rx);

/**
 * Drop the transfer when no packet came for FILEXFER_IDLE_TIMEOUT_MS.
 */
void fileshareRx_tick(struct fileshareRx *rx, const uint32_t now);

/**
 * Drop the transfer, the partial file deleted.
 */
void fileshareRx_cancel(struct fileshareRx *rx);

#ifdef __cplusplus
}
#endif

#endif // FILESHARE_H
