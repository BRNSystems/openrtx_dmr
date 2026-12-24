/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_cps.h"
#include "core/hostlink.h"
#include "core/utils.h"
#include "hwconfig.h"
#include "interfaces/cps_io.h"
#include <errno.h>
#include <string.h>

#define ARG_BYTES 3 ///< Kind (1), first index (2).
#define ZONE_BYTES (sizeof(bankHdr_t) + (HOSTLINK_CPS_ZONE_MAX * 4))
#define RXGROUP_BYTES (1 + (HOSTLINK_CPS_RXGROUP_MAX * 4))

/*
 * Fill one record at rec, size bytes, zeroed first.
 *
 * @return true if the slot holds a record.
 */
static bool readContact(const uint16_t pos, uint8_t *rec)
{
    contact_t contact;

    if (cps_readContact(&contact, pos) != 0)
        return false;

    memcpy(rec, &contact, sizeof(contact));
    return true;
}

static bool readChannel(const uint16_t pos, uint8_t *rec)
{
    channel_t channel;

    if (cps_readChannel(&channel, pos) != 0)
        return false;

    memcpy(rec, &channel, sizeof(channel));
    return true;
}

static bool readZone(const uint16_t pos, uint8_t *rec)
{
    bankHdr_t header;

    if (cps_readBankHeader(&header, pos) != 0)
        return false;

    memcpy(rec, &header, sizeof(header));
    for (uint16_t i = 0; i < HOSTLINK_CPS_ZONE_MAX; i++) {
        int32_t channel = -1;
        if (i < header.ch_count)
            channel = cps_readBankData(pos, i);

        putLe32(rec + sizeof(header) + (i * 4), (uint32_t)channel);
    }

    return true;
}

#ifdef CONFIG_DMR
static bool readRxGroup(const uint16_t pos, uint8_t *rec)
{
    uint32_t ids[HOSTLINK_CPS_RXGROUP_MAX];

    int count = cps_readRxGroup(pos, ids, ARRAY_SIZE(ids));
    if (count < 0)
        return false;

    rec[0] = (uint8_t)count;
    for (int i = 0; i < count; i++)
        putLe32(rec + 1 + (i * 4), ids[i]);

    return true;
}
#endif

int hostlink_cpsRead(const uint8_t *arg, const size_t len, uint8_t *resp,
                     size_t *respLen)
{
    bool (*read)(const uint16_t pos, uint8_t *rec);
    size_t size;

    if (len != ARG_BYTES)
        return -EINVAL;

    switch (arg[0]) {
        case HOSTLINK_CPS_CONTACT:
            read = readContact;
            size = sizeof(contact_t);
            break;
        case HOSTLINK_CPS_CHANNEL:
            read = readChannel;
            size = sizeof(channel_t);
            break;
        case HOSTLINK_CPS_ZONE:
            read = readZone;
            size = ZONE_BYTES;
            break;
#ifdef CONFIG_DMR
        case HOSTLINK_CPS_RXGROUP:
            read = readRxGroup;
            size = RXGROUP_BYTES;
            break;
#endif
        default:
            return -ENOTSUP;
    }

    const uint16_t first = arg[1] | (arg[2] << 8);
    const size_t count = (HOSTLINK_CPS_READ_MAX - 1) / (1 + size);
    size_t n = 1;
    uint16_t pos = first;

    resp[0] = 0;
    for (size_t i = 0; (i < count) && (pos >= first); i++, pos++) {
        uint8_t *rec = resp + n + 1;

        memset(rec, 0, size);
        resp[n] = read(pos, rec) ? 1 : 0;
        n += 1 + size;
        resp[0]++;
    }

    *respLen = n;
    return 0;
}
