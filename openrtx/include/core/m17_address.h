/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_ADDRESS_H
#define M17_ADDRESS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The M17 address of a codeplug contact (m17Contact_t) as the callsign it
 * encodes, for the C code that shows, edits or calls it.
 */

#define M17_ADDRESS_SIZE 6     ///< Bytes of an encoded address.
#define M17_ADDRESS_CALL_MAX 9 ///< Characters of a callsign.

/**
 * Encode a callsign. Letters are encoded upper case; "ALL" is broadcast.
 *
 * @param call: callsign, 1 to M17_ADDRESS_CALL_MAX of A-Z, 0-9, '-', '/',
 * '.' and space, not starting or ending with a space.
 * @param address: filled with M17_ADDRESS_SIZE bytes on success.
 * @return 0, or -EINVAL for a callsign that cannot be encoded.
 */
int m17addr_encode(const char *call, uint8_t *address);

/**
 * Decode an address.
 *
 * @param address: M17_ADDRESS_SIZE bytes.
 * @param call: filled with M17_ADDRESS_CALL_MAX + 1 bytes: the callsign, NUL
 * terminated, or an empty string on failure.
 * @return 0, or -EINVAL for the invalid address, all zeros.
 */
int m17addr_decode(const uint8_t *address, char *call);

#ifdef __cplusplus
}
#endif

#endif // M17_ADDRESS_H
