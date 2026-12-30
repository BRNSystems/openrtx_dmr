/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NCM_H
#define NCM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Transfer blocks of a USB network card (USB CDC, Network Control Model
 * subclass 1.0, 3.2 and 3.3, 16-bit format): a header, tables of datagram
 * positions, and Ethernet frames. Hardware agnostic: the USB driver moves
 * the blocks.
 */

#define NCM_BLOCK_MAX 2048     ///< Bytes of a block, the least NCM allows.
#define NCM_FRAME_OFFSET 28    ///< Where the frame of a block we send is.
#define NCM_PARAMETER_BYTES 28 ///< NTB parameter structure.

/**
 * Position in a received block.
 */
struct ncmReader {
    const uint8_t *block;
    size_t len;     ///< Bytes of the block.
    size_t entry;   ///< Next entry of the table, 0 at the end.
    size_t end;     ///< End of the table.
    size_t next;    ///< Next table, 0 if this is the last one.
    uint8_t tables; ///< Tables that may still follow, against loops.
};

/**
 * Start to read a received block.
 *
 * @param reader: position, filled.
 * @param block: the block, which has to stay in place while it is read.
 * @param len: bytes received.
 * @return true if it is a valid block; else it reads as empty.
 */
bool ncm_open(struct ncmReader *reader, const uint8_t *block, const size_t len);

/**
 * Next frame of a block.
 *
 * @param reader: position.
 * @param len: filled with the length of the frame.
 * @return the frame, inside the block, or NULL after the last one.
 */
const uint8_t *ncm_next(struct ncmReader *reader, size_t *len);

/**
 * Put the headers of a block in front of its only frame, which is in place
 * already, NCM_FRAME_OFFSET into the block.
 *
 * @param block: the block.
 * @param frameLen: bytes of the frame.
 * @param sequence: block number, one more each time.
 * @return bytes of the block.
 */
size_t ncm_close(uint8_t *block, const size_t frameLen,
                 const uint16_t sequence);

/**
 * Answer to the class request GET_NTB_PARAMETERS.
 *
 * @param out: filled with NCM_PARAMETER_BYTES bytes.
 */
void ncm_parameters(uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif // NCM_H
