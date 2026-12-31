/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TOTP_H
#define TOTP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * One-time codes by the clock (TOTP, RFC 6238, with HMAC-SHA-1), and the file
 * with their keys, docs/specs/one-time-codes.md. The keys lie readable in
 * the file.
 */

#define TOTP_FILE "/otp/keys.txt" ///< Lines: name,key[,digits[,period]].
#define TOTP_NAME_SIZE 20U        ///< Bytes of a name with its NUL.
#define TOTP_KEY_MAX 64U          ///< Bytes of a key.
#define TOTP_ENTRIES_MAX 16U      ///< Accounts read from the file.
#define TOTP_DIGITS 6U            ///< Digits of a code, if not said.
#define TOTP_DIGITS_MAX 8U
#define TOTP_PERIOD 30U           ///< Seconds a code lasts, if not said.
#define TOTP_CODE_SIZE (TOTP_DIGITS_MAX + 1U)

/**
 * An account.
 */
struct totpEntry {
    char name[TOTP_NAME_SIZE];
    uint8_t key[TOTP_KEY_MAX];
    uint8_t keyLength; ///< Bytes of key.
    uint8_t digits;    ///< 6 to 8.
    uint8_t period;    ///< Seconds, 10 to 120.
};

/**
 * The accounts of the file.
 */
struct totpList {
    struct totpEntry entry[TOTP_ENTRIES_MAX];
    size_t count;
    uint16_t skipped; ///< Lines that were no account, or too many.
};

/**
 * Decode Base32 (RFC 4648) as services print it: small letters, spaces, dashes
 * and missing padding are accepted.
 *
 * @param text: NUL terminated.
 * @param data: the bytes.
 * @param size: room in data.
 * @return the bytes decoded, or -EINVAL.
 */
int totp_base32(const char *text, uint8_t *data, const size_t size);

/**
 * The code of a counter (HOTP, RFC 4226).
 *
 * @param entry: the account.
 * @param counter: the counter.
 * @param code: TOTP_CODE_SIZE bytes for the digits.
 */
void totp_hotp(const struct totpEntry *entry, const uint64_t counter,
               char *code);

/**
 * The code of a time.
 *
 * @param entry: the account.
 * @param time: UTC seconds since 2000.
 * @param code: TOTP_CODE_SIZE bytes for the digits.
 * @return seconds the code is still good for, 1 to the period.
 */
uint32_t totp_code(const struct totpEntry *entry, const uint32_t time,
                   char *code);

/**
 * Read a line of the file.
 *
 * @param line: NUL terminated, changed in place.
 * @param entry: the account.
 * @return 0, 1 for an empty line or a comment (#), -EINVAL.
 */
int totp_parseLine(char *line, struct totpEntry *entry);

/**
 * Read TOTP_FILE.
 *
 * @param list: the accounts.
 * @return 0, -ENOENT without the file, or another error.
 */
int totp_load(struct totpList *list);

#ifdef __cplusplus
}
#endif

#endif // TOTP_H
