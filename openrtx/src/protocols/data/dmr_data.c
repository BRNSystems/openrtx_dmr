/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Data header and packet CRCs: ETSI TS 102 361-1 9.2.6, B.3.8, B.3.9 and
 * B.3.12, checked against captured traffic in tests/unit/dmr_sms.cpp.
 */

#include "protocols/data/dmr_data.h"
#include "core/crc.h"
#include <errno.h>
#include <string.h>

#define HEADER_CRC_MASK 0xCCCC ///< Data header, ETSI TS 102 361-1 B.3.12.
#define HEADER_CRC_BYTES 10    ///< Header octets covered by its CRC.
#define CRC32_BYTES 4
#define MAX_ID 0xFFFFFF

/* Header fields, ETSI TS 102 361-1 9.2.6, 9.2.12, 9.3.17 and 9.3.18 */
enum dataHeaderField {
    DPF_MASK = 0x0F,
    DPF_UNCONFIRMED = 0x02, ///< Data packet format: unconfirmed data.
    DPF_DEFINED = 0x0D,     ///< Data packet format: defined short data.
    HEADER_GROUP = 0x80,
    HEADER_FULL_MESSAGE = 0x80,
    DD_FULL_MESSAGE = 0x01, ///< Octet 8 of a defined data header.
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

static uint16_t headerCrc(const uint8_t *header)
{
    return ~crc_ccitt(header, HEADER_CRC_BYTES) ^ HEADER_CRC_MASK;
}

/*
 * Unconfirmed data header: pad octet count and blocks to follow.
 */
static void unconfirmedHeader(uint8_t *header, const size_t dataBlocks,
                              const size_t padOctets)
{
    header[0] |= ((padOctets >> 4) & 0x01) << 4 | DPF_UNCONFIRMED;
    header[1] |= padOctets & 0x0F;
    header[8] = HEADER_FULL_MESSAGE | dataBlocks;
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

static void buildHeader(const struct dmrDataPacket *pkt, uint8_t *header,
                        const size_t dataBlocks, const size_t padOctets)
{
    uint16_t crc;

    memset(header, 0x00, DMR_DATA_BLOCK_BYTES);
    if (pkt->group)
        header[0] |= HEADER_GROUP;
    header[1] = (pkt->sap & 0x0F) << 4;
    put24(header + 2, pkt->dst);
    put24(header + 5, pkt->src);

    if (pkt->format == DMR_DATA_DEFINED)
        definedHeader(pkt, header, dataBlocks, padOctets);
    else
        unconfirmedHeader(header, dataBlocks, padOctets);

    crc = headerCrc(header);
    header[10] = crc >> 8;
    header[11] = crc & 0xFF;
}

int dmrData_encode(const struct dmrDataPacket *pkt,
                   uint8_t (*blocks)[DMR_DATA_BLOCK_BYTES])
{
    if ((pkt->len == 0) || (pkt->len > DMR_DATA_MTU) || (pkt->src == 0)
        || (pkt->src > MAX_ID) || (pkt->dst == 0) || (pkt->dst > MAX_ID))
        return -EINVAL;

    size_t dataBlocks = (pkt->len + CRC32_BYTES + DMR_DATA_BLOCK_BYTES - 1)
                      / DMR_DATA_BLOCK_BYTES;
    size_t userLen = (dataBlocks * DMR_DATA_BLOCK_BYTES) - CRC32_BYTES;
    size_t padOctets = userLen - pkt->len;

    // The packet goes in the data blocks, after the data header
    uint8_t *data = blocks[1];
    memcpy(data, pkt->data, pkt->len);
    memset(data + pkt->len, 0x00, padOctets);

    uint32_t crc = crc_dmr32(data, userLen);
    for (size_t i = 0; i < CRC32_BYTES; i++)
        data[userLen + i] = (crc >> (8 * i)) & 0xFF;

    buildHeader(pkt, blocks[0], dataBlocks, padOctets);
    return 1 + dataBlocks;
}

void dmrData_rxReset(struct dmrDataRx *rx)
{
    rx->expected = 0;
    rx->received = 0;
}

static void rxHeader(struct dmrDataRx *rx, const struct dmrDataBlock *block)
{
    const uint8_t *h = block->data;
    uint16_t crc = (h[10] << 8) | h[11];
    bool crcOk = block->crcOk || (crc == headerCrc(h));
    size_t maxBlocks = sizeof(rx->data) / DMR_DATA_BLOCK_BYTES;
    uint8_t blocks;

    dmrData_rxReset(rx);
    if (crcOk == false)
        return;

    switch (h[0] & DPF_MASK) {
        case DPF_UNCONFIRMED:
            blocks = h[8] & 0x7F;
            rx->format = DMR_DATA_UNCONFIRMED;
            rx->dd = DMR_DD_BINARY;
            rx->padOctets = (((h[0] >> 4) & 0x01) << 4) | (h[1] & 0x0F);
            break;
        case DPF_DEFINED:
            blocks = (((h[0] >> 4) & 0x03) << 4) | (h[1] & 0x0F);
            rx->format = DMR_DATA_DEFINED;
            rx->dd = h[8] >> 2;
            rx->padOctets = h[9] / 8;
            break;
        default:
            return;
    }

    if ((blocks == 0) || (blocks > maxBlocks))
        return;

    rx->dst = get24(h + 2);
    rx->src = get24(h + 5);
    rx->sap = h[1] >> 4;
    rx->group = (h[0] & HEADER_GROUP) != 0;
    rx->expected = blocks;
}

static bool rxComplete(const struct dmrDataRx *rx, struct dmrDataPacket *pkt)
{
    size_t userLen = (rx->expected * DMR_DATA_BLOCK_BYTES) - CRC32_BYTES;
    const uint8_t *crcBytes = rx->data + userLen;
    uint32_t crc = 0;

    for (size_t i = 0; i < CRC32_BYTES; i++)
        crc |= ((uint32_t)crcBytes[i]) << (8 * i);

    if ((crc != crc_dmr32(rx->data, userLen)) || (rx->padOctets > userLen))
        return false;

    size_t len = userLen - rx->padOctets;
    if ((len == 0) || (len > DMR_DATA_MTU))
        return false;

    pkt->src = rx->src;
    pkt->dst = rx->dst;
    pkt->sap = rx->sap;
    pkt->group = rx->group;
    pkt->format = rx->format;
    pkt->dd = rx->dd;
    pkt->len = len;
    memcpy(pkt->data, rx->data, len);
    return true;
}

bool dmrData_rxBlock(struct dmrDataRx *rx, const struct dmrDataBlock *block,
                     struct dmrDataPacket *pkt)
{
    bool ret = false;

    if (block->type == DMR_DATA_HEADER) {
        rxHeader(rx, block);
    } else if ((block->type == DMR_DATA_RATE12) && (rx->expected != 0)) {
        memcpy(rx->data + (rx->received * DMR_DATA_BLOCK_BYTES), block->data,
               DMR_DATA_BLOCK_BYTES);
        rx->received++;

        if (rx->received == rx->expected) {
            ret = rxComplete(rx, pkt);
            dmrData_rxReset(rx);
        }
    }

    return ret;
}
