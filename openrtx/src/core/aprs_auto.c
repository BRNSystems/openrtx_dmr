/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/aprs_auto.h"
#include "core/gps.h"
#include "core/settings.h"
#include "core/utils.h"
#include "protocols/data/aprs.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

// 32-bit FNV-1a, http://www.isthe.com/chongo/tech/comp/fnv/
#define FNV_OFFSET 2166136261UL
#define FNV_PRIME 16777619UL

/*
 * Symbol "Emergency" of the alternate table, APRS Protocol Reference 1.0.1,
 * appendix 2: https://hamwaves.com/prs/doc/2000.aprs.1.01.pdf
 */
#define SOS_TABLE '\\'
#define SOS_SYMBOL '!'
#define BEACON_TABLE '/'
#define BEACON_SYMBOL '>'

/*
 * First bytes of the comment of an emergency,
 * http://www.aprs.org/aprs12/EmergencyCode.txt
 */
#define SOS_COMMENT "!EMERGENCY! SOS"
#define SOS_STATUS ">" SOS_COMMENT ", no position"

static const uint8_t beaconMinutes[APRS_BEACON_NUM] = {
    [APRS_BEACON_OFF] = 0, [APRS_BEACON_1M] = 1,   [APRS_BEACON_2M] = 2,
    [APRS_BEACON_5M] = 5,  [APRS_BEACON_10M] = 10, [APRS_BEACON_15M] = 15,
    [APRS_BEACON_30M] = 30, [APRS_BEACON_60M] = 60,
};

static const uint16_t moveMetres[APRS_MOVE_NUM] = {
    [APRS_MOVE_OFF] = 0,     [APRS_MOVE_100M] = 100,   [APRS_MOVE_200M] = 200,
    [APRS_MOVE_300M] = 300,  [APRS_MOVE_500M] = 500,   [APRS_MOVE_1KM] = 1000,
    [APRS_MOVE_2KM] = 2000,  [APRS_MOVE_3KM] = 3000,
};

static uint32_t hashAdd(uint32_t hash, const uint8_t *data, const size_t length)
{
    for (size_t i = 0; i < length; i++)
        hash = (hash ^ data[i]) * FNV_PRIME;

    return hash;
}

/*
 * The number of a message: up to five letters or digits after '{', APRS
 * 1.0.1 chapter 14. More may follow, as the reply of the later "{MM}AA".
 */
static size_t messageId(const uint8_t *information, const size_t length,
                        char *id)
{
    const uint8_t *mark = memchr(information, '{', length);
    size_t used = 0;

    if (mark != NULL) {
        const uint8_t *end = information + length;
        for (const uint8_t *p = mark + 1; p < end; p++) {
            if (!isalnum(*p) || (used == (APRS_AUTO_ID_SIZE - 1)))
                break;
            id[used++] = (char)*p;
        }
    }

    id[used] = '\0';
    return used;
}

void aprsAuto_enter(struct aprsAuto *a, const uint32_t now)
{
    a->entered = now;
    a->looked = now;
    a->quiet = false;
    a->ackWaits = false;
}

bool aprsAuto_message(struct aprsAuto *a, const char *from,
                      const uint8_t *information, const size_t length,
                      const uint32_t now)
{
    char id[APRS_AUTO_ID_SIZE];

    // Without a number it is not to be acknowledged, nor repeated by itself
    if (messageId(information, length, id) == 0)
        return false;

    uint32_t hash = hashAdd(FNV_OFFSET, (const uint8_t *)from, strlen(from));
    hash = hashAdd(hash, information, length);

    const bool same = a->messageKnown && (hash == a->messageHash);
    const bool repeat = same && ((now - a->messageAt) < APRS_AUTO_REPEAT_MS);
    if (!same)
        a->ackKnown = false;

    a->messageHash = hash;
    a->messageAt = now;
    a->messageKnown = true;
    a->ackWaits = !a->ackKnown || ((now - a->ackAt) >= APRS_AUTO_ACK_AGAIN_MS);
    memcpy(a->id, id, sizeof(a->id));
    strncpy(a->to, from, sizeof(a->to) - 1);
    a->to[sizeof(a->to) - 1] = '\0';

    return repeat;
}

static bool beaconDue(const struct aprsAuto *a, const struct aprsAutoWant *want,
                      const uint32_t now)
{
    if (!want->hasPosition || ((now - a->entered) < APRS_AUTO_SETTLE_MS))
        return false;

    const uint32_t minutes = (want->beacon < APRS_BEACON_NUM) ?
                                 beaconMinutes[want->beacon] :
                                 0;
    const uint32_t metres = (want->move < APRS_MOVE_NUM) ?
                                moveMetres[want->move] :
                                0;
    if ((minutes == 0) && (metres == 0))
        return false;
    if (!a->beaconKnown)
        return true;

    const uint32_t age = now - a->beaconAt;
    if (age < APRS_AUTO_MOVE_MS)
        return false;
    if ((minutes != 0) && (age >= (minutes * 60000U)))
        return true;

    return (metres != 0)
        && (gps_distance(a->latitude, a->longitude, want->latitude,
                         want->longitude)
            >= metres);
}

static bool sosDue(struct aprsAuto *a, const bool sos, const uint32_t now)
{
    if (sos != a->sosOn) {
        a->sosOn = sos;
        a->sosAt = now;
        a->sosKnown = false;
    }

    return sos && (!a->sosKnown || ((now - a->sosAt) >= APRS_AUTO_SOS_MS));
}

enum aprsAutoTask aprsAuto_next(struct aprsAuto *a,
                                const struct aprsAutoWant *want,
                                const bool quiet, const uint32_t now)
{
    if ((now - a->looked) < APRS_AUTO_LOOK_MS)
        return APRS_AUTO_NONE;

    // Quiet at two looks in a row
    const bool clear = quiet && a->quiet;
    a->looked = now;
    a->quiet = quiet;

    if (sosDue(a, want->sos, now)) {
        const uint32_t since = a->sosKnown ? APRS_AUTO_SOS_MS : 0;
        const uint32_t waited = now - a->sosAt - since;
        return (clear || (waited >= APRS_AUTO_SOS_WAIT_MS)) ? APRS_AUTO_SOS :
                                                              APRS_AUTO_NONE;
    }

    if (a->ackWaits && ((now - a->messageAt) >= APRS_AUTO_ACK_KEEP_MS))
        a->ackWaits = false;
    if (!clear)
        return APRS_AUTO_NONE;
    if (a->ackWaits && want->ack)
        return APRS_AUTO_ACK;

    return beaconDue(a, want, now) ? APRS_AUTO_BEACON : APRS_AUTO_NONE;
}

size_t aprsAuto_format(const struct aprsAuto *a, const enum aprsAutoTask task,
                       const struct aprsAutoWant *want, char *info)
{
    char text[sizeof("ack") + APRS_AUTO_ID_SIZE];
    bool ok = false;

    switch (task) {
        case APRS_AUTO_ACK:
            snprintf(text, sizeof(text), "ack%s", a->id);
            ok = aprs_format_message(a->to, text, info, APRS_AUTO_INFO_SIZE);
            break;
        case APRS_AUTO_BEACON:
            ok = aprs_format_position(want->latitude, want->longitude,
                                      BEACON_TABLE, BEACON_SYMBOL, "", info,
                                      APRS_AUTO_INFO_SIZE);
            break;
        case APRS_AUTO_SOS:
            if (want->hasPosition) {
                ok = aprs_format_position(want->latitude, want->longitude,
                                          SOS_TABLE, SOS_SYMBOL, SOS_COMMENT,
                                          info, APRS_AUTO_INFO_SIZE);
            } else {
                strcpy(info, SOS_STATUS);
                ok = true;
            }
            break;
        default:
            break;
    }

    return ok ? strlen(info) : 0;
}

void aprsAuto_sent(struct aprsAuto *a, const enum aprsAutoTask task,
                   const struct aprsAutoWant *want, const uint32_t now)
{
    a->quiet = false;

    if (task == APRS_AUTO_ACK) {
        a->ackWaits = false;
        a->ackKnown = true;
        a->ackAt = now;
        return;
    }
    if (task == APRS_AUTO_SOS) {
        a->sosAt = now;
        a->sosKnown = true;
    }
    // An SOS with a position is a beacon too
    if (want->hasPosition) {
        a->beaconAt = now;
        a->beaconKnown = true;
        a->latitude = want->latitude;
        a->longitude = want->longitude;
    }
}

void aprsAuto_path(const uint8_t choice, struct ax25_path *path)
{
    static const struct ax25_address wide[] = {
        { "WIDE1", 1, false },
        { "WIDE2", 1, false },
    };

    // The choices count the addresses: none, WIDE1-1, and WIDE2-1 after it
    path->length = (choice < APRS_PATH_NUM) ? choice : 0;
    memcpy(path->address, wide, path->length * sizeof(wide[0]));
}
