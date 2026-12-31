/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "core/channel_text.h"
#include "core/dcs.h"
#include "core/settings.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#define NUMBER_MAX 15 ///< Characters of a number value.

enum chField {
    F_NAME = 0,
    F_MODE,
    F_RX_HZ,
    F_TX_HZ,
    F_BANDWIDTH,
    F_POWER,
    F_RX_ONLY,
    F_RX_TONE,
    F_TX_TONE,
    F_RX_CC,
    F_TX_CC,
    F_TIMESLOT,
    F_RX_CAN,
    F_TX_CAN,
    F_CONTACT,
    F_SCAN_LIST,
    F_GROUP_LIST,
    F_DESCR,
    F_RX_RAN,
    F_TX_RAN,
    F_COUNT,
};

static const char *const fieldNames[F_COUNT] = {
    [F_NAME] = "name",
    [F_MODE] = "mode",
    [F_RX_HZ] = "rx_hz",
    [F_TX_HZ] = "tx_hz",
    [F_BANDWIDTH] = "bandwidth_khz",
    [F_POWER] = "power_mw",
    [F_RX_ONLY] = "rx_only",
    [F_RX_TONE] = "rx_tone",
    [F_TX_TONE] = "tx_tone",
    [F_RX_CC] = "rx_cc",
    [F_TX_CC] = "tx_cc",
    [F_TIMESLOT] = "timeslot",
    [F_RX_CAN] = "rx_can",
    [F_TX_CAN] = "tx_can",
    [F_CONTACT] = "contact",
    [F_SCAN_LIST] = "scan_list",
    [F_GROUP_LIST] = "group_list",
    [F_DESCR] = "descr",
    [F_RX_RAN] = "rx_ran",
    [F_TX_RAN] = "tx_ran",
};

/// Names of enum opmode, by value.
static const char *const modeNames[] = {
    [OPMODE_NONE] = "none",   [OPMODE_FM] = "fm",
    [OPMODE_DMR] = "dmr",     [OPMODE_M17] = "m17",
    [OPMODE_RTTY] = "rtty",   [OPMODE_POCSAG] = "pocsag",
    [OPMODE_OOK] = "ook",     [OPMODE_APRS] = "aprs",
    [OPMODE_CW] = "cw",       [OPMODE_SSTV] = "sstv",
    [OPMODE_DMR2] = "dmr2",   [OPMODE_YSF] = "ysf",
    [OPMODE_SCOPE] = "scope", [OPMODE_SONDE] = "sonde",
    [OPMODE_NXDN] = "nxdn",   [OPMODE_DSTAR] = "dstar",
    [OPMODE_P25] = "p25",
};

size_t chtext_count(void)
{
    return F_COUNT;
}

const char *chtext_name(const size_t field)
{
    return fieldNames[field];
}

size_t chtext_find(const char *name, const size_t len)
{
    for (size_t i = 0; i < F_COUNT; i++) {
        if ((strncmp(fieldNames[i], name, len) == 0)
            && (fieldNames[i][len] == '\0'))
            return i;
    }

    return F_COUNT;
}

const char *chtext_modeName(const uint8_t mode)
{
    if ((mode >= ARRAY_SIZE(modeNames)) || (modeNames[mode] == NULL))
        return "";

    return modeNames[mode];
}

static bool isDmr(const channel_t *ch)
{
    return (ch->mode == OPMODE_DMR) || (ch->mode == OPMODE_DMR2);
}

/*
 * "off", a CTCSS tone in Hz with one decimal, or a DCS code. A tone out of
 * its table, left by another mode in the same bytes, is off: no reader would
 * take it.
 */
static void formatTone(char *buf, const bool on, const uint8_t type,
                       const uint8_t index)
{
    if (!on || !dcs_toneValid(type, index)) {
        strcpy(buf, "off");
    } else if (type == TONE_CTCSS) {
        const uint16_t tone = ctcss_tone[index];
        snprintf(buf, CHTEXT_VALUE_MAX, "%u.%u", tone / 10U, tone % 10U);
    } else {
        snprintf(buf, CHTEXT_VALUE_MAX, "D%03o%c", dcs_codes[index],
                 (type == TONE_DCS_INV) ? 'I' : 'N');
    }
}

/*
 * A frequency in Hz; nothing for none, which a reader refuses.
 */
static void formatFrequency(char *buf, const freq_t frequency)
{
    if (frequency != 0)
        snprintf(buf, CHTEXT_VALUE_MAX, "%lu", (unsigned long)frequency);
}

/*
 * Up to the first byte that is not printable ASCII: a name read from the
 * codeplug may hold anything.
 */
static void formatText(char *buf, const char *text)
{
    size_t len = 0;

    while ((len < (CPS_STR_SIZE - 1)) && (len < (CHTEXT_VALUE_MAX - 1))
           && (text[len] >= ' ') && (text[len] <= '~')) {
        buf[len] = text[len];
        len++;
    }
    buf[len] = '\0';
}

void chtext_format(const channel_t *ch, const size_t field, char *buf)
{
    const bool fm = (ch->mode == OPMODE_FM);
    const bool dmr = isDmr(ch);
    const bool m17 = (ch->mode == OPMODE_M17);
    const bool nxdn = (ch->mode == OPMODE_NXDN);

    buf[0] = '\0';
    switch (field) {
        case F_NAME:
            formatText(buf, ch->name);
            break;
        case F_MODE:
            strcpy(buf, chtext_modeName(ch->mode));
            break;
        case F_RX_HZ:
            formatFrequency(buf, ch->rx_frequency);
            break;
        case F_TX_HZ:
            formatFrequency(buf, ch->tx_frequency);
            break;
        case F_BANDWIDTH:
            strcpy(buf, (ch->bandwidth == BW_25) ? "25" : "12.5");
            break;
        case F_POWER:
            snprintf(buf, CHTEXT_VALUE_MAX, "%lu", (unsigned long)ch->power);
            break;
        case F_RX_ONLY:
            strcpy(buf, ch->rx_only ? "1" : "0");
            break;
        case F_RX_TONE:
            if (fm)
                formatTone(buf, ch->fm.rxToneEn, ch->fm.rxToneType,
                           ch->fm.rxTone);
            break;
        case F_TX_TONE:
            if (fm)
                formatTone(buf, ch->fm.txToneEn, ch->fm.txToneType,
                           ch->fm.txTone);
            break;
        case F_RX_CC:
            if (dmr)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->dmr.rxColorCode);
            break;
        case F_TX_CC:
            if (dmr)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->dmr.txColorCode);
            break;
        case F_TIMESLOT:
            // A VFO switched to DMR holds 0 until a slot is chosen: slot 1,
            // as dmrCall_slot() has it
            if (dmr)
                strcpy(buf, (ch->dmr.dmr_timeslot == 2) ? "2" : "1");
            break;
        case F_RX_CAN:
            if (m17)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->m17.rxCan);
            break;
        case F_TX_CAN:
            if (m17)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->m17.txCan);
            break;
        case F_CONTACT:
            if (dmr)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->dmr.contact_index);
            else if (m17)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->m17.contact_index);
            else if (nxdn)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->nxdn.contact_index);
            break;
        case F_RX_RAN:
            if (nxdn)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->nxdn.rxRan & NXDN_RAN_MAX);
            break;
        case F_TX_RAN:
            if (nxdn)
                snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->nxdn.txRan & NXDN_RAN_MAX);
            break;
        case F_SCAN_LIST:
            snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->scanList_index);
            break;
        case F_GROUP_LIST:
            snprintf(buf, CHTEXT_VALUE_MAX, "%u", ch->groupList_index);
            break;
        default:
            formatText(buf, ch->descr);
            break;
    }
}

/*
 * A whole unsigned number from min to max.
 */
static int parseNumber(const char *value, const size_t len, const uint32_t min,
                       const uint32_t max, uint32_t *out)
{
    uint64_t v = 0;

    if ((len == 0) || (len > NUMBER_MAX))
        return -EINVAL;
    for (size_t i = 0; i < len; i++) {
        if (!isdigit((unsigned char)value[i]))
            return -EINVAL;
        v = (v * 10U) + (uint64_t)(value[i] - '0');
    }
    if ((v < min) || (v > max))
        return -ERANGE;

    *out = (uint32_t)v;
    return 0;
}

static int parseText(char *field, const char *value, const size_t len)
{
    if (len >= CPS_STR_SIZE)
        return -ERANGE;
    for (size_t i = 0; i < len; i++) {
        if ((value[i] < ' ') || (value[i] > '~'))
            return -EINVAL;
    }

    memset(field, 0, CPS_STR_SIZE);
    memcpy(field, value, len);
    return 0;
}

/*
 * Keywords in any case: "FM" is "fm", "Off" is "off".
 */
static bool equals(const char *value, const size_t len, const char *word)
{
    return (strlen(word) == len) && (strncasecmp(value, word, len) == 0);
}

/*
 * A tone: "off", Hz of a CTCSS tone of the table, or "Dnnn" (octal) with N
 * or I. Sets on, type and index.
 */
static int parseTone(const char *value, const size_t len, uint8_t *on,
                     uint8_t *type, uint8_t *index)
{
    if (equals(value, len, "off")) {
        *on = 0;
        return 0;
    }

    if ((len == 5) && ((value[0] == 'D') || (value[0] == 'd'))) {
        uint32_t code = 0;
        for (size_t i = 1; i < 4; i++) {
            if ((value[i] < '0') || (value[i] > '7'))
                return -EINVAL;
            code = (code * 8U) + (uint32_t)(value[i] - '0');
        }
        const char pol = (char)toupper((unsigned char)value[4]);
        if ((pol != 'N') && (pol != 'I'))
            return -EINVAL;
        for (uint8_t i = 0; i < DCS_CODE_NUM; i++) {
            if (dcs_codes[i] == code) {
                *on = 1;
                *type = (pol == 'I') ? TONE_DCS_INV : TONE_DCS;
                *index = i;
                return 0;
            }
        }
        return -ERANGE;
    }

    // Tenths of a Hz: "88.5" is 885, "100" is 1000
    uint32_t tenths = 0;
    bool point = false;
    size_t decimals = 0;
    for (size_t i = 0; i < len; i++) {
        if ((value[i] == '.') && !point) {
            point = true;
        } else if (isdigit((unsigned char)value[i]) && (decimals < 1)
                   && (tenths < 100000U)) {
            tenths = (tenths * 10U) + (uint32_t)(value[i] - '0');
            if (point)
                decimals++;
        } else {
            return -EINVAL;
        }
    }
    if (decimals == 0)
        tenths *= 10U;

    for (uint8_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        if (ctcss_tone[i] == tenths) {
            *on = 1;
            *type = TONE_CTCSS;
            *index = i;
            return 0;
        }
    }

    return -ERANGE;
}

static int parseTones(channel_t *ch, const bool rx, const char *value,
                      const size_t len)
{
    uint8_t on = rx ? ch->fm.rxToneEn : ch->fm.txToneEn;
    uint8_t type = rx ? ch->fm.rxToneType : ch->fm.txToneType;
    uint8_t index = rx ? ch->fm.rxTone : ch->fm.txTone;
    const int ret = parseTone(value, len, &on, &type, &index);

    if (ret < 0)
        return ret;

    // Bitfields have no address: parsed into bytes, then stored
    if (rx) {
        ch->fm.rxToneEn = on;
        ch->fm.rxToneType = type;
        ch->fm.rxTone = index;
    } else {
        ch->fm.txToneEn = on;
        ch->fm.txToneType = type;
        ch->fm.txTone = index;
    }

    return 0;
}

static int parseMode(channel_t *ch, const char *value, const size_t len)
{
    for (size_t i = 0; i < ARRAY_SIZE(modeNames); i++) {
        if ((modeNames[i] != NULL) && equals(value, len, modeNames[i])) {
            if (ch->mode != i) {
                // The mode's block means something else in another mode
                memset(&ch->fm, 0, sizeof(ch->m17));
                if ((i == OPMODE_DMR) || (i == OPMODE_DMR2))
                    ch->dmr.dmr_timeslot = 1;
                ch->mode = (uint8_t)i;
            }
            return 0;
        }
    }

    return -EINVAL;
}

/*
 * The fields of the mode's own block are kept only for that mode: they
 * share their bytes with the other modes' fields.
 */
static bool usedByMode(const channel_t *ch, const size_t field)
{
    switch (field) {
        case F_RX_TONE:
        case F_TX_TONE:
            return ch->mode == OPMODE_FM;
        case F_RX_CC:
        case F_TX_CC:
        case F_TIMESLOT:
            return isDmr(ch);
        case F_RX_CAN:
        case F_TX_CAN:
            return ch->mode == OPMODE_M17;
        case F_CONTACT:
            return isDmr(ch) || (ch->mode == OPMODE_M17)
                || (ch->mode == OPMODE_NXDN);
        case F_RX_RAN:
        case F_TX_RAN:
            return ch->mode == OPMODE_NXDN;
        default:
            return true;
    }
}

int chtext_parse(channel_t *ch, const size_t field, const char *value,
                 const size_t len)
{
    uint32_t v;
    int ret = 0;

    if ((len == 0) || !usedByMode(ch, field))
        return 0;

    switch (field) {
        case F_NAME:
            return parseText(ch->name, value, len);
        case F_DESCR:
            return parseText(ch->descr, value, len);
        case F_MODE:
            return parseMode(ch, value, len);
        case F_BANDWIDTH:
            if (equals(value, len, "12.5"))
                ch->bandwidth = BW_12_5;
            else if (equals(value, len, "25"))
                ch->bandwidth = BW_25;
            else
                return -EINVAL;
            return 0;
        case F_RX_TONE:
        case F_TX_TONE:
            return parseTones(ch, field == F_RX_TONE, value, len);
        default:
            break;
    }

    // The other fields are numbers
    static const uint32_t limits[F_COUNT][2] = {
        [F_RX_HZ] = { 1, UINT32_MAX },
        [F_TX_HZ] = { 1, UINT32_MAX },
        [F_POWER] = { 0, UINT32_MAX },
        [F_RX_ONLY] = { 0, 1 },
        [F_RX_CC] = { 0, 15 },
        [F_TX_CC] = { 0, 15 },
        [F_TIMESLOT] = { 1, 2 },
        [F_RX_CAN] = { 0, 15 },
        [F_TX_CAN] = { 0, 15 },
        [F_CONTACT] = { 0, UINT16_MAX },
        [F_SCAN_LIST] = { 0, UINT8_MAX },
        [F_GROUP_LIST] = { 0, UINT8_MAX },
        [F_RX_RAN] = { 0, NXDN_RAN_MAX },
        [F_TX_RAN] = { 0, NXDN_RAN_MAX },
    };
    ret = parseNumber(value, len, limits[field][0], limits[field][1], &v);
    if (ret < 0)
        return ret;

    switch (field) {
        case F_RX_HZ:
            ch->rx_frequency = v;
            break;
        case F_TX_HZ:
            ch->tx_frequency = v;
            break;
        case F_POWER:
            ch->power = v;
            break;
        case F_RX_ONLY:
            ch->rx_only = v;
            break;
        case F_RX_CC:
            ch->dmr.rxColorCode = v;
            break;
        case F_TX_CC:
            ch->dmr.txColorCode = v;
            break;
        case F_TIMESLOT:
            ch->dmr.dmr_timeslot = (uint8_t)v;
            break;
        case F_RX_CAN:
            ch->m17.rxCan = v;
            break;
        case F_TX_CAN:
            ch->m17.txCan = v;
            break;
        case F_RX_RAN:
            ch->nxdn.rxRan = (uint8_t)v;
            break;
        case F_TX_RAN:
            ch->nxdn.txRan = (uint8_t)v;
            break;
        case F_CONTACT:
            if (ch->mode == OPMODE_M17)
                ch->m17.contact_index = (uint16_t)v;
            else if (ch->mode == OPMODE_NXDN)
                ch->nxdn.contact_index = (uint16_t)v;
            else
                ch->dmr.contact_index = (uint16_t)v;
            break;
        case F_SCAN_LIST:
            ch->scanList_index = (uint8_t)v;
            break;
        default:
            ch->groupList_index = (uint8_t)v;
            break;
    }

    return 0;
}
