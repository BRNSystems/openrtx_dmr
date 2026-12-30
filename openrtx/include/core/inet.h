/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INET_H
#define INET_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * One's complement sum of 16-bit words, RFC 1071, carried on from sum. An
 * odd byte at the end counts as the high half of a word.
 *
 * @param sum: sum so far, 0 to begin.
 * @param data: bytes to add.
 * @param len: their number.
 * @return the sum, for inet_fold().
 */
uint32_t inet_sum(uint32_t sum, const uint8_t *data, const size_t len);

/**
 * @param sum: from inet_sum().
 * @return the Internet checksum.
 */
uint16_t inet_fold(uint32_t sum);

/**
 * Internet checksum of one block.
 *
 * @return the checksum: 0 over a block that includes its right checksum.
 */
uint16_t inet_checksum(const uint8_t *data, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // INET_H
