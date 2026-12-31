/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_AUTH_H
#define NET_AUTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/settings.h"
#include "core/sha256.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The network password (docs/specs/net-services.md, Security): what slows
 * guessing down, and the session of the host link over UDP, which proves
 * that both sides know the password without sending it. No heap, no
 * threads.
 */

#define NET_AUTH_NONCE_BYTES 16
#define NET_AUTH_PROOF_BYTES 16 ///< MAC of a login.
#define NET_AUTH_MAC_BYTES 12   ///< MAC of a datagram.
#define NET_AUTH_DATA_OFFSET 19 ///< Payload of a data datagram.
#define NET_AUTH_ANSWER_MAX 36  ///< Longest answer of netAuth_input().

/**
 * The passwords that open the radio.
 */
struct netPasswords {
    const char *full; ///< Reads and changes, empty for none.
    const char *read; ///< Only reads, empty for none.
};

/**
 * @param s: the settings, whose texts are pointed to.
 * @return the passwords now set. The one for reading counts only together
 * with the full one.
 */
struct netPasswords netAuth_passwords(const settings_t *s);

/**
 * Types of datagrams, after "RL".
 */
enum netAuthType {
    NET_AUTH_HELLO = 1,
    NET_AUTH_CHALLENGE = 2,
    NET_AUTH_LOGIN = 3,
    NET_AUTH_WELCOME = 4,
    NET_AUTH_DATA = 5,
    NET_AUTH_NO_SESSION = 6,
};

/**
 * Results of a login.
 */
enum netAuthResult {
    NET_AUTH_ACCEPTED = 0,
    NET_AUTH_REFUSED = 1, ///< Wrong password.
    NET_AUTH_WAIT = 2,    ///< Too many wrong ones.
};

/**
 * Wrong passwords in a row. All zero at first.
 */
struct netAuthLimit {
    uint32_t last;    ///< Tick of the last one, ms.
    uint8_t failures;
};

/**
 * @param limit: the wrong passwords.
 * @param now: tick, ms.
 * @return ms until the next try, 0 if it may be now.
 */
uint32_t netAuth_wait(const struct netAuthLimit *limit, const uint32_t now);

/**
 * Count a wrong password.
 *
 * @param limit: the wrong passwords.
 * @param now: tick, ms.
 */
void netAuth_failed(struct netAuthLimit *limit, const uint32_t now);

/**
 * The session of the host link over UDP.
 */
struct netAuthSession {
    uint32_t (*random)(void);
    struct netAuthLimit limit;
    uint32_t nonceTime; ///< When the nonce was made.
    uint32_t heard;     ///< Last valid datagram.
    uint32_t received;  ///< Highest counter received.
    uint32_t sent;      ///< Last counter sent.
    uint8_t key[SHA256_BYTES];
    uint8_t nonce[NET_AUTH_NONCE_BYTES];          ///< For the next login.
    char password[SETTINGS_NET_PASSWORD_MAX + 1]; ///< Logged in with.
    bool hasNonce;
    bool open;
    bool readOnly; ///< Logged in with the password for reading.
};

/**
 * Set up, without a session.
 *
 * @param s: the session.
 * @param random: a source of random numbers no one can predict.
 */
void netAuth_init(struct netAuthSession *s, uint32_t (*random)(void));

/**
 * @param s: the session, ended if it is too old or its password changed.
 * @param passwords: those now set.
 * @param now: tick, ms.
 * @return true if someone is logged in.
 */
bool netAuth_open(struct netAuthSession *s,
                  const struct netPasswords *passwords, const uint32_t now);

/**
 * Take a datagram.
 *
 * @param s: the session.
 * @param passwords: those now set.
 * @param data: the datagram.
 * @param len: its length.
 * @param now: tick, ms.
 * @param out: NET_AUTH_ANSWER_MAX bytes for an answer.
 * @param payload: set to the bytes for the host link, inside data, or NULL.
 * When set, even to no bytes, the sender is the one logged in.
 * @param payloadLen: set to their number.
 * @return bytes of the answer, 0 for none.
 */
size_t netAuth_input(struct netAuthSession *s,
                     const struct netPasswords *passwords, const uint8_t *data,
                     const size_t len, const uint32_t now, uint8_t *out,
                     const uint8_t **payload, size_t *payloadLen);

/**
 * Make a datagram of host link bytes, for the program logged in.
 *
 * @param s: an open session.
 * @param out: the datagram, its payload in place at NET_AUTH_DATA_OFFSET.
 * @param len: bytes of the payload.
 * @return bytes of the datagram.
 */
size_t netAuth_seal(struct netAuthSession *s, uint8_t *out, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // NET_AUTH_H
