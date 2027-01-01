/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FILEXFER_H
#define FILEXFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * File transfer in chunks, stop and wait, docs/specs/file-transfer.md. The
 * engines turn a file into packets and packets into a file; they know
 * neither the link that carries the packets nor the file system, which
 * come through struct filexferIo and the caller.
 */

#define FILEXFER_CHUNK 240      ///< File bytes of a data chunk.
#define FILEXFER_HEADER 11      ///< Bytes before the payload.
#define FILEXFER_NAME_MAX 40    ///< Characters of a file name carried.
#define FILEXFER_META_BYTES 8   ///< Size and CRC-32 before the name.
#define FILEXFER_PACKET_MAX (FILEXFER_HEADER + FILEXFER_CHUNK)
#define FILEXFER_SIZE_MAX 65536 ///< Largest file, in bytes.
#define FILEXFER_ACK_TIMEOUT_MS 10000  ///< Wait for an ACK.
#define FILEXFER_IDLE_TIMEOUT_MS 60000 ///< No chunk: the receiver gives up.
#define FILEXFER_RETRIES 5      ///< Times a chunk is sent again.
#define FILEXFER_ABORT 0xFFFF   ///< NAK chunk: the transfer is over.
#define FILEXFER_RESUME_BYTES 7 ///< After an ACK of the start: where to go on.
#define FILEXFER_REPLY_MAX (FILEXFER_HEADER + FILEXFER_RESUME_BYTES)
#define FILEXFER_CAN_PACK 0x01  ///< Flag of the start and its ACK: packing.

/**
 * Packet types.
 */
enum filexferType {
    FILEXFER_DATA = 0, ///< Chunk, sender to receiver.
    FILEXFER_ACK,      ///< Chunk received, receiver to sender.
    FILEXFER_NAK,      ///< Chunk to send again, or FILEXFER_ABORT.
    FILEXFER_PACKED = 4, ///< Chunk packed, core/lzpack.h; 3 is fileshare.h.
};

/**
 * What becomes of a file received when it is closed.
 */
enum filexferClose {
    FILEXFER_DROP = 0, ///< Delete it.
    FILEXFER_KEEP,     ///< It is complete.
    FILEXFER_PAUSE,    ///< The link broke: keep the part, to go on later.
};

/**
 * A file offered to the receiver.
 */
struct filexferOffer {
    const char *name; ///< Cleaned name.
    uint32_t size;    ///< Its bytes.
    uint32_t crc;     ///< CRC-32 of all of it.
    bool whole;       ///< It comes from its first byte on: no part is of use.
};

/**
 * State of an engine.
 */
enum filexferState {
    FILEXFER_IDLE = 0, ///< Nothing started.
    FILEXFER_ACTIVE,   ///< Under way.
    FILEXFER_DONE,     ///< Complete.
    FILEXFER_FAILED,   ///< Over, error in the engine's error field.
};

/**
 * The files of a transfer, provided by the caller.
 */
struct filexferIo {
    /**
     * Sender: read bytes of the file at an offset.
     * @return the bytes read, or a negative errno value.
     */
    int (*read)(void *ctx, uint32_t offset, void *buf, size_t len);

    /**
     * Receiver: start a file, or go on with the part of it that is there.
     * @return bytes there, a multiple of FILEXFER_CHUNK, which read() then
     * gives; -EEXIST if all of it is there already; another negative errno
     * value to refuse it.
     */
    int (*open)(void *ctx, const struct filexferOffer *offer);

    /**
     * Receiver: append bytes to the file.
     * @return 0, or a negative errno value.
     */
    int (*write)(void *ctx, const void *buf, size_t len);

    /**
     * Receiver: end the file; it is always ended. A file to keep for which
     * that fails is dropped.
     * @param how: enum filexferClose.
     * @return 0, or a negative errno value when keeping it failed.
     */
    int (*close)(void *ctx, const uint8_t how);
};

/**
 * A decoded packet header.
 */
struct filexferHeader {
    uint16_t xfer;  ///< Transfer id.
    uint16_t chunk; ///< Chunk index.
    uint16_t count; ///< Chunks of the transfer, the start included.
    uint8_t type;   ///< enum filexferType.
};

/**
 * The sending side.
 */
struct filexferTx {
    const struct filexferIo *io;        ///< The file.
    void *ctx;                          ///< Argument of io.
    uint32_t size;                      ///< Bytes of the file.
    uint32_t crc;                       ///< CRC-32 of the file.
    uint32_t sentAt;                    ///< Time the chunk was sent.
    uint32_t offset;                    ///< Bytes the receiver has.
    uint8_t *pack;                      ///< Buffer to pack in, or NULL.
    char name[FILEXFER_NAME_MAX + 1];   ///< Name carried.
    uint16_t xfer;                      ///< Transfer id.
    uint16_t count;                     ///< Chunks, the start included.
    uint16_t chunk;                     ///< Chunk being sent.
    uint8_t retries;                    ///< Times it was sent again.
    uint8_t state;                      ///< enum filexferState.
    bool sent;                          ///< chunk was handed to the link.
    bool packing;                       ///< The receiver unpacks.
    uint16_t covers;                    ///< Bytes of the file in the chunk.
    int16_t error;                       ///< Negative errno of a failure.
};

/**
 * The receiving side.
 */
struct filexferRx {
    const struct filexferIo *io;        ///< The file.
    void *ctx;                          ///< Argument of io.
    uint32_t size;                      ///< Bytes announced.
    uint32_t crc;                       ///< CRC-32 so far.
    uint32_t expect;                    ///< CRC-32 announced.
    uint32_t received;                  ///< Bytes written.
    uint32_t lastAt;                    ///< Time of the last chunk.
    uint32_t peer;                      ///< Sender, as the caller names it.
    uint8_t *pack;                      ///< Buffer to unpack in, or NULL.
    char name[FILEXFER_NAME_MAX + 1];   ///< Cleaned name.
    uint16_t xfer;                      ///< Transfer id.
    uint16_t count;                     ///< Chunks, the start included.
    uint16_t next;                      ///< Chunk expected.
    uint16_t known;                     ///< Bytes in pack.
    uint8_t state;                      ///< enum filexferState.
    bool complete;                      ///< The last transfer was received.
    bool extended;                      ///< The sender knows where to go on.
    int16_t error;                       ///< Negative errno of a failure.
};

/**
 * Build a packet.
 *
 * @param out: destination.
 * @param outSize: bytes of out.
 * @param head: header to send.
 * @param payload: data chunk content, NULL if len is 0.
 * @param len: bytes of payload.
 * @return the bytes of the packet, or 0 if it does not fit out.
 */
size_t filexfer_encode(uint8_t *out, const size_t outSize,
                       const struct filexferHeader *head, const void *payload,
                       const size_t len);

/**
 * Read a packet.
 *
 * @param pkt: received payload of the data packet.
 * @param len: its bytes.
 * @param head: filled with the header.
 * @param payload: set to the content inside pkt.
 * @param payloadLen: set to its bytes.
 * @return 0, -EINVAL when it is not a transfer packet, -EBADMSG when the
 * CRC is wrong.
 */
int filexfer_decode(const uint8_t *pkt, const size_t len,
                    struct filexferHeader *head, const uint8_t **payload,
                    size_t *payloadLen);

/**
 * Chunks of a file of the given size, the start included.
 */
uint16_t filexfer_chunkCount(const uint32_t size);

/**
 * Make a file name safe for the file system: letters, digits and "._-"
 * stay, other bytes become '_', a leading '.' becomes '_'.
 *
 * @param out: destination, FILEXFER_NAME_MAX + 1 bytes.
 * @param name: received name, not NUL terminated.
 * @param len: its bytes.
 * @return the characters written; 0 when the name is empty.
 */
size_t filexfer_cleanName(char *out, const char *name, const size_t len);

/**
 * CRC-32 of a file, read through io.
 *
 * @param io: file reader.
 * @param ctx: argument of io.
 * @param size: bytes of the file.
 * @param crc: filled with the CRC-32.
 * @return 0, or the negative errno value of a failed read.
 */
int filexfer_fileCrc(const struct filexferIo *io, void *ctx,
                     const uint32_t size, uint32_t *crc);

/**
 * Start sending a file. Reads the file once for its CRC.
 *
 * @param tx: engine.
 * @param io: file reader, which must stay valid.
 * @param ctx: argument of io.
 * @param name: name to carry, cut at FILEXFER_NAME_MAX characters.
 * @param size: bytes of the file, at most FILEXFER_SIZE_MAX.
 * @param xfer: transfer id.
 * @return 0, -EFBIG or the error of the read.
 */
int filexferTx_begin(struct filexferTx *tx, const struct filexferIo *io,
                     void *ctx, const char *name, const uint32_t size,
                     const uint16_t xfer);

/**
 * The packet to send now: the chunk once, and again when its ACK is late.
 *
 * @param tx: engine.
 * @param now: time in ms.
 * @param out: destination.
 * @param outSize: bytes of out, at least FILEXFER_PACKET_MAX.
 * @return the bytes of the packet; 0 when there is nothing to send, also
 * when the engine ended.
 */
size_t filexferTx_next(struct filexferTx *tx, const uint32_t now, uint8_t *out,
                       const size_t outSize);

/**
 * An ACK or NAK received. Packets of other transfers are ignored.
 */
void filexferTx_packet(struct filexferTx *tx, const uint8_t *pkt,
                       const size_t len);

/**
 * Give up a transfer.
 *
 * @param tx: engine.
 * @param err: negative errno value, the reason.
 */
void filexferTx_fail(struct filexferTx *tx, const int err);

/**
 * After a transfer failed with -ETIMEDOUT: ask the receiver again, once, and
 * go on where it says.
 *
 * @param tx: engine.
 * @param now: time in ms.
 * @param wait: time to wait before, in ms, up to an hour.
 */
void filexferTx_again(struct filexferTx *tx, const uint32_t now,
                      const uint32_t wait);

/**
 * @param bytes: bytes of the file the other side has.
 * @return the chunk they are up to, for a progress bar.
 */
uint16_t filexfer_progress(const uint32_t bytes);

/**
 * Prepare a receiver, nothing started.
 *
 * @param rx: engine.
 * @param io: file writer, which must stay valid.
 * @param ctx: argument of io.
 */
void filexferRx_init(struct filexferRx *rx, const struct filexferIo *io,
                     void *ctx);

/**
 * A data packet received. A start begins a transfer, also of the peer whose
 * one runs; the chunks that follow are written. Chunks of a file just received
 * are acknowledged again, for the sender may have missed the ACK.
 *
 * @param rx: engine.
 * @param peer: who sent it; the transfer in progress accepts only that.
 * @param now: time in ms.
 * @param pkt: payload of the data packet.
 * @param len: its bytes.
 * @param reply: destination of the answer, FILEXFER_REPLY_MAX bytes.
 * @param replySize: bytes of reply.
 * @return the bytes of the answer, 0 for none.
 */
size_t filexferRx_packet(struct filexferRx *rx, const uint32_t peer,
                         const uint32_t now, const uint8_t *pkt,
                         const size_t len, uint8_t *reply,
                         const size_t replySize);

/**
 * End the transfer when no chunk came for FILEXFER_IDLE_TIMEOUT_MS. Its part
 * is kept, to go on.
 */
void filexferRx_tick(struct filexferRx *rx, const uint32_t now);

/**
 * Drop the transfer, the partial file deleted.
 */
void filexferRx_cancel(struct filexferRx *rx);

#ifdef __cplusplus
}
#endif

#endif // FILEXFER_H
