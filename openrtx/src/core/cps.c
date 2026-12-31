/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "core/cps.h"
#include "core/dcs.h"
#include "interfaces/cps_io.h"
#include <errno.h>
#include <string.h>
#include <strings.h>

#define DMR_DEFAULT_CC 1 ///< Colour code of a new DMR channel or VFO.

/*
 * Values of slotMark in dmrContact_t. The bits held whatever was in memory in
 * codeplugs migrated before contacts had a timeslot: these two are not what
 * zeros, ones, text, addresses or the fill of an unused stack leave there.
 */
#define SLOT_MARK_1 0x12U ///< Timeslot 1.
#define SLOT_MARK_2 0x19U ///< Timeslot 2.

const uint16_t ctcss_tone[CTCSS_FREQ_NUM] =
{
    670, 693, 719, 744, 770, 797, 825, 854, 885, 915, 948, 974, 1000, 1035,
    1072, 1109, 1148, 1188, 1230, 1273, 1318, 1365, 1413, 1462, 1514, 1567,
    1598, 1622, 1655, 1679, 1713, 1738, 1773, 1799, 1835, 1862, 1899, 1928,
    1966, 1995, 2035, 2065, 2107, 2181, 2257, 2291, 2336, 2418, 2503, 2541
};

channel_t cps_getDefaultChannel()
{
    channel_t channel;

    // Name, description and the mode's block start empty
    memset(&channel, 0, sizeof(channel));

    #ifdef PLATFORM_MOD17
    channel.mode      = OPMODE_M17;
    #else
    channel.mode      = OPMODE_FM;
    #endif
    channel.bandwidth = BW_25;
    channel.power     = 1000;   // 1W
    channel.rx_only   = false;  // Enable tx by default

    // Set initial frequency based on supported bands
    const hwInfo_t* hwinfo  = platform_getHwInfo();
    if(hwinfo->uhf_band)
    {
        channel.rx_frequency = 430000000;
        channel.tx_frequency = 430000000;
    }
    else if(hwinfo->vhf_band)
    {
        channel.rx_frequency = 144000000;
        channel.tx_frequency = 144000000;
    }

    channel.fm.rxToneEn = 0; //disabled
    channel.fm.rxTone   = 0; //and no ctcss/dcs selected
    channel.fm.txToneEn = 0;
    channel.fm.txTone   = 0;
    channel.fm.rxToneType = TONE_CTCSS;
    channel.fm.txToneType = TONE_CTCSS;
    return channel;
}

void cps_setDmrDefaults(channel_t *channel)
{
    memset(&channel->dmr, 0, sizeof(channel->dmr));
    channel->dmr.rxColorCode = DMR_DEFAULT_CC;
    channel->dmr.txColorCode = DMR_DEFAULT_CC;
    channel->dmr.dmr_timeslot = 1;
}

uint8_t cps_contactSlot(const contact_t *contact)
{
    if (contact->mode == OPMODE_M17)
        return 0;

    switch (contact->info.dmr.slotMark) {
        case SLOT_MARK_1:
            return 1;
        case SLOT_MARK_2:
            return 2;
        default:
            return 0;
    }
}

void cps_setContactSlot(contact_t *contact, const uint8_t slot)
{
    uint8_t mark = 0;

    if (slot == 1)
        mark = SLOT_MARK_1;
    else if (slot == 2)
        mark = SLOT_MARK_2;

    contact->info.dmr.slotMark = mark;
}

void cps_checkTones(channel_t *channel)
{
    fmInfo_t *fm = &channel->fm;

    if (!dcs_toneValid(fm->rxToneType, fm->rxTone)) {
        fm->rxToneType = TONE_CTCSS;
        fm->rxTone = 0;
    }

    if (!dcs_toneValid(fm->txToneType, fm->txTone)) {
        fm->txToneType = TONE_CTCSS;
        fm->txTone = 0;
    }
}

static bool sameStation(const contact_t *a, const contact_t *b)
{
    if ((a->mode == OPMODE_M17) != (b->mode == OPMODE_M17))
        return false;
    if (a->mode == OPMODE_M17)
        return memcmp(&a->info.m17, &b->info.m17, sizeof(a->info.m17)) == 0;

    return (a->info.dmr.id == b->info.dmr.id)
        && (a->info.dmr.contactType == b->info.dmr.contactType);
}

bool cps_matches(const struct cpsMatch *match, const char *name,
                 const contact_t *contact)
{
    const size_t length = strnlen(name, CPS_STR_SIZE);

    if (match->station != NULL)
        return (contact != NULL) && (length > 0)
            && sameStation(contact, match->station);

    const size_t wanted = strlen(match->text);
    if (wanted == 0)
        return length == 0;

    for (size_t i = 0; (i + wanted) <= length; i++) {
        if (strncasecmp(name + i, match->text, wanted) == 0)
            return true;
    }

    return false;
}

/*
 * Whether a slot holds what is looked for; one that cannot be read is unused.
 */
static bool slotMatches(const enum cpsTable table, const uint16_t pos,
                        const struct cpsMatch *match)
{
    union {
        contact_t contact;
        channel_t channel;
        bankHdr_t bank;
    } rec;

    memset(&rec, 0, sizeof(rec));
    switch (table) {
        case CPS_TABLE_CONTACTS:
            if (cps_readContact(&rec.contact, pos) < 0)
                rec.contact.name[0] = '\0';
            return cps_matches(match, rec.contact.name, &rec.contact);

        case CPS_TABLE_CHANNELS:
            if (cps_readChannel(&rec.channel, pos) < 0)
                rec.channel.name[0] = '\0';
            return cps_matches(match, rec.channel.name, NULL);

        default:
            if (cps_readBankHeader(&rec.bank, pos) < 0)
                rec.bank.name[0] = '\0';
            return cps_matches(match, rec.bank.name, NULL);
    }
}

int cps_findSlots(const enum cpsTable table, const struct cpsMatch *match,
                  uint16_t *pos, const uint16_t count,
                  const struct cpsSlots *slots)
{
    uint16_t end = slots->banks;

    if (table == CPS_TABLE_CONTACTS)
        end = slots->contacts;
    else if (table == CPS_TABLE_CHANNELS)
        end = slots->channels;

    for (uint16_t i = 0; (i < count) && (*pos < end); i++) {
        const uint16_t at = (*pos)++;

        if (slotMatches(table, at, match))
            return at;
    }

    return (*pos < end) ? -EAGAIN : -ENOENT;
}
