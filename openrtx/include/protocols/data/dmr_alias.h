/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_ALIAS_H
#define DMR_ALIAS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DMR talker alias, docs/specs/dmr-extras.md 2: the name of the talker,
 * carried in full link control PDUs of the embedded signalling, FLCO 4 (the
 * header) and FLCO 5 to 7 (blocks 1 to 3), ETSI TS 102 361-2 7.1.1.1 and
 * 7.2.
 */

#define DMR_LC_BYTES 9        ///< FLCO, FID and 7 octets of data.
#define DMR_ALIAS_BLOCKS 4    ///< The header and three blocks.
#define DMR_ALIAS_MAX 31      ///< Characters, the 5-bit length of the header.
#define DMR_ALIAS_ISO8_MAX 27 ///< Characters of an 8-bit alias, the most sent.

/**
 * How the characters of an alias are stored.
 */
enum dmrAliasFormat {
    DMR_ALIAS_7BIT = 0,  ///< 7 bits a character, from the header's first bit.
    DMR_ALIAS_ISO8 = 1,  ///< ISO 8-bit.
    DMR_ALIAS_UTF8 = 2,  ///< UTF-8.
    DMR_ALIAS_UTF16 = 3, ///< UTF-16, big endian.
};

/**
 * Talker alias being received.
 */
struct dmrAliasRx {
    char text[DMR_ALIAS_MAX + 1];      ///< Characters so far, printable ASCII.
    uint8_t part[DMR_ALIAS_BLOCKS][7]; ///< Data octets of each LC.
    uint8_t have;                      ///< Bit n: LC n arrived.
    uint8_t format; ///< enum dmrAliasFormat, from the header.
    uint8_t length; ///< Characters announced by the header.
    bool complete;  ///< All the announced characters arrived.
};

/**
 * Forget the alias, as at a new talker.
 *
 * @param rx: alias being received.
 */
void dmrAlias_reset(struct dmrAliasRx *rx);

/**
 * Take one received embedded LC.
 *
 * @param rx: alias being received.
 * @param lc: DMR_LC_BYTES received bytes, the FLCO first.
 * @return true if the LC was a talker alias one and the text changed. A
 * header with another format or length starts a new alias.
 */
bool dmrAlias_rxLc(struct dmrAliasRx *rx, const uint8_t *lc);

/**
 * @param lc: DMR_LC_BYTES received bytes.
 * @return true for a talker alias LC of the standard feature set.
 */
bool dmrAlias_isLc(const uint8_t *lc);

/**
 * Build the LCs of an alias to send, in ISO 8-bit.
 *
 * @param text: printable ASCII, longer than DMR_ALIAS_ISO8_MAX is cut.
 * @param lc: destination, DMR_ALIAS_BLOCKS of DMR_LC_BYTES.
 * @return the number of LCs, the header first: 0 for an empty text.
 */
size_t dmrAlias_encode(const char *text, uint8_t (*lc)[DMR_LC_BYTES]);

#ifdef __cplusplus
}
#endif

#endif // DMR_ALIAS_H
