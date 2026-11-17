/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_DATA_H
#define DMR_DATA_H

#include "interfaces/dmr.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DMR packet data, unconfirmed delivery (ETSI TS 102 361-1 9.2.6, 102 361-3):
 * a packet is a data header and rate 1/2 data blocks; the last block ends
 * with a CRC-32 over the packet and its pad octets. Defined short data
 * (9.2.12) has the same blocks under a header of its own, which gives the
 * coding of the data. This module builds and reassembles the bursts; the
 * link layer (interfaces/dmr.h) carries them.
 */

#define DMR_DATA_MTU 500 ///< Largest packet carried, in bytes.

/**
 * Bursts of the largest packet: the data header, then the rate 1/2 blocks of
 * the packet, its pad octets and the CRC-32.
 */
#define DMR_DATA_MAX_BLOCKS \
    (1 + ((DMR_DATA_MTU + 4 + DMR_DATA_BLOCK_BYTES - 1) / DMR_DATA_BLOCK_BYTES))

/**
 * Service access points, ETSI TS 102 361-1 9.3.17.
 */
enum dmrSap {
    DMR_SAP_UDT = 0x00,         ///< Unified data transport.
    DMR_SAP_TCP_IP_HC = 0x02,   ///< TCP/IP header compression.
    DMR_SAP_UDP_IP_HC = 0x03,   ///< UDP/IP header compression.
    DMR_SAP_IP = 0x04,          ///< IP based packet data.
    DMR_SAP_ARP = 0x05,         ///< Address resolution.
    DMR_SAP_PROPRIETARY = 0x09, ///< Proprietary packet data.
    DMR_SAP_SHORT_DATA = 0x0A,  ///< Short data.
};

/**
 * Packet formats: the data packet format of the header, ETSI TS 102 361-1
 * 9.3.17, among those this module handles.
 */
enum dmrDataFormat {
    DMR_DATA_UNCONFIRMED = 0, ///< Unconfirmed data (U_HEAD).
    DMR_DATA_DEFINED,         ///< Defined short data (DD_HEAD).
};

/**
 * Coding of defined short data, ETSI TS 102 361-1 9.3.40 (DD format).
 */
enum dmrDdFormat {
    DMR_DD_BINARY = 0x00,
    DMR_DD_BCD = 0x01,
    DMR_DD_7BIT = 0x02,
    DMR_DD_ISO8859_1 = 0x03,
    DMR_DD_UTF8 = 0x12,
    DMR_DD_UTF16 = 0x13, ///< Big endian, unless a byte order mark says.
    DMR_DD_UTF16BE = 0x14,
    DMR_DD_UTF16LE = 0x15,
};

/**
 * A data packet.
 */
struct dmrDataPacket {
    uint32_t src;               ///< Source DMR ID.
    uint32_t dst;               ///< Destination DMR ID or talkgroup.
    uint16_t len;               ///< Bytes in data.
    uint8_t sap;                ///< enum dmrSap.
    bool group;                 ///< dst is a talkgroup.
    uint8_t format;             ///< enum dmrDataFormat.
    uint8_t dd;                 ///< enum dmrDdFormat, defined data only.
    uint8_t data[DMR_DATA_MTU]; ///< Packet.
};

/**
 * Reassembly of a received packet, from its bursts.
 */
struct dmrDataRx {
    uint8_t data[(DMR_DATA_MAX_BLOCKS - 1) * DMR_DATA_BLOCK_BYTES];
    uint32_t src;      ///< Source, from the data header.
    uint32_t dst;      ///< Destination, from the data header.
    uint8_t sap;       ///< Service access point, from the data header.
    bool group;        ///< Group destination, from the data header.
    uint8_t format;    ///< enum dmrDataFormat, from the data header.
    uint8_t dd;        ///< enum dmrDdFormat, from the data header.
    uint8_t expected;  ///< Rate 1/2 blocks announced, 0 if no header yet.
    uint8_t received;  ///< Rate 1/2 blocks received.
    uint8_t padOctets; ///< Pad octets before the CRC-32.
};

/**
 * Build the bursts of a packet.
 *
 * @param pkt: packet to send.
 * @param blocks: destination, DMR_DATA_MAX_BLOCKS long; the data header first.
 * @return the number of blocks, or -EINVAL for an empty or too long packet,
 * or IDs out of the 24 bit range.
 */
int dmrData_encode(const struct dmrDataPacket *pkt,
                   uint8_t (*blocks)[DMR_DATA_BLOCK_BYTES]);

/**
 * Forget any packet being received.
 *
 * @param rx: reassembly state.
 */
void dmrData_rxReset(struct dmrDataRx *rx);

/**
 * Add a received burst to the packet being reassembled.
 *
 * @param rx: reassembly state.
 * @param block: received burst.
 * @param pkt: filled with the packet when this burst completes one.
 * @return true when pkt holds a new packet, its CRC-32 checked.
 */
bool dmrData_rxBlock(struct dmrDataRx *rx, const struct dmrDataBlock *block,
                     struct dmrDataPacket *pkt);

#ifdef __cplusplus
}
#endif

#endif // DMR_DATA_H
