/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CRC_H
#define CRC_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Compute the M17 16-bit CRC over a given block of data.
 *
 * Created using pycrc https://pycrc.org with the configuration:
 *  - Width         = 16
 *  - Poly          = 0x5935
 *  - XorIn         = 0xffff
 *  - ReflectIn     = False
 *  - XorOut        = 0x0000
 *  - ReflectOut    = False
 *  - Algorithm     = table-driven
 *
 * @param data: input data.
 * @param len: data length, in bytes.
 * @return A uint16_t M17 CRC.
 */
uint16_t crc_m17(const void *data, const size_t len);

/**
 * Compute the CCITT 16-bit CRC over a given block of data.
 *
 * @param data: input data.
 * @param len: data length, in bytes.
 * @return CCITT CRC.
 */
uint16_t crc_ccitt(const void *data, const size_t len);

/**
 * Continue a CCITT 16-bit CRC over one more block: crc_ccitt() of two blocks
 * one after the other equals crc_ccittUpdate() of the second block from the
 * crc_ccitt() of the first.
 *
 * @param crc: CRC of the blocks before, 0 for the first one.
 * @param data: input data.
 * @param len: data length, in bytes.
 * @return CCITT CRC of the blocks so far.
 */
uint16_t crc_ccittUpdate(uint16_t crc, const void *data, const size_t len);

/**
 * Compute the 16-bit CRC of an MDC1200 packet (docs/specs/msk-id.md): the
 * CCITT polynomial 0x1021, initial value 0, reflected, final XOR 0xFFFF.
 *
 * @param data: input data.
 * @param len: data length, in bytes.
 * @return the CRC, sent low byte first.
 */
uint16_t crc_mdc1200(const void *data, const size_t len);

/**
 * Compute the check bits of an MPT 1327 codeword, which FleetSync uses too
 * (docs/specs/msk-id.md): a 15-bit CRC with the polynomial 0x6815, initial
 * value 0, its last bit inverted, then a bit that makes the number of ones
 * even.
 *
 * @param data: input data, 6 bytes for a codeword.
 * @param len: data length, in bytes.
 * @return the 16 check bits, sent high byte first.
 */
uint16_t crc_mpt1327(const void *data, const size_t len);

/**
 * Compute the CRC-8/I-432-1 (CRC-8/ITU, the ATM header CRC) over a given block
 * of data: polynomial 0x07, initial value 0x00, not reflected, final XOR 0x55.
 * The final XOR keeps an all-zero block from checking as valid.
 *
 * @param data: input data.
 * @param len: data length, in bytes.
 * @return CRC-8/I-432-1, 0xA1 for the ASCII string "123456789".
 */
uint8_t crc_itu8(const void *data, const size_t len);

/**
 * Compute the 32-bit CRC of DMR packet data, ETSI TS 102 361-1 B.3.9: the
 * CRC-32 polynomial 0x04C11DB7, initial value 0, not reflected, no final
 * XOR, over the data with the two octets of each pair swapped (an odd last
 * octet stays in place). It is sent least significant octet first.
 *
 * @param data: input data.
 * @param len: data length, in bytes.
 * @return the CRC.
 */
uint32_t crc_dmr32(const void *data, const size_t len);

/**
 * Compute the 9-bit CRC of a block of DMR confirmed data, ETSI TS 102 361-1
 * B.3.10: polynomial x^9 + x^6 + x^4 + x^3 + 1, initial value 0, not
 * reflected, inverted, over the data octets, then the 7 bits of the serial
 * number. The mask of the block's rate is left to the caller.
 *
 * @param data: input data.
 * @param len: data length, in bytes.
 * @param serial: serial number of the block, 0 - 127.
 * @return the CRC.
 */
uint16_t crc_dmr9(const void *data, const size_t len, const uint8_t serial);

/**
 * Continue the CRC-32 of IEEE 802.3 (zlib, PNG): polynomial 0x04C11DB7
 * reflected, initial value and final XOR 0xFFFFFFFF.
 *
 * @param crc: CRC of the blocks before, 0 for the first one.
 * @param data: input data.
 * @param len: data length, in bytes.
 * @return CRC-32 of the blocks so far, 0xCBF43926 for the ASCII string
 * "123456789".
 */
uint32_t crc_ieee32Update(uint32_t crc, const void *data, const size_t len);

#ifdef __cplusplus
}
#endif

#endif /* CRC_H */
