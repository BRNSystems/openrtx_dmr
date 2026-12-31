/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_auth.h"
#include "core/utils.h"

#include <string.h>

#define FREE_TRIES 3 ///< Wrong passwords without a wait.
#define WAIT_MS 1000 ///< The first wait, doubled each time.
#define WAIT_MAX_MS 60000
#define NONCE_MS 30000 ///< From the challenge to the login.
#define IDLE_MS 300000 ///< A session without a datagram.
#define MS_PER_S 1000
#define HEADER_BYTES 3 ///< "RL" and the type.
#define COUNTER_BYTES 4
#define COUNTER_OFFSET HEADER_BYTES
#define MAC_OFFSET (COUNTER_OFFSET + COUNTER_BYTES)
#define HELLO_BYTES (HEADER_BYTES + NET_AUTH_NONCE_BYTES)
#define PROOF_OFFSET (HEADER_BYTES + (2 * NET_AUTH_NONCE_BYTES))
#define LOGIN_BYTES (PROOF_OFFSET + NET_AUTH_PROOF_BYTES)

/// Direction of a datagram, in its MAC.
enum direction {
    TO_RADIO = 0,
    TO_PC = 1,
};

struct netPasswords netAuth_passwords(const settings_t *s)
{
    return (struct netPasswords){
        .full = s->netPassword,
        .read = (s->netPassword[0] != '\0') ? s->netReadPassword : "",
    };
}

uint32_t netAuth_wait(const struct netAuthLimit *limit, const uint32_t now)
{
    if (limit->failures < FREE_TRIES)
        return 0;

    uint32_t wait = WAIT_MS << (limit->failures - FREE_TRIES);
    if (wait > WAIT_MAX_MS)
        wait = WAIT_MAX_MS;

    const uint32_t since = now - limit->last;
    return (since < wait) ? (wait - since) : 0;
}

void netAuth_failed(struct netAuthLimit *limit, const uint32_t now)
{
    limit->last = now;
    if ((limit->failures < FREE_TRIES)
        || ((WAIT_MS << (limit->failures - FREE_TRIES)) < WAIT_MAX_MS))
        limit->failures++;
}

/*
 * Key of a session of the two nonces, which follow each other as in a login.
 */
static void makeKey(const char *password, const uint8_t *nonces, uint8_t *key)
{
    static const char label[] = "OpenRTX host link";
    struct hmacSha256 ctx;

    hmacSha256_init(&ctx, password, strlen(password));
    hmacSha256_update(&ctx, label, sizeof(label) - 1);
    hmacSha256_update(&ctx, nonces, 2 * NET_AUTH_NONCE_BYTES);
    hmacSha256_final(&ctx, key);
}

static void makeProof(const uint8_t *key, const char *text, uint8_t *mac)
{
    struct hmacSha256 ctx;

    hmacSha256_init(&ctx, key, SHA256_BYTES);
    hmacSha256_update(&ctx, text, strlen(text));
    hmacSha256_final(&ctx, mac);
}

/*
 * MAC of a data datagram, over its direction, counter and payload.
 */
static void makeMac(const struct netAuthSession *s, const uint8_t direction,
                    const uint8_t *data, const size_t len, uint8_t *mac)
{
    struct hmacSha256 ctx;

    hmacSha256_init(&ctx, s->key, sizeof(s->key));
    hmacSha256_update(&ctx, &direction, 1);
    hmacSha256_update(&ctx, data + COUNTER_OFFSET, COUNTER_BYTES);
    hmacSha256_update(&ctx, data + NET_AUTH_DATA_OFFSET,
                      len - NET_AUTH_DATA_OFFSET);
    hmacSha256_final(&ctx, mac);
}

static void putHeader(uint8_t *out, const enum netAuthType type)
{
    out[0] = 'R';
    out[1] = 'L';
    out[2] = type;
}

static size_t noSession(uint8_t *out)
{
    putHeader(out, NET_AUTH_NO_SESSION);
    return HEADER_BYTES;
}

static size_t challenge(struct netAuthSession *s,
                        const struct netPasswords *passwords,
                        const uint8_t *data, const uint32_t now, uint8_t *out)
{
    // Kept for a while: others asking must not spoil a login under way
    if ((s->hasNonce == false) || ((now - s->nonceTime) >= NONCE_MS)) {
        for (size_t i = 0; i < NET_AUTH_NONCE_BYTES; i += sizeof(uint32_t))
            putLe32(s->nonce + i, s->random());
        s->nonceTime = now;
        s->hasNonce = true;
    }

    putHeader(out, NET_AUTH_CHALLENGE);
    uint8_t *p = out + HEADER_BYTES;
    *p++ = (passwords->full[0] != '\0') ? 1 : 0;
    memcpy(p, data + HEADER_BYTES, NET_AUTH_NONCE_BYTES);
    p += NET_AUTH_NONCE_BYTES;
    memcpy(p, s->nonce, NET_AUTH_NONCE_BYTES);
    return (p + NET_AUTH_NONCE_BYTES) - out;
}

/*
 * Whether a login proves this password.
 *
 * @param key: set to the key of the session it would open.
 */
static bool proves(const char *password, const uint8_t *data, uint8_t *key)
{
    uint8_t proof[SHA256_BYTES];

    if (password[0] == '\0')
        return false;

    makeKey(password, data + HEADER_BYTES, key);
    makeProof(key, "login", proof);
    return sha256_same(proof, data + PROOF_OFFSET, NET_AUTH_PROOF_BYTES);
}

/*
 * Check a login and open the session.
 *
 * @param proof: set to the proof of the radio when accepted.
 */
static enum netAuthResult login(struct netAuthSession *s,
                                const struct netPasswords *passwords,
                                const uint8_t *data, const uint32_t now,
                                uint8_t *proof)
{
    const char *password = passwords->full;
    uint8_t key[SHA256_BYTES];

    if (netAuth_wait(&s->limit, now) != 0)
        return NET_AUTH_WAIT;

    const bool full = proves(password, data, key);
    if (full == false)
        password = passwords->read;
    if ((full == false) && !proves(password, data, key)) {
        netAuth_failed(&s->limit, now);
        return NET_AUTH_REFUSED;
    }

    makeProof(key, "welcome", proof);
    memcpy(s->key, key, sizeof(s->key));
    strncpy(s->password, password, SETTINGS_NET_PASSWORD_MAX);
    s->limit.failures = 0;
    s->hasNonce = false;
    s->heard = now;
    s->received = 0;
    s->sent = 0;
    s->readOnly = (full == false);
    s->open = true;
    return NET_AUTH_ACCEPTED;
}

static size_t answerLogin(struct netAuthSession *s,
                          const struct netPasswords *passwords,
                          const uint8_t *data, const uint32_t now, uint8_t *out,
                          const uint8_t **payload)
{
    const uint8_t *nonce = data + HELLO_BYTES;
    uint8_t proof[SHA256_BYTES];

    // An old nonce is no wrong password: the PC starts again
    if ((passwords->full[0] == '\0') || (s->hasNonce == false)
        || ((now - s->nonceTime) >= NONCE_MS)
        || (memcmp(nonce, s->nonce, NET_AUTH_NONCE_BYTES) != 0))
        return noSession(out);

    const enum netAuthResult result = login(s, passwords, data, now, proof);
    uint8_t *p = out + HEADER_BYTES;

    putHeader(out, NET_AUTH_WELCOME);
    *p++ = result;
    memcpy(p, data + HEADER_BYTES, NET_AUTH_NONCE_BYTES);
    p += NET_AUTH_NONCE_BYTES;
    if (result == NET_AUTH_ACCEPTED) {
        *payload = data + LOGIN_BYTES;
        memcpy(p, proof, NET_AUTH_PROOF_BYTES);
        p += NET_AUTH_PROOF_BYTES;
    } else {
        *p++ = (netAuth_wait(&s->limit, now) + MS_PER_S - 1) / MS_PER_S;
    }

    return p - out;
}

void netAuth_init(struct netAuthSession *s, uint32_t (*random)(void))
{
    memset(s, 0x00, sizeof(*s));
    s->random = random;
}

bool netAuth_open(struct netAuthSession *s,
                  const struct netPasswords *passwords, const uint32_t now)
{
    const char *password = s->readOnly ? passwords->read : passwords->full;

    if (s->open
        && (((now - s->heard) >= IDLE_MS)
            || (strcmp(s->password, password) != 0))) {
        s->open = false;
        memset(s->key, 0x00, sizeof(s->key));
        memset(s->password, 0x00, sizeof(s->password));
    }

    return s->open;
}

size_t netAuth_input(struct netAuthSession *s,
                     const struct netPasswords *passwords, const uint8_t *data,
                     const size_t len, const uint32_t now, uint8_t *out,
                     const uint8_t **payload, size_t *payloadLen)
{
    uint8_t mac[SHA256_BYTES];

    *payload = NULL;
    *payloadLen = 0;
    if ((len < HEADER_BYTES) || (data[0] != 'R') || (data[1] != 'L'))
        return 0;

    if ((data[2] == NET_AUTH_HELLO) && (len == HELLO_BYTES))
        return challenge(s, passwords, data, now, out);
    if ((data[2] == NET_AUTH_LOGIN) && (len == LOGIN_BYTES))
        return answerLogin(s, passwords, data, now, out, payload);
    if ((data[2] != NET_AUTH_DATA) || (len < NET_AUTH_DATA_OFFSET))
        return 0;

    if (netAuth_open(s, passwords, now) == false)
        return noSession(out);
    makeMac(s, TO_RADIO, data, len, mac);
    if (!sha256_same(mac, data + MAC_OFFSET, NET_AUTH_MAC_BYTES))
        return noSession(out);

    const uint32_t counter = getLe32(data + COUNTER_OFFSET);
    if (counter <= s->received)
        return 0;

    s->received = counter;
    s->heard = now;
    *payload = data + NET_AUTH_DATA_OFFSET;
    *payloadLen = len - NET_AUTH_DATA_OFFSET;
    return 0;
}

size_t netAuth_seal(struct netAuthSession *s, uint8_t *out, const size_t len)
{
    uint8_t mac[SHA256_BYTES];
    const size_t total = NET_AUTH_DATA_OFFSET + len;

    putHeader(out, NET_AUTH_DATA);
    putLe32(out + COUNTER_OFFSET, ++s->sent);
    makeMac(s, TO_PC, out, total, mac);
    memcpy(out + MAC_OFFSET, mac, NET_AUTH_MAC_BYTES);
    return total;
}
