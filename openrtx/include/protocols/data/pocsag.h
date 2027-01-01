/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: Apache-2.0 AND GPL-3.0-or-later
 *
 * POCSAG encoder and decoder, ported from the BRN-POCSAG UV-K5 firmware
 * (app/pocsag.c, Apache License 2.0, Bruno Rybarsky).
 */

#ifndef POCSAG_H
#define POCSAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POCSAG_SYNC_WORD 0x7CD215D8UL
#define POCSAG_IDLE_WORD 0x7A89C197UL
#define POCSAG_MAX_RIC 0x1FFFFFUL     ///< 21 bit capcode.
#define POCSAG_ANY_RIC 0xFFFFFFFFUL   ///< pocsag_decode(): any RIC.
#define POCSAG_MAX_MESSAGE_LENGTH 40U ///< Longest alphanumeric page.
#define POCSAG_PREAMBLE_BYTES 72U     ///< 576 bits of 1010...
#define POCSAG_BATCH_WORDS 16U
#define POCSAG_BATCH_BYTES (4U + POCSAG_BATCH_WORDS * 4U)
#define POCSAG_BATCH_COUNT 2U

/**
 * Size of every frame pocsag_encode() produces: preamble plus two batches.
 */
#define POCSAG_MAX_FRAME_SIZE \
    (POCSAG_PREAMBLE_BYTES + POCSAG_BATCH_COUNT * POCSAG_BATCH_BYTES)

/**
 * Where a decoded page went.
 */
struct pocsag_address {
    uint32_t ric;     ///< 21 bit capcode.
    uint8_t function; ///< Function bits of the address codeword, 0 to 3.
    uint8_t wrong;    ///< Wrong bits corrected in the page.
    bool cut;         ///< Its end is lost: a codeword was not readable.
};

/**
 * Encode an alphanumeric page.
 *
 * @param capcode: 21 bit destination RIC.
 * @param message: printable ASCII text, up to POCSAG_MAX_MESSAGE_LENGTH.
 * @param output: bit stream, MSB of output[0] first, 1 = logical one.
 * @param capacity: size of output, at least POCSAG_MAX_FRAME_SIZE.
 * @param size: number of bytes written.
 * @return true on success.
 */
bool pocsag_encode(uint32_t capcode, const char *message, uint8_t *output,
                   size_t capacity, size_t *size);

/**
 * Find a sync codeword (either polarity) in a bit stream and decode the first
 * page addressed to the given RIC: numeric (BCD digits) when the address
 * function bits are 0, alphanumeric (7 bit ASCII) otherwise.
 *
 * @param input: bit stream, MSB of input[0] first.
 * @param size: size of input, in bytes.
 * @param capcode: RIC to accept, or POCSAG_ANY_RIC.
 * @param sender: RIC and function of the decoded page, may be NULL.
 * @param message: decoded text.
 * @param capacity: size of message.
 * @return true if a page was decoded.
 */
bool pocsag_decode(const uint8_t *input, size_t size, uint32_t capcode,
                   struct pocsag_address *sender, char *message,
                   size_t capacity);

/**
 * Check a 32 bit word against the sync codeword, allowing a few bit errors.
 *
 * @param word: received word.
 * @return 1 for a normal sync, -1 for an inverted one, 0 for no sync.
 */
int pocsag_checkSync(uint32_t word);

#ifdef __cplusplus
}
#endif

#endif // POCSAG_H
