/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef IL2P_H
#define IL2P_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * IL2P, the "improved layer 2 protocol": AX.25 frames without flags and bit
 * stuffing, scrambled, in Reed-Solomon blocks. From the IL2P specification,
 * draft v0.6 of 16 March 2024, N. Carrillo (docs/specs/aprs-fec.md). Bytes go
 * out highest bit first, without NRZI.
 *
 * Only AX.25 UI frames without layer 3 are handled.
 */

#define IL2P_SYNC 0xF15E48U   ///< Sync word, 24 bits.
#define IL2P_SYNC_BYTES 3U    ///< Bytes of it.
#define IL2P_HEADER_BYTES 15U ///< Header with its parity.
#define IL2P_CRC_BYTES 4U     ///< Check at the end, optional.
#define IL2P_AX25_MAX 328U    ///< Longest AX.25 frame, without its FCS.
#define IL2P_PACKET_MAX 382U  ///< Longest packet, sync word and check too.

/**
 * Correct a block and take the scrambling off.
 *
 * @param block: data, then parity. The data is replaced.
 * @param dataLength: bytes of data.
 * @param parityLength: bytes of parity.
 * @return number of bytes corrected, or -EBADMSG.
 */
int il2p_decodeBlock(uint8_t *block, const size_t dataLength,
                     const size_t parityLength);

/**
 * Length of the packet a header begins.
 *
 * @param header: IL2P_HEADER_BYTES as received, unchanged.
 * @return bytes from the header to the end of the check at the end, or
 * -EBADMSG for a header that cannot be corrected or is too long, empty or not
 * of a UI frame.
 */
int il2p_packetLength(const uint8_t *header);

/**
 * Read a packet. Without a good check at the end, which not all stations
 * send, a block may have at most 6 wrong bytes instead of 8.
 *
 * @param packet: il2p_packetLength() bytes from the header on; changed.
 * @param length: number of them.
 * @param frame: filled with the AX.25 frame, without flags and FCS.
 * @param capacity: bytes of frame, IL2P_AX25_MAX is enough.
 * @return bytes of the frame, or -EBADMSG.
 */
int il2p_decode(uint8_t *packet, const size_t length, uint8_t *frame,
                const size_t capacity);

/**
 * Make a packet with a check at the end.
 *
 * @param frame: AX.25 UI frame, without flags and FCS.
 * @param length: bytes of it.
 * @param packet: filled, sync word first.
 * @param capacity: bytes of packet, IL2P_PACKET_MAX is enough.
 * @return bytes of the packet, or -EMSGSIZE.
 */
int il2p_encode(const uint8_t *frame, const size_t length, uint8_t *packet,
                const size_t capacity);

/**
 * Rewrite tones for ax25_modulator_generate(), which applies NRZI and sends
 * the lowest bit first.
 *
 * @param data: tones, highest bit first, 1 is mark; replaced.
 * @param length: bytes of them.
 */
void il2p_toNrzi(uint8_t *data, const size_t length);

#ifdef __cplusplus
}
#endif

#endif // IL2P_H
