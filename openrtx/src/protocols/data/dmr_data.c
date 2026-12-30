/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Data header, block and packet CRCs: ETSI TS 102 361-1 9.2.6, B.3.8 to
 * B.3.10 and B.3.12, checked against captured traffic in
 * tests/unit/dmr_sms.cpp and tests/unit/dmr_confirmed.cpp.
 */

#include "protocols/data/dmr_data.h"
#include "core/crc.h"
#include <errno.h>
#include <string.h>

#define HEADER_CRC_MASK 0xCCCC ///< Data header, ETSI TS 102 361-1 B.3.12.
#define HEADER_CRC_BYTES 10    ///< Header octets covered by its CRC.
#define SERIAL_BYTES 2         ///< Serial number and CRC-9 of a block.
#define MAX_ID 0xFFFFFF
#define FSN_SINGLE 0x08        ///< Fragment number of an unfragmented packet.
#define FLCO_DATA_TERMINATOR 0x30
#define RESPONSE_FLAG_BYTES 8  ///< Flags of 64 blocks, selective response.

/* Header fields, ETSI TS 102 361-1 9.2.1 to 9.2.12, 9.3.17 and 9.3.18 */
enum dataHeaderField {
    DPF_MASK = 0x0F,
    DPF_RESPONSE = 0x01,    ///< Data packet format: response packet.
    DPF_UNCONFIRMED = 0x02, ///< Data packet format: unconfirmed data.
    DPF_CONFIRMED = 0x03,   ///< Data packet format: confirmed data.
    DPF_DEFINED = 0x0D,     ///< Data packet format: defined short data.
    HEADER_GROUP = 0x80,
    HEADER_ANSWER = 0x40,   ///< A response is asked for.
    HEADER_FULL_MESSAGE = 0x80,
    HEADER_BLOCKS_MASK = 0x7F,
    DD_FULL_MESSAGE = 0x01, ///< Octet 8 of a defined data header.
    RESPONSE_KIND_MASK = 0xF8,
};

/*
 * CRC-9 masks by rate, ETSI TS 102 361-1 B.3.12.
 */
enum crc9Mask {
    CRC9_MASK_RATE12 = 0x0F0,
    CRC9_MASK_RATE34 = 0x1FF,
    CRC9_MASK_RATE1 = 0x10F,
};

static void put24(uint8_t *dst, const uint32_t value)
{
    dst[0] = (value >> 16) & 0xFF;
    dst[1] = (value >> 8) & 0xFF;
    dst[2] = value & 0xFF;
}

static uint32_t get24(const uint8_t *src)
{
    return (src[0] << 16) | (src[1] << 8) | src[2];
}

static void put32le(uint8_t *dst, const uint32_t value)
{
    for (size_t i = 0; i < DMR_DATA_CRC_BYTES; i++)
        dst[i] = (value >> (8 * i)) & 0xFF;
}

static uint32_t get32le(const uint8_t *src)
{
    uint32_t value = 0;

    for (size_t i = 0; i < DMR_DATA_CRC_BYTES; i++)
        value |= ((uint32_t)src[i]) << (8 * i);

    return value;
}

static uint16_t headerCrc(const uint8_t *header)
{
    return ~crc_ccitt(header, HEADER_CRC_BYTES) ^ HEADER_CRC_MASK;
}

static uint16_t blockCrc(const uint8_t *user, const size_t len,
                         const uint8_t serial, const uint8_t rate)
{
    uint16_t mask = CRC9_MASK_RATE12;

    if (rate == DMR_DATA_RATE34)
        mask = CRC9_MASK_RATE34;
    else if (rate == DMR_DATA_RATE1)
        mask = CRC9_MASK_RATE1;

    return crc_dmr9(user, len, serial) ^ mask;
}

static bool isDataBlock(const uint8_t type)
{
    return (type == DMR_DATA_RATE12) || (type == DMR_DATA_RATE34)
        || (type == DMR_DATA_RATE1);
}

/*
 * Octets of the packet in each of its blocks.
 */
static size_t userBytes(const uint8_t rate, const uint8_t format)
{
    size_t bytes = dmr_blockBytes(rate);
    return (format == DMR_DATA_CONFIRMED) ? (bytes - SERIAL_BYTES) : bytes;
}

/*
 * Bits 0 to blocks - 1.
 */
static uint64_t allBlocks(const size_t blocks)
{
    return (blocks >= 64) ? UINT64_MAX : ((UINT64_C(1) << blocks) - 1);
}

/*
 * Fields common to the data headers: addresses and service access point.
 */
static void startHeader(uint8_t *header, const uint32_t src, const uint32_t dst,
                        const uint8_t sap)
{
    memset(header, 0x00, DMR_DATA_BLOCK_BYTES);
    header[1] = (sap & 0x0F) << 4;
    put24(header + 2, dst);
    put24(header + 5, src);
}

static void endHeader(uint8_t *header)
{
    uint16_t crc = headerCrc(header);
    header[10] = crc >> 8;
    header[11] = crc & 0xFF;
}

/*
 * Pad octet count, split over the first two octets of a header.
 */
static void putPadOctets(uint8_t *header, const size_t padOctets)
{
    header[0] |= ((padOctets >> 4) & 0x01) << 4;
    header[1] |= padOctets & 0x0F;
}

static uint8_t getPadOctets(const uint8_t *header)
{
    return (((header[0] >> 4) & 0x01) << 4) | (header[1] & 0x0F);
}

/*
 * Unconfirmed data header: pad octet count and blocks to follow.
 */
static void unconfirmedHeader(uint8_t *header, const size_t dataBlocks,
                              const size_t padOctets)
{
    header[0] |= DPF_UNCONFIRMED;
    putPadOctets(header, padOctets);
    header[8] = HEADER_FULL_MESSAGE | dataBlocks;
}

/*
 * Confirmed data header: also the sequence number, and whether this is the
 * first try.
 */
static void confirmedHeader(const struct dmrDataPacket *pkt, uint8_t *header,
                            const size_t dataBlocks, const size_t padOctets,
                            const bool firstTry)
{
    header[0] |= HEADER_ANSWER | DPF_CONFIRMED;
    putPadOctets(header, padOctets);
    header[8] = (firstTry ? HEADER_FULL_MESSAGE : 0) | dataBlocks;
    header[9] = ((pkt->seq % DMR_DATA_SEQ_MODULO) << 4) | FSN_SINGLE;
}

/*
 * Defined data header: appended blocks, DD format and bit padding.
 */
static void definedHeader(const struct dmrDataPacket *pkt, uint8_t *header,
                          const size_t dataBlocks, const size_t padOctets)
{
    header[0] |= ((dataBlocks >> 4) & 0x03) << 4 | DPF_DEFINED;
    header[1] |= dataBlocks & 0x0F;
    header[8] = ((pkt->dd & 0x3F) << 2) | DD_FULL_MESSAGE;
    header[9] = padOctets * 8;
}

/*
 * Put a block in the bursts: confirmed ones start with their serial number
 * and CRC-9.
 */
static void putBlock(const struct dmrDataPacket *pkt, uint8_t *dst,
                     const uint8_t *user, const size_t userLen,
                     const uint8_t serial)
{
    if (pkt->format != DMR_DATA_CONFIRMED) {
        memmove(dst, user, userLen);
        return;
    }

    uint16_t crc = blockCrc(user, userLen, serial, pkt->rate);
    memmove(dst + SERIAL_BYTES, user, userLen);
    dst[0] = (serial << 1) | (crc >> 8);
    dst[1] = crc & 0xFF;
}

static bool isValid(const struct dmrDataPacket *pkt)
{
    return (pkt->len != 0) && (pkt->len <= DMR_DATA_MTU) && (pkt->src != 0)
        && (pkt->src <= MAX_ID) && (pkt->dst != 0) && (pkt->dst <= MAX_ID)
        && isDataBlock(pkt->rate)
        && ((pkt->group == false) || (pkt->format != DMR_DATA_CONFIRMED));
}

static int encode(const struct dmrDataPacket *pkt, const uint64_t skip,
                  const bool firstTry, uint8_t *bursts)
{
    if (isValid(pkt) == false)
        return -EINVAL;

    size_t blockLen = dmr_blockBytes(pkt->rate);
    size_t userLen = userBytes(pkt->rate, pkt->format);
    size_t total = (pkt->len + DMR_DATA_CRC_BYTES + userLen - 1) / userLen;
    size_t crcPos = (total * userLen) - DMR_DATA_CRC_BYTES;
    size_t padOctets = crcPos - pkt->len;

    /*
     * The packet goes at the end of the room of its blocks. They are then
     * filled from the first one: none reaches user data not yet taken.
     */
    uint8_t *blocks = bursts + DMR_DATA_BLOCK_BYTES;
    uint8_t *user = blocks + (total * (blockLen - userLen));
    memcpy(user, pkt->data, pkt->len);
    memset(user + pkt->len, 0x00, padOctets);
    put32le(user + crcPos, crc_dmr32(user, crcPos));

    size_t count = 0;
    for (size_t i = 0; i < total; i++) {
        if ((skip >> i) & 0x01)
            continue;

        putBlock(pkt, blocks + (count * blockLen), user + (i * userLen),
                 userLen, i);
        count++;
    }

    if (count == 0)
        return -EINVAL;

    startHeader(bursts, pkt->src, pkt->dst, pkt->sap);
    if (pkt->group)
        bursts[0] |= HEADER_GROUP;

    if (pkt->format == DMR_DATA_CONFIRMED)
        confirmedHeader(pkt, bursts, count, padOctets, firstTry);
    else if (pkt->format == DMR_DATA_DEFINED)
        definedHeader(pkt, bursts, count, padOctets);
    else
        unconfirmedHeader(bursts, count, padOctets);

    endHeader(bursts);
    return count;
}

int dmrData_encode(const struct dmrDataPacket *pkt, uint8_t *bursts)
{
    return encode(pkt, 0, true, bursts);
}

int dmrData_encodeRetry(const struct dmrDataPacket *pkt,
                        const uint64_t received, uint8_t *bursts)
{
    return encode(pkt, received, false, bursts);
}

void dmrData_terminator(const struct dmrDataPacket *pkt, uint8_t *bursts)
{
    memset(bursts, 0x00, DMR_DATA_BLOCK_BYTES);
    bursts[0] = FLCO_DATA_TERMINATOR;
    put24(bursts + 2, pkt->dst);
    put24(bursts + 5, pkt->src);
    bursts[8] = HEADER_ANSWER | (pkt->seq % DMR_DATA_SEQ_MODULO);
}

int dmrData_encodeResponse(const struct dmrDataResponse *rsp, uint8_t *bursts)
{
    const bool selective = (rsp->kind == DMR_RESPONSE_SELECTIVE);

    startHeader(bursts, rsp->src, rsp->dst, rsp->sap);
    bursts[0] |= DPF_RESPONSE;
    bursts[8] = selective ? 1 : 0;
    bursts[9] = rsp->kind | (rsp->status % DMR_DATA_SEQ_MODULO);
    endHeader(bursts);

    if (selective == false)
        return 0;

    uint8_t *flags = bursts + DMR_DATA_BLOCK_BYTES;
    for (size_t i = 0; i < RESPONSE_FLAG_BYTES; i++)
        flags[i] = (rsp->received >> (8 * i)) & 0xFF;
    put32le(flags + RESPONSE_FLAG_BYTES, crc_dmr32(flags, RESPONSE_FLAG_BYTES));
    return 1;
}

void dmrData_rxReset(struct dmrDataRx *rx)
{
    rx->expected = 0;
    rx->received = 0;
    rx->total = 0;
    rx->good = 0;
    rx->rate = 0;
    rx->response = 0;
}

/*
 * Another try of the confirmed packet whose blocks are held: only those
 * missing may follow.
 */
static bool isRetryOfHeld(const struct dmrDataRx *rx, const uint8_t *h)
{
    return ((h[0] & DPF_MASK) == DPF_CONFIRMED)
        && ((h[8] & HEADER_FULL_MESSAGE) == 0) && (rx->good != 0)
        && (rx->format == DMR_DATA_CONFIRMED) && (rx->dst == get24(h + 2))
        && (rx->src == get24(h + 5)) && (rx->sap == (h[1] >> 4))
        && (rx->seq == ((h[9] >> 4) % DMR_DATA_SEQ_MODULO))
        && (rx->padOctets == getPadOctets(h));
}

static void rxResponseHeader(struct dmrDataRx *rx, const uint8_t *h)
{
    rx->heard.dst = get24(h + 2);
    rx->heard.src = get24(h + 5);
    rx->heard.sap = h[1] >> 4;
    rx->heard.kind = h[9] & RESPONSE_KIND_MASK;
    rx->heard.status = h[9] % DMR_DATA_SEQ_MODULO;
    rx->heard.received = 0;

    if (rx->heard.kind == DMR_RESPONSE_SELECTIVE) {
        rx->response = 1;
        rx->expected = 1;
    } else {
        rx->heardReady = 1;
    }
}

static void rxHeader(struct dmrDataRx *rx, const struct dmrDataBlock *block)
{
    const uint8_t *h = block->data;
    uint16_t crc = (h[10] << 8) | h[11];
    uint8_t blocks = h[8] & HEADER_BLOCKS_MASK;

    // Maybe noise: the blocks held for a retry stay
    rx->expected = 0;
    rx->response = 0;
    if ((block->crcOk == false) && (crc != headerCrc(h)))
        return;

    if (isRetryOfHeld(rx, h) && (blocks != 0) && (blocks <= rx->total)) {
        rx->expected = blocks;
        rx->received = 0;
        return;
    }

    dmrData_rxReset(rx);
    rx->wantsAnswer = 0;

    switch (h[0] & DPF_MASK) {
        case DPF_UNCONFIRMED:
            rx->format = DMR_DATA_UNCONFIRMED;
            rx->dd = DMR_DD_BINARY;
            rx->padOctets = getPadOctets(h);
            break;
        case DPF_CONFIRMED:
            rx->format = DMR_DATA_CONFIRMED;
            rx->dd = DMR_DD_BINARY;
            rx->padOctets = getPadOctets(h);
            rx->seq = (h[9] >> 4) % DMR_DATA_SEQ_MODULO;
            rx->wantsAnswer = ((h[0] & HEADER_ANSWER) != 0)
                           && ((h[0] & HEADER_GROUP) == 0);
            break;
        case DPF_DEFINED:
            blocks = (((h[0] >> 4) & 0x03) << 4) | (h[1] & 0x0F);
            rx->format = DMR_DATA_DEFINED;
            rx->dd = h[8] >> 2;
            rx->padOctets = h[9] / 8;
            break;
        case DPF_RESPONSE:
            rxResponseHeader(rx, h);
            return;
        default:
            return;
    }

    // Whether they fit is known with the rate of the first block
    if (blocks > DMR_DATA_MAX_BLOCKS)
        return;

    rx->dst = get24(h + 2);
    rx->src = get24(h + 5);
    rx->sap = h[1] >> 4;
    rx->group = (h[0] & HEADER_GROUP) != 0;
    rx->expected = blocks;
    rx->total = blocks;
}

static void rxResponseBlock(struct dmrDataRx *rx,
                            const struct dmrDataBlock *block)
{
    const uint8_t *flags = block->data;
    uint32_t crc = get32le(flags + RESPONSE_FLAG_BYTES);

    dmrData_rxReset(rx);
    if ((block->type != DMR_DATA_RATE12)
        || (crc != crc_dmr32(flags, RESPONSE_FLAG_BYTES)))
        return;

    for (size_t i = 0; i < RESPONSE_FLAG_BYTES; i++)
        rx->heard.received |= ((uint64_t)flags[i]) << (8 * i);
    rx->heardReady = 1;
}

/*
 * Put a block in its place: by its serial number when confirmed, else in the
 * order received.
 */
static void rxStore(struct dmrDataRx *rx, const struct dmrDataBlock *block)
{
    const uint8_t *user = block->data;
    size_t len = userBytes(block->type, rx->format);
    size_t pos = rx->received;

    if (rx->format == DMR_DATA_CONFIRMED) {
        uint16_t crc = ((user[0] & 0x01) << 8) | user[1];

        pos = user[0] >> 1;
        user += SERIAL_BYTES;
        if ((pos >= rx->total)
            || (crc != blockCrc(user, len, pos, block->type)))
            return;
    }

    if ((rx->rate != 0) && (rx->rate != block->type))
        return; // Noise: a packet has one rate
    if ((rx->total * len) > sizeof(rx->data))
        return;

    rx->rate = block->type;
    rx->good |= UINT64_C(1) << pos;
    memcpy(rx->data + (pos * len), user, len);
}

/*
 * Hand out the packet, once all its blocks are there.
 */
static bool rxComplete(struct dmrDataRx *rx, struct dmrDataPacket *pkt)
{
    size_t size = rx->total * userBytes(rx->rate, rx->format);
    size_t crcPos = size - DMR_DATA_CRC_BYTES;
    uint32_t crc = get32le(rx->data + crcPos);

    if ((crc != crc_dmr32(rx->data, crcPos)) || (rx->padOctets >= crcPos))
        return false;

    size_t len = crcPos - rx->padOctets;
    if (len > DMR_DATA_MTU)
        return false;

    pkt->src = rx->src;
    pkt->dst = rx->dst;
    pkt->sap = rx->sap;
    pkt->group = rx->group;
    pkt->format = rx->format;
    pkt->dd = rx->dd;
    pkt->rate = rx->rate;
    pkt->seq = rx->seq;
    pkt->len = len;
    memcpy(pkt->data, rx->data, len);

    rx->repeat = 0;
    if (rx->format == DMR_DATA_CONFIRMED) {
        rx->repeat = (rx->src == rx->lastSrc) && (rx->dst == rx->lastDst)
                  && (rx->seq == rx->lastSeq) && (crc == rx->lastCrc);
        rx->lastSrc = rx->src;
        rx->lastDst = rx->dst;
        rx->lastSeq = rx->seq;
        rx->lastCrc = crc;
    }

    return true;
}

/*
 * End of a transmission of blocks: the packet is complete, or a confirmed
 * one is kept for the blocks still missing.
 */
static bool rxEnd(struct dmrDataRx *rx, struct dmrDataPacket *pkt)
{
    const bool filled = (rx->good == allBlocks(rx->total));
    const bool done = filled && rxComplete(rx, pkt);

    if (rx->wantsAnswer) {
        struct dmrDataResponse *rsp = &rx->answer;
        rsp->src = rx->dst;
        rsp->dst = rx->src;
        rsp->sap = rx->sap;
        rsp->status = rx->seq;
        rsp->received = rx->good;
        rsp->kind = DMR_RESPONSE_NACK_CRC;
        if (done)
            rsp->kind = DMR_RESPONSE_ACK;
        else if ((filled == false) && (rx->good != 0))
            rsp->kind = DMR_RESPONSE_SELECTIVE;
        rx->answerReady = 1;

        // Flags of blocks past the end of the packet are set
        rsp->received |= ~allBlocks(rx->total);
    }

    if (filled || (rx->format != DMR_DATA_CONFIRMED))
        dmrData_rxReset(rx);
    rx->expected = 0;
    return done;
}

bool dmrData_rxBlock(struct dmrDataRx *rx, const struct dmrDataBlock *block,
                     struct dmrDataPacket *pkt)
{
    if (block->type == DMR_DATA_HEADER) {
        rxHeader(rx, block);
        return false;
    }

    if ((isDataBlock(block->type) == false) || (rx->expected == 0))
        return false;

    if (rx->response) {
        rxResponseBlock(rx, block);
        return false;
    }

    rxStore(rx, block);
    rx->received++;
    if (rx->received < rx->expected)
        return false;

    return rxEnd(rx, pkt);
}

bool dmrData_rxTimeout(struct dmrDataRx *rx, struct dmrDataPacket *pkt)
{
    if ((rx->expected == 0) || rx->response
        || (rx->format != DMR_DATA_CONFIRMED))
        return false;

    return rxEnd(rx, pkt);
}

bool dmrData_takeAnswer(struct dmrDataRx *rx, struct dmrDataResponse *rsp)
{
    if (rx->answerReady == 0)
        return false;

    *rsp = rx->answer;
    rx->answerReady = 0;
    return true;
}

bool dmrData_takeResponse(struct dmrDataRx *rx, struct dmrDataResponse *rsp)
{
    if (rx->heardReady == 0)
        return false;

    *rsp = rx->heard;
    rx->heardReady = 0;
    return true;
}
