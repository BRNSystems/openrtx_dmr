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
 * DMR packet data (ETSI TS 102 361-1 8.2 and 9.2, 102 361-3): a packet is a
 * data header and data blocks of one rate; the last block ends with a CRC-32
 * over the packet and its pad octets. Defined short data (9.2.12) has the
 * same blocks under a header of its own, which gives the coding of the data.
 *
 * Confirmed data adds a serial number and a CRC-9 to every block, and the
 * receiver answers with a response packet: all received, everything again,
 * or which blocks to send again. This module builds and reassembles the
 * bursts; dmr_arq.h is the sender's side of the answers, and the link layer
 * (interfaces/dmr.h) carries the bursts.
 */

#define DMR_DATA_MTU 500      ///< Largest packet carried, in bytes.
#define DMR_DATA_CRC_BYTES 4  ///< CRC-32 after the packet.
#define DMR_DATA_SEQ_MODULO 8 ///< Send sequence numbers, 0 - 7.

/**
 * Most data blocks of a packet: confirmed at rate 1/2, 10 octets in each.
 */
#define DMR_DATA_MAX_BLOCKS ((DMR_DATA_MTU + DMR_DATA_CRC_BYTES + 9) / 10)

/**
 * Bytes of the longest list of bursts: a data header, the blocks and a
 * terminator. No rate needs more than confirmed rate 1/2.
 */
#define DMR_DATA_TX_BYTES ((DMR_DATA_MAX_BLOCKS + 2) * DMR_DATA_BLOCK_BYTES)

/**
 * User data of the longest packet received, pad octets and CRC-32 included:
 * 43 unconfirmed rate 1/2 blocks.
 */
#define DMR_DATA_RX_BYTES 516

/// Quiet time after which a confirmed packet has ended early, in ms.
#define DMR_DATA_RX_TIMEOUT 300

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
    DMR_DATA_CONFIRMED,       ///< Confirmed data (C_HEAD).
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
    uint8_t rate;               ///< enum dmrDataType of the data blocks.
    uint8_t seq;                ///< Send sequence number, confirmed data only.
    uint8_t data[DMR_DATA_MTU]; ///< Packet.
    bool reply;                 ///< To send: the answer to one received.
};

/**
 * Answers to a confirmed packet: class and type of the response, ETSI
 * TS 102 361-1 table 8.3, as in the octet that also carries the status.
 */
enum dmrResponseKind {
    DMR_RESPONSE_ACK = 0x08,           ///< All received.
    DMR_RESPONSE_NACK_FORMAT = 0x40,   ///< Illegal format.
    DMR_RESPONSE_NACK_CRC = 0x48,      ///< The packet's CRC-32 failed.
    DMR_RESPONSE_NACK_MEMORY = 0x50,   ///< No memory at the receiver.
    DMR_RESPONSE_NACK_SEQUENCE = 0x68, ///< Out of sequence, status expected.
    DMR_RESPONSE_NACK_REFUSED = 0x60,  ///< Undeliverable.
    DMR_RESPONSE_NACK_DENIED = 0x70,   ///< Not allowed by the system.
    DMR_RESPONSE_SELECTIVE = 0x80,     ///< Send the missing blocks again.
};

/**
 * Response to a confirmed packet.
 */
struct dmrDataResponse {
    uint64_t received; ///< Bit N: block N was received, selective only.
    uint32_t src;      ///< Radio that answers.
    uint32_t dst;      ///< Radio that sent the packet.
    uint8_t sap;       ///< enum dmrSap of the packet.
    uint8_t kind;      ///< enum dmrResponseKind.
    uint8_t status;    ///< Sequence number, 0 - 7.
};

/**
 * Reassembly of a received packet, from its bursts.
 */
struct dmrDataRx {
    uint64_t good;                 ///< Bit N: confirmed block N is in data.
    struct dmrDataResponse answer; ///< Our answer to a confirmed packet.
    struct dmrDataResponse heard;  ///< Response received.
    uint32_t src;                  ///< Source, from the data header.
    uint32_t dst;                  ///< Destination, from the data header.
    uint32_t lastSrc;              ///< Source of the last confirmed packet.
    uint32_t lastDst;              ///< Its destination.
    uint32_t lastCrc;              ///< Its CRC-32.
    uint8_t data[DMR_DATA_RX_BYTES];
    uint8_t sap;                   ///< Service access point, from the header.
    uint8_t format;                ///< enum dmrDataFormat, from the header.
    uint8_t dd;                    ///< enum dmrDdFormat, from the header.
    uint8_t seq;                   ///< Send sequence number, from the header.
    uint8_t rate;      ///< enum dmrDataType, 0 before the first block.
    uint8_t expected;  ///< Blocks announced, 0 if nothing is received.
    uint8_t received;  ///< Blocks of this transmission so far.
    uint8_t total;     ///< Blocks of the packet.
    uint8_t padOctets; ///< Pad octets before the CRC-32.
    uint8_t lastSeq;   ///< Sequence number of the last one confirmed.
    // clang-format off
    uint8_t group       : 1, ///< Group destination, from the header.
            wantsAnswer : 1, ///< The sender asks for a response.
            response    : 1, ///< The blocks belong to a response packet.
            answerReady : 1, ///< answer is to be sent.
            heardReady  : 1, ///< heard is new.
            repeat      : 1, ///< The packet returned is the last one again.
            _unused     : 2;
    // clang-format on
};

/**
 * Build the bursts of a packet: a data header and the blocks. Confirmed
 * packets are sent whole, as a first try.
 *
 * @param pkt: packet to send.
 * @param bursts: destination, DMR_DATA_TX_BYTES long.
 * @return the number of data blocks, or -EINVAL for an empty or too long
 * packet, IDs out of the 24 bit range or an unknown rate.
 */
int dmrData_encode(const struct dmrDataPacket *pkt, uint8_t *bursts);

/**
 * Build the bursts of another try of a confirmed packet.
 *
 * @param pkt: packet to send.
 * @param received: bit N set: leave out block N, the receiver has it.
 * @param bursts: destination, DMR_DATA_TX_BYTES long.
 * @return the number of data blocks, or -EINVAL as dmrData_encode(), or if
 * no block is left.
 */
int dmrData_encodeRetry(const struct dmrDataPacket *pkt,
                        const uint64_t received, uint8_t *bursts);

/**
 * Build the link control of the terminator that ends confirmed data in
 * direct mode, and opens the time for the answer (ETSI TS 102 361-3 5.4.1).
 *
 * @param pkt: packet sent.
 * @param bursts: destination, DMR_DATA_BLOCK_BYTES long. The link layer adds
 * the parity octets.
 */
void dmrData_terminator(const struct dmrDataPacket *pkt, uint8_t *bursts);

/**
 * Build the bursts of a response packet: a data header, and a rate 1/2 block
 * for a selective one.
 *
 * @param rsp: response to send.
 * @param bursts: destination, DMR_DATA_TX_BYTES long.
 * @return the number of data blocks, 0 or 1.
 */
int dmrData_encodeResponse(const struct dmrDataResponse *rsp, uint8_t *bursts);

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
 * @return true when pkt holds a new packet, its CRC-32 checked. A confirmed
 * one may be the last packet again, its answer lost: see rx->repeat.
 */
bool dmrData_rxBlock(struct dmrDataRx *rx, const struct dmrDataBlock *block,
                     struct dmrDataPacket *pkt);

/**
 * End a confirmed packet whose last blocks were lost: to be called when no
 * burst came for DMR_DATA_RX_TIMEOUT. Does nothing outside of one.
 *
 * @param rx: reassembly state.
 * @param pkt: filled with the packet, if it was complete anyway.
 * @return as dmrData_rxBlock().
 */
bool dmrData_rxTimeout(struct dmrDataRx *rx, struct dmrDataPacket *pkt);

/**
 * Take the answer to the confirmed packet that just ended, whoever it was
 * for.
 *
 * @param rx: reassembly state.
 * @param rsp: filled with the answer.
 * @return true if there is one.
 */
bool dmrData_takeAnswer(struct dmrDataRx *rx, struct dmrDataResponse *rsp);

/**
 * Take a response just received, whoever it is for.
 *
 * @param rx: reassembly state.
 * @param rsp: filled with the response.
 * @return true if there is one.
 */
bool dmrData_takeResponse(struct dmrDataRx *rx, struct dmrDataResponse *rsp);

#ifdef __cplusplus
}
#endif

#endif // DMR_DATA_H
