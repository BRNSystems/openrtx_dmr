/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CIPHER_H
#define CIPHER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Classical ciphers and text encodings of the Tools menu. None of them is
 * encryption in the modern sense: they are for puzzles, games and
 * teaching, and for the radio amateur's habit of encoding text (Morse).
 * Note that encrypted traffic is not allowed on amateur bands.
 */
enum cipherKind {
    CIPHER_CAESAR = 0, ///< Letters shifted by the key, 1 to 25.
    CIPHER_ROT13,      ///< Caesar by 13: its own inverse.
    CIPHER_ATBASH,     ///< A for Z, B for Y: its own inverse.
    CIPHER_VIGENERE,   ///< Caesar by each letter of a key word.
    CIPHER_MORSE,      ///< ".-" and "-..." groups, '/' between words.
    CIPHER_HEX,        ///< Two hex digits a byte.
    CIPHER_BASE64,     ///< RFC 4648 base64, with padding.
    CIPHER_BINARY,     ///< Eight 0/1 digits a byte, spaces between.
    CIPHER_COUNT,      ///< Number of kinds.
};

/**
 * @param kind: enum cipherKind.
 * @return its name, as the menu shows it.
 */
const char *cipher_name(const uint8_t kind);

/**
 * @param kind: enum cipherKind.
 * @return true if it takes a key: the Caesar shift, the Vigenere word.
 */
bool cipher_hasKey(const uint8_t kind);

/**
 * Encode or decode a text. Letters keep their case; other characters pass
 * through the letter ciphers unchanged. Decoding Morse, hex, base64 or
 * binary of a malformed text stops at the first bad group.
 *
 * @param kind: enum cipherKind.
 * @param decode: true to decode.
 * @param in: the text, NUL terminated.
 * @param key: the Caesar shift as decimal digits, or the Vigenere word;
 * ignored by the other kinds.
 * @param out: the result, NUL terminated, cut to fit.
 * @param outSize: bytes of out.
 * @return 0, -EINVAL for a bad key or a malformed text, -ENOSPC when the
 * result was cut.
 */
int cipher_apply(const uint8_t kind, const bool decode, const char *in,
                 const char *key, char *out, const size_t outSize);

#ifdef __cplusplus
}
#endif

#endif // CIPHER_H
