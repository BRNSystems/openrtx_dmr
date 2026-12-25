/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/aprs_digi.h"

#include <string.h>

// 32-bit FNV-1a: http://www.isthe.com/chongo/tech/comp/fnv/
#define FNV_OFFSET 2166136261U
#define FNV_PRIME 16777619U

#define WIDE_PREFIX "WIDE"
#define WIDE_PREFIX_LENGTH 4U
#define WIDE_MAX_N 7U ///< Highest n of a WIDEn-N alias.

static uint32_t hashBytes(uint32_t hash, const void *data, const size_t length)
{
    const uint8_t *bytes = data;
    for (size_t i = 0; i < length; i++) {
        hash ^= bytes[i];
        hash *= FNV_PRIME;
    }

    return hash;
}

static uint32_t hashAddress(const uint32_t hash,
                            const struct ax25_address *address)
{
    const uint32_t h = hashBytes(hash, address->callsign,
                                 strlen(address->callsign));
    return hashBytes(h, &address->ssid, sizeof(address->ssid));
}

static bool sameAddress(const struct ax25_address *a,
                        const struct ax25_address *b)
{
    return (a->ssid == b->ssid) && (strcmp(a->callsign, b->callsign) == 0);
}

/**
 * @return n of a WIDEn alias, or 0 when the address is not one.
 */
static uint8_t wideN(const struct ax25_address *address)
{
    const char *call = address->callsign;
    if ((strncmp(call, WIDE_PREFIX, WIDE_PREFIX_LENGTH) != 0)
        || (call[WIDE_PREFIX_LENGTH + 1] != '\0'))
        return 0;

    const char digit = call[WIDE_PREFIX_LENGTH];
    if ((digit < '1') || (digit > (char)('0' + WIDE_MAX_N)))
        return 0;

    return (uint8_t)(digit - '0');
}

static bool isDupe(const struct aprs_digi *digi, const uint32_t hash,
                   const uint32_t now)
{
    for (size_t i = 0; i < digi->count; i++) {
        const struct aprs_digi_dupe *dupe = &digi->dupes[i];
        if ((dupe->hash == hash) && ((now - dupe->time) < APRS_DIGI_DUPE_MS))
            return true;
    }

    return false;
}

static void remember(struct aprs_digi *digi, const uint32_t hash,
                     const uint32_t now)
{
    digi->dupes[digi->next].hash = hash;
    digi->dupes[digi->next].time = now;
    digi->next = (uint8_t)((digi->next + 1U) % APRS_DIGI_DUPES);
    if (digi->count < APRS_DIGI_DUPES)
        digi->count++;
}

static void insertOwn(struct ax25_path *path, const size_t index,
                      const struct ax25_address *own)
{
    memmove(&path->address[index + 1], &path->address[index],
            (path->length - index) * sizeof(struct ax25_address));
    path->address[index] = *own;
    path->address[index].repeated = true;
    path->length++;
}

/**
 * Rewrite the first unused address of the path.
 *
 * @return true when this station repeats the frame.
 */
static bool rewritePath(const enum aprsDigi mode,
                        const struct ax25_address *own, struct ax25_path *path)
{
    size_t index = 0;
    while ((index < path->length) && path->address[index].repeated)
        index++;
    if (index >= path->length)
        return false;

    struct ax25_address *hop = &path->address[index];
    if (sameAddress(hop, own)) {
        hop->repeated = true;
        return true;
    }

    const uint8_t n = wideN(hop);
    if ((n == 0) || (hop->ssid == 0) || (hop->ssid > n))
        return false;

    const bool fillIn = (n == 1) && (hop->ssid == 1);
    const bool wide = (mode == APRS_DIGI_WIDE) && (n <= APRS_DIGI_MAX_N);
    if (!fillIn && !wide)
        return false;

    if (hop->ssid == 1) {
        *hop = *own;
        hop->repeated = true;
    } else {
        hop->ssid--;
        if (path->length < AX25_MAX_PATH)
            insertOwn(path, index, own);
    }

    return true;
}

void aprsDigi_init(struct aprs_digi *digi)
{
    memset(digi, 0, sizeof(*digi));
}

bool aprsDigi_process(struct aprs_digi *digi, const enum aprsDigi mode,
                      const struct ax25_address *own,
                      const struct ax25_address *destination,
                      const struct ax25_address *source, struct ax25_path *path,
                      const uint8_t *information, const size_t length,
                      const uint32_t now)
{
    if ((mode == APRS_DIGI_OFF) || sameAddress(source, own))
        return false;

    uint32_t hash = hashAddress(FNV_OFFSET, destination);
    hash = hashAddress(hash, source);
    hash = hashBytes(hash, information, length);
    if (isDupe(digi, hash, now))
        return false;

    // Work on a copy: a frame not repeated keeps its path
    struct ax25_path rewritten = *path;
    if (!rewritePath(mode, own, &rewritten))
        return false;

    *path = rewritten;
    remember(digi, hash, now);
    return true;
}
