/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/cps_edit.h"
#include "core/scan_list.h"
#include "interfaces/cps_io.h"

#define HZ_PER_MHZ 1000000U ///< Hz in a MHz.
#define FREQ_DECIMALS 6     ///< Decimals of a frequency in MHz, to the Hz.
#define FREQ_DECIMALS_MIN 3 ///< Decimals always shown.
#define NUMBER_DIGITS 10    ///< Digits of a 32-bit number.
#define CHAR_FIRST ' '      ///< First printable ASCII character.
#define CHAR_LAST '~'       ///< Last printable ASCII character.

int cpsEdit_checkName(const char *name)
{
    const size_t len = strlen(name);
    bool blank = true;

    if (len > CPS_EDIT_NAME_MAX)
        return -ERANGE;

    for (size_t i = 0; i < len; i++) {
        if ((name[i] < CHAR_FIRST) || (name[i] > CHAR_LAST))
            return -EINVAL;
        if (name[i] != ' ')
            blank = false;
    }

    return blank ? -EINVAL : 0;
}

bool cpsEdit_inBands(const freq_t freq, const struct cpsBand *bands,
                     const size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if ((freq >= bands[i].min) && (freq <= bands[i].max))
            return true;
    }

    return false;
}

static int parseNumber(const char *text, uint32_t *value)
{
    const size_t len = strlen(text);
    uint64_t number = 0;

    if ((len == 0) || (len > NUMBER_DIGITS))
        return -EINVAL;

    for (size_t i = 0; i < len; i++) {
        if ((text[i] < '0') || (text[i] > '9'))
            return -EINVAL;
        number = (number * 10U) + (uint64_t)(text[i] - '0');
    }

    if (number > UINT32_MAX)
        return -ERANGE;

    *value = (uint32_t)number;
    return 0;
}

static int parseFreq(const char *text, uint32_t *value)
{
    uint64_t hz = 0;
    uint64_t scale = HZ_PER_MHZ;
    size_t digits = 0;
    bool point = false;

    for (const char *c = text; *c != '\0'; c++) {
        if ((*c == '.') && !point) {
            point = true;
            continue;
        }
        if ((*c < '0') || (*c > '9'))
            return -EINVAL;

        const uint64_t digit = (uint64_t)(*c - '0');
        if (point) {
            if (scale == 1U)
                return -EINVAL;
            scale /= 10U;
            hz += digit * scale;
        } else {
            hz = (hz * 10U) + (digit * HZ_PER_MHZ);
            if (hz > UINT32_MAX)
                return -ERANGE;
        }
        digits++;
    }

    if (digits == 0)
        return -EINVAL;
    if (hz > UINT32_MAX)
        return -ERANGE;

    *value = (uint32_t)hz;
    return 0;
}

int cpsEdit_parse(const struct cpsField *field, const char *text,
                  const struct cpsBand *bands, const size_t count,
                  uint32_t *value)
{
    uint32_t parsed;
    int ret;

    switch (field->type) {
        case CPS_FIELD_NUMBER:
            ret = parseNumber(text, &parsed);
            if ((ret == 0) && ((parsed < field->min) || (parsed > field->max)))
                ret = -ERANGE;
            break;

        case CPS_FIELD_FREQ:
            ret = parseFreq(text, &parsed);
            if ((ret == 0) && !cpsEdit_inBands(parsed, bands, count))
                ret = -ERANGE;
            break;

        default:
            ret = -EINVAL;
            break;
    }

    if (ret == 0)
        *value = parsed;

    return ret;
}

uint32_t cpsEdit_step(const struct cpsField *field, const uint32_t value,
                      const bool up)
{
    uint32_t min = field->min;
    uint32_t max = field->max;

    if (field->type == CPS_FIELD_ENUM)
        min = 0;
    else if (field->type == CPS_FIELD_TONE) {
        min = 0;
        max = CPS_EDIT_TONE_COUNT - 1;
    }

    if ((value < min) || (value > max))
        return min;
    if (up)
        return (value == max) ? min : (value + 1U);

    return (value == min) ? max : (value - 1U);
}

int cpsEdit_stepFreq(freq_t *freq, const uint32_t step, const bool up,
                     const struct cpsBand *bands, const size_t count)
{
    freq_t next = *freq;

    if (up && (next <= (UINT32_MAX - step)))
        next += step;
    else if (!up && (next >= step))
        next -= step;
    else
        return -ERANGE;

    if (!cpsEdit_inBands(next, bands, count))
        return -ERANGE;

    *freq = next;
    return 0;
}

static void formatFreq(const uint32_t hz, char *buf, const size_t size)
{
    char decimals[FREQ_DECIMALS + 1];

    snprintf(decimals, sizeof(decimals), "%06lu",
             (unsigned long)(hz % HZ_PER_MHZ));

    // Trailing zeros go, down to the decimals always shown
    for (size_t i = FREQ_DECIMALS; i > FREQ_DECIMALS_MIN; i--) {
        if (decimals[i - 1] != '0')
            break;
        decimals[i - 1] = '\0';
    }

    snprintf(buf, size, "%lu.%s", (unsigned long)(hz / HZ_PER_MHZ), decimals);
}

void cpsEdit_format(const struct cpsField *field, const uint32_t value,
                    char *buf, const size_t size)
{
    switch (field->type) {
        case CPS_FIELD_FREQ:
            formatFreq(value, buf, size);
            break;

        case CPS_FIELD_ENUM:
            snprintf(buf, size, "%s",
                     (value <= field->max) ? field->choices[value] : "?");
            break;

        case CPS_FIELD_TONE: {
            bool enabled;
            uint8_t type;
            uint8_t index;
            char name[DCS_TONE_NAME_SIZE];

            cpsEdit_toneSet(value, &enabled, &type, &index);
            if (enabled)
                dcs_toneName(type, index, name);
            snprintf(buf, size, "%s", enabled ? name : "Off");
            break;
        }

        default:
            snprintf(buf, size, "%lu", (unsigned long)value);
            break;
    }
}

uint32_t cpsEdit_toneValue(const bool enabled, const uint8_t type,
                           const uint8_t index)
{
    if (!enabled || !dcs_toneValid(type, index))
        return 0;

    uint32_t value = 1U + index;
    if (type != TONE_CTCSS)
        value += CTCSS_FREQ_NUM;
    if (type == TONE_DCS_INV)
        value += DCS_CODE_NUM;

    return value;
}

void cpsEdit_toneSet(const uint32_t value, bool *enabled, uint8_t *type,
                     uint8_t *index)
{
    *enabled = (value > 0U) && (value < CPS_EDIT_TONE_COUNT);
    *type = TONE_CTCSS;
    *index = 0;

    if (!*enabled)
        return;

    uint32_t rest = value - 1U;
    if (rest >= CTCSS_FREQ_NUM) {
        rest -= CTCSS_FREQ_NUM;
        *type = TONE_DCS;
        if (rest >= DCS_CODE_NUM) {
            rest -= DCS_CODE_NUM;
            *type = TONE_DCS_INV;
        }
    }

    *index = (uint8_t)rest;
}

int cpsEdit_listInsert(uint32_t *list, uint16_t *count, const size_t max,
                       const size_t at, const uint32_t value)
{
    if (*count >= max)
        return -ENOSPC;

    memmove(&list[at + 1], &list[at], (*count - at) * sizeof(*list));
    list[at] = value;
    *count += 1;
    return 0;
}

void cpsEdit_listRemove(uint32_t *list, uint16_t *count, const size_t at)
{
    memmove(&list[at], &list[at + 1], (*count - at - 1) * sizeof(*list));
    *count -= 1;
}

size_t cpsEdit_listMove(uint32_t *list, const uint16_t count, const size_t at,
                        const bool up)
{
    if ((up && (at == 0)) || (!up && ((at + 1) >= count)))
        return at;

    const size_t other = up ? (at - 1) : (at + 1);
    const uint32_t value = list[other];
    list[other] = list[at];
    list[at] = value;
    return other;
}

size_t cpsEdit_listDrop(uint32_t *list, uint16_t *count, const uint32_t value)
{
    size_t kept = 0;
    const size_t total = *count;

    for (size_t i = 0; i < total; i++) {
        if (list[i] != value)
            list[kept++] = list[i];
    }

    *count = (uint16_t)kept;
    return total - kept;
}

bool cpsEdit_used(const uint8_t kind, const uint16_t pos)
{
    switch (kind) {
        case CPS_KIND_CHANNEL: {
            channel_t ch;
            return (cps_readChannel(&ch, pos) == 0) && (ch.name[0] != '\0');
        }

        case CPS_KIND_CONTACT: {
            contact_t ct;
            return (cps_readContact(&ct, pos) == 0) && (ct.name[0] != '\0');
        }

        default: {
            bankHdr_t hdr;
            return (cps_readBankHeader(&hdr, pos) == 0)
                && (hdr.name[0] != '\0');
        }
    }
}

static uint16_t slotCount(const uint8_t kind)
{
    struct cpsSlots slots;

    if (cps_slots(&slots) < 0)
        return 0;

    switch (kind) {
        case CPS_KIND_CHANNEL:
            return slots.channels;
        case CPS_KIND_CONTACT:
            return slots.contacts;
        default:
            return slots.banks;
    }
}

uint16_t cpsEdit_end(const uint8_t kind, const uint16_t limit)
{
    uint16_t end = slotCount(kind);

    if (end > limit)
        end = limit;

    while ((end > 0) && !cpsEdit_used(kind, end - 1))
        end--;

    return end;
}

int cpsEdit_freeSlot(const uint8_t kind)
{
    static const uint8_t tables[] = {
        [CPS_KIND_CHANNEL] = CPS_TABLE_CHANNELS,
        [CPS_KIND_CONTACT] = CPS_TABLE_CONTACTS,
        [CPS_KIND_ZONE] = CPS_TABLE_BANKS,
    };
    const struct cpsMatch unused = { .station = NULL, .text = "" };
    uint16_t pos = 0;

    const int ret = cps_find((enum cpsTable)tables[kind], &unused, &pos,
                             UINT16_MAX);
    return (ret == -ENOENT) ? slotCount(kind) : ret;
}

int cpsEdit_readZone(const uint16_t pos, bankHdr_t *header, uint32_t *list,
                     const size_t max)
{
    int ret = cps_readBankHeader(header, pos);
    if (ret < 0)
        return (ret == -1) ? -ENOENT : ret;

    uint16_t count = 0;
    while ((count < header->ch_count) && (count < max)) {
        const int ch = cps_readBankData(pos, count);
        if (ch < 0)
            break;
        list[count++] = (uint32_t)ch;
    }

    header->ch_count = count;
    return 0;
}

/*
 * Take a deleted channel out of every zone that lists it.
 */
static int dropFromZones(const uint16_t channel)
{
    uint32_t *list = malloc(CPS_EDIT_ZONE_MAX * sizeof(*list));
    const uint16_t zones = slotCount(CPS_KIND_ZONE);
    int ret = 0;

    if (list == NULL)
        return -ENOMEM;

    for (uint16_t pos = 0; (ret == 0) && (pos < zones); pos++) {
        bankHdr_t header;

        if ((cpsEdit_readZone(pos, &header, list, CPS_EDIT_ZONE_MAX) < 0)
            || (header.name[0] == '\0'))
            continue;
        uint16_t count = header.ch_count;
        if (cpsEdit_listDrop(list, &count, channel) > 0) {
            header.ch_count = count;
            ret = cps_writeBank(&header, list, pos);
        }
    }

    free(list);
    return ret;
}

int cpsEdit_delete(const uint8_t kind, const uint16_t pos)
{
    int ret;

    switch (kind) {
        case CPS_KIND_CHANNEL: {
            channel_t ch;
            memset(&ch, 0, sizeof(ch));
            ret = cps_writeChannel(ch, pos);
            if (ret == 0)
                ret = dropFromZones(pos);
            if (ret == 0)
                ret = scanList_dropChannel(pos);
            break;
        }

        case CPS_KIND_CONTACT: {
            contact_t ct;
            memset(&ct, 0, sizeof(ct));
            ret = cps_writeContact(ct, pos);
            break;
        }

        default: {
            bankHdr_t hdr;
            memset(&hdr, 0, sizeof(hdr));
            ret = cps_writeBank(&hdr, NULL, pos);
            break;
        }
    }

    return ret;
}

const char *cpsEdit_errorText(const int err)
{
    switch (err) {
        case -ERANGE:
            return "Out of range";
        case -EINVAL:
            return "Invalid value";
        case -ENOSPC:
            return "Codeplug full";
        case -ENOTSUP:
            return "Not stored";
        case -EBUSY:
            return "Codeplug busy";
        case -ENOMEM:
            return "No memory";
        default:
            return "Write failed";
    }
}
