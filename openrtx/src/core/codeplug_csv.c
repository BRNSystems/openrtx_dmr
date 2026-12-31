/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "core/channel_text.h"
#include "core/codeplug_csv.h"
#include "core/config_file.h"
#include "core/crc.h"
#include "core/csv.h"
#include "core/log.h"
#include "core/utils.h"
#include "interfaces/cps_io.h"
#include "rtx/rtx.h"

#define TMP_PATH "/config/csv.tmp" ///< Written, then renamed.
#define COLUMNS_MAX 24             ///< Columns of a file read.
#define M17_ADDRESS_BYTES 6        ///< Bytes of an M17 address.

/**
 * The files, in the order they are imported.
 */
enum kind {
    KIND_CONTACTS = 0,
    KIND_CHANNELS,
    KIND_ZONES,
    KIND_COUNT,
};

static const enum cpsTable tables[KIND_COUNT] = {
    [KIND_CONTACTS] = CPS_TABLE_CONTACTS,
    [KIND_CHANNELS] = CPS_TABLE_CHANNELS,
    [KIND_ZONES] = CPS_TABLE_BANKS,
};

static const char *const paths[KIND_COUNT] = {
    [KIND_CONTACTS] = CODEPLUG_CSV_CONTACTS,
    [KIND_CHANNELS] = CODEPLUG_CSV_CHANNELS,
    [KIND_ZONES] = CODEPLUG_CSV_ZONES,
};

static const char *const names[KIND_COUNT] = {
    [KIND_CONTACTS] = "contacts.csv",
    [KIND_CHANNELS] = "channels.csv",
    [KIND_ZONES] = "zones.csv",
};

/// Contact columns after "number".
enum contactColumn {
    CC_NAME = 0,
    CC_MODE,
    CC_DMR_ID,
    CC_CALL_TYPE,
    CC_RX_TONE,
    CC_M17_ADDRESS,
    CC_TIMESLOT,
    CC_COUNT,
};

static const char *const contactColumns[CC_COUNT] = {
    [CC_NAME] = "name",         [CC_MODE] = "mode",
    [CC_DMR_ID] = "dmr_id",     [CC_CALL_TYPE] = "call_type",
    [CC_RX_TONE] = "rx_tone",   [CC_M17_ADDRESS] = "m17_address",
    [CC_TIMESLOT] = "timeslot",
};

/// Values of the timeslot column, by cps_contactSlot().
static const char *const contactSlots[] = { "channel", "1", "2" };

static const char *const callTypes[] = { "group", "private", "all" };

/// Zone columns after "number".
enum zoneColumn {
    ZC_NAME = 0,
    ZC_CHANNELS,
    ZC_COUNT,
};

static const char *const zoneColumns[ZC_COUNT] = {
    [ZC_NAME] = "name",
    [ZC_CHANNELS] = "channels",
};

static const char readme[] =
    "OpenRTX configuration files\n"
    "===========================\n"
    "\n"
    "settings.ini  every setting, with comments: see the top of the file.\n"
    "channels.csv  the channels; contacts.csv the contacts; zones.csv the\n"
    "              zones. Open them in a spreadsheet or a text editor.\n"
    "\n"
    "The radio writes these files when USB Files starts, and reads back\n"
    "the ones the PC changed when USB Files ends. From a PC without USB\n"
    "Files: rtxctl.py config export, get, put, then config import.\n"
    "\n"
    "CSV rules: the first row names the columns, in any order; a column\n"
    "the radio does not know is ignored. A field with a comma or a quote\n"
    "goes in \"quotes\", a quote inside doubled. An empty field keeps what\n"
    "the record holds. 'number' is the record's number on the radio, from\n"
    "1. With the setting csv_merge = 0 (the default), a channel or contact\n"
    "whose row is removed is deleted on the radio; with 1 rows only add or\n"
    "change. If any row is refused, no missing rows are deleted. Refused\n"
    "rows are logged in /log/current.txt; the others still apply.\n"
    "\n"
    "channels.csv\n"
    "  name, descr     text, up to 31 characters; a new channel needs a name\n"
    "  mode            fm, dmr, m17, ysf, rtty, pocsag, ook, aprs, cw, sstv\n"
    "  rx_hz, tx_hz    frequency in Hz, e.g. 145500000\n"
    "  bandwidth_khz   12.5 or 25\n"
    "  power_mw        TX power in mW\n"
    "  rx_only         1: never transmit\n"
    "  rx_tone, tx_tone (FM) off, a CTCSS tone in Hz (88.5) or a DCS code\n"
    "                  (D023N, D023I inverted)\n"
    "  rx_cc, tx_cc    (DMR) colour code 0-15; timeslot 1 or 2\n"
    "  rx_can, tx_can  (M17) channel access number 0-15\n"
    "  contact         (DMR, M17) contact number, from 0; M17: 0 is none\n"
    "  scan_list, group_list  scan list and RX group numbers, 0 none\n"
    "\n"
    "contacts.csv\n"
    "  name            text, up to 31 characters\n"
    "  mode            dmr or m17\n"
    "  dmr_id          (DMR) talkgroup or radio ID\n"
    "  call_type       (DMR) group, private or all\n"
    "  rx_tone         (DMR) 1: beep when this contact calls\n"
    "  m17_address     (M17) the encoded address, 12 hex digits\n"
    "  timeslot        (DMR) 1 or 2: called in this one; channel: in that of\n"
    "                  the channel\n"
    "\n"
    "zones.csv\n"
    "  name            text, up to 31 characters\n"
    "  channels        channel numbers separated by spaces, e.g. 1 2 5 7\n"
    "  A packed codeplug can append the next channel, contact or zone.\n"
    "  Zone channel numbers must refer to existing channel slots.\n";

/*
 * Export
 */

/**
 * Where an export goes: the first pass only sums up the content, so that
 * an unchanged file is not written again.
 */
struct sink {
    struct fsFile *file;    ///< The temporary file, NULL while summing.
    struct textStamp stamp; ///< Size and CRC of what went out.
    int ret;                ///< First error.
    char line[CODEPLUG_CSV_LINE_MAX];
    char list[CODEPLUG_CSV_LINE_MAX - (2 * CPS_STR_SIZE)]; ///< Of a zone.
};

static void out(struct sink *sk, const char *text)
{
    const size_t len = strlen(text);

    sk->stamp.crc = crc_ccittUpdate(sk->stamp.crc, text, len);
    sk->stamp.size += (int32_t)len;
    if ((sk->file != NULL) && (sk->ret == 0))
        sk->ret = textFile_put(sk->file, text);
}

static void endLine(struct sink *sk)
{
    out(sk, sk->line);
    out(sk, "\n");
    sk->line[0] = '\0';
}

static void appendNumber(struct sink *sk, const unsigned long n)
{
    char num[12];

    snprintf(num, sizeof(num), "%lu", n);
    csv_append(sk->line, sizeof(sk->line), num);
}

static void writeChannels(struct sink *sk, const uint16_t slots)
{
    char value[CHTEXT_VALUE_MAX];

    csv_append(sk->line, sizeof(sk->line), "number");
    for (size_t f = 0; f < chtext_count(); f++)
        csv_append(sk->line, sizeof(sk->line), chtext_name(f));
    endLine(sk);

    for (uint16_t pos = 0; pos < slots; pos++) {
        channel_t ch;
        if ((cps_readChannel(&ch, pos) < 0) || (ch.name[0] == '\0'))
            continue;

        appendNumber(sk, pos + 1UL);
        for (size_t f = 0; f < chtext_count(); f++) {
            chtext_format(&ch, f, value);
            csv_append(sk->line, sizeof(sk->line), value);
        }
        endLine(sk);
    }
}

static void writeContacts(struct sink *sk, const uint16_t slots)
{
    for (size_t c = 0; c < CC_COUNT; c++) {
        if (c == 0)
            csv_append(sk->line, sizeof(sk->line), "number");
        csv_append(sk->line, sizeof(sk->line), contactColumns[c]);
    }
    endLine(sk);

    for (uint16_t pos = 0; pos < slots; pos++) {
        contact_t ct;
        char name[CPS_STR_SIZE + 1];
        char hex[(2 * M17_ADDRESS_BYTES) + 1] = "";

        if ((cps_readContact(&ct, pos) < 0) || (ct.name[0] == '\0'))
            continue;

        const bool m17 = (ct.mode == OPMODE_M17);
        memcpy(name, ct.name, CPS_STR_SIZE);
        name[CPS_STR_SIZE] = '\0';
        appendNumber(sk, pos + 1UL);
        csv_append(sk->line, sizeof(sk->line), name);
        csv_append(sk->line, sizeof(sk->line), m17 ? "m17" : "dmr");
        if (m17) {
            for (size_t i = 0; i < M17_ADDRESS_BYTES; i++)
                snprintf(hex + (2 * i), 3, "%02x", ct.info.m17.address[i]);
            csv_append(sk->line, sizeof(sk->line), "");
            csv_append(sk->line, sizeof(sk->line), "");
            csv_append(sk->line, sizeof(sk->line), "");
            csv_append(sk->line, sizeof(sk->line), hex);
            csv_append(sk->line, sizeof(sk->line), "");
        } else {
            const uint8_t type = ct.info.dmr.contactType;
            appendNumber(sk, ct.info.dmr.id);
            csv_append(sk->line, sizeof(sk->line),
                       (type < ARRAY_SIZE(callTypes)) ? callTypes[type] : "");
            csv_append(sk->line, sizeof(sk->line),
                       ct.info.dmr.rx_tone ? "1" : "0");
            csv_append(sk->line, sizeof(sk->line), "");
            csv_append(sk->line, sizeof(sk->line),
                       contactSlots[cps_contactSlot(&ct)]);
        }
        endLine(sk);
    }
}

static void writeZones(struct sink *sk, const uint16_t slots)
{
    csv_append(sk->line, sizeof(sk->line), "number");
    csv_append(sk->line, sizeof(sk->line), zoneColumns[ZC_NAME]);
    csv_append(sk->line, sizeof(sk->line), zoneColumns[ZC_CHANNELS]);
    endLine(sk);

    for (uint16_t pos = 0; pos < slots; pos++) {
        bankHdr_t hdr;
        char name[CPS_STR_SIZE + 1];
        size_t len = 0;

        if ((cps_readBankHeader(&hdr, pos) < 0) || (hdr.name[0] == '\0'))
            continue;

        sk->list[0] = '\0';
        for (uint16_t i = 0; i < hdr.ch_count; i++) {
            const int ch = cps_readBankData(pos, i);
            if ((ch < 0) || ((len + 8) >= sizeof(sk->list)))
                break;
            len += (size_t)snprintf(sk->list + len, sizeof(sk->list) - len,
                                    "%s%d", (len > 0) ? " " : "", ch + 1);
        }

        memcpy(name, hdr.name, CPS_STR_SIZE);
        name[CPS_STR_SIZE] = '\0';
        appendNumber(sk, pos + 1UL);
        csv_append(sk->line, sizeof(sk->line), name);
        csv_append(sk->line, sizeof(sk->line), sk->list);
        endLine(sk);
    }
}

static void writeKind(struct sink *sk, const enum kind kind,
                      const struct cpsSlots *slots)
{
    switch (kind) {
        case KIND_CONTACTS:
            writeContacts(sk, slots->contacts);
            break;
        case KIND_CHANNELS:
            writeChannels(sk, slots->channels);
            break;
        case KIND_ZONES:
            writeZones(sk, slots->banks);
            break;
        default:
            out(sk, readme);
            break;
    }
}

/*
 * Sum the file up, and write it only if that differs from what is there.
 * KIND_COUNT is README.txt.
 */
static int exportKind(struct sink *sk, const enum kind kind,
                      const struct cpsSlots *slots)
{
    const char *path = (kind == KIND_COUNT) ? CODEPLUG_CSV_README : paths[kind];

    memset(&sk->stamp, 0, sizeof(sk->stamp));
    sk->file = NULL;
    sk->ret = 0;
    sk->line[0] = '\0';
    writeKind(sk, kind, slots);

    const struct textStamp now = textFile_stamp(path);
    if (textFile_sameStamp(&now, &sk->stamp))
        return 0;

    int ret = textFile_create(&sk->file, CONFIG_DIR, TMP_PATH);
    if (ret < 0)
        return ret;

    memset(&sk->stamp, 0, sizeof(sk->stamp));
    sk->line[0] = '\0';
    writeKind(sk, kind, slots);
    ret = textFile_commit(sk->file, TMP_PATH, path, sk->ret);
    sk->file = NULL;

    return ret;
}

int codeplugCsv_export(void)
{
    struct cpsSlots slots;

    if (!fs_isMounted())
        return -ENODEV;

    int ret = cps_slots(&slots);
    if (ret < 0)
        return ret;

    struct sink *sk = malloc(sizeof(struct sink));
    if (sk == NULL)
        return -ENOMEM;

    for (int kind = 0; (kind <= KIND_COUNT) && (ret == 0); kind++)
        ret = exportKind(sk, (enum kind)kind, &slots);

    free(sk);
    return ret;
}

/*
 * Import
 */

/**
 * The state of an import of one file, on the heap.
 */
struct importer {
    struct textReport report;  ///< Of this file.
    uint8_t *seen;             ///< Bit per slot: in the file.
    uint32_t *zone;            ///< Channels of a zone.
    uint32_t *zoneOld;         ///< Channels it had.
    char *fields[COLUMNS_MAX]; ///< Fields of the line.
    uint16_t slots;            ///< Slots of this kind.
    uint16_t channelSlots;     ///< Channel slots available to zones.
    uint8_t kind;              ///< enum kind.
    uint8_t columns;           ///< Columns of the header, 0 before it.
    int8_t map[COLUMNS_MAX];   ///< Column to field, -1: number, -2: none.
    char line[CODEPLUG_CSV_LINE_MAX];
};

static size_t columnCount(const uint8_t kind)
{
    switch (kind) {
        case KIND_CONTACTS:
            return CC_COUNT;
        case KIND_CHANNELS:
            return chtext_count();
        default:
            return ZC_COUNT;
    }
}

static const char *columnName(const uint8_t kind, const size_t col)
{
    switch (kind) {
        case KIND_CONTACTS:
            return contactColumns[col];
        case KIND_CHANNELS:
            return chtext_name(col);
        default:
            return zoneColumns[col];
    }
}

/*
 * Keywords and column names in any case.
 */
static bool equals(const char *text, const char *word)
{
    return strcasecmp(text, word) == 0;
}

static int parseHeader(struct importer *im, const int count)
{
    bool number = false;

    for (int i = 0; i < count; i++) {
        im->map[i] = -2;
        if (equals(im->fields[i], "number")) {
            im->map[i] = -1;
            number = true;
            continue;
        }
        for (size_t c = 0; c < columnCount(im->kind); c++) {
            if (equals(im->fields[i], columnName(im->kind, c)))
                im->map[i] = (int8_t)c;
        }
    }

    if (!number)
        return -EINVAL;

    im->columns = (uint8_t)count;
    return 1;
}

static int parseUnsigned(const char *text, const uint32_t max, uint32_t *out)
{
    uint64_t v = 0;

    if (text[0] == '\0')
        return -EINVAL;
    for (const char *p = text; *p != '\0'; p++) {
        if (!isdigit((unsigned char)*p) || (v > max))
            return -EINVAL;
        v = (v * 10U) + (uint64_t)(*p - '0');
    }
    if (v > max)
        return -ERANGE;

    *out = (uint32_t)v;
    return 0;
}

static int setName(char *name, const char *text)
{
    const size_t len = strlen(text);

    if (len >= CPS_STR_SIZE)
        return -ERANGE;
    memset(name, 0, CPS_STR_SIZE);
    memcpy(name, text, len);
    return 0;
}

static int contactField(contact_t *ct, const int col, const char *text)
{
    uint32_t v;
    int ret = 0;

    switch (col) {
        case CC_NAME:
            return setName(ct->name, text);
        case CC_MODE:
            if (equals(text, "dmr"))
                ct->mode = OPMODE_DMR;
            else if (equals(text, "m17"))
                ct->mode = OPMODE_M17;
            else
                return -EINVAL;
            return 0;
        case CC_DMR_ID:
            ret = parseUnsigned(text, 0xFFFFFFU, &v);
            if (ret == 0)
                ct->info.dmr.id = v;
            return ret;
        case CC_CALL_TYPE:
            for (size_t i = 0; i < ARRAY_SIZE(callTypes); i++) {
                if (equals(text, callTypes[i])) {
                    ct->info.dmr.contactType = (uint8_t)i;
                    return 0;
                }
            }
            return -EINVAL;
        case CC_RX_TONE:
            ret = parseUnsigned(text, 1, &v);
            if (ret == 0)
                ct->info.dmr.rx_tone = (uint8_t)v;
            return ret;
        case CC_TIMESLOT:
            for (size_t i = 0; i < ARRAY_SIZE(contactSlots); i++) {
                if (equals(text, contactSlots[i])) {
                    cps_setContactSlot(ct, (uint8_t)i);
                    return 0;
                }
            }
            return -EINVAL;
        default:
            break;
    }

    // M17 address: 12 hex digits
    if (strlen(text) != (2 * M17_ADDRESS_BYTES))
        return -EINVAL;
    for (size_t i = 0; i < (2 * M17_ADDRESS_BYTES); i++) {
        if (!isxdigit((unsigned char)text[i]))
            return -EINVAL;
    }
    for (size_t i = 0; i < M17_ADDRESS_BYTES; i++) {
        char byte[3] = { text[2 * i], text[(2 * i) + 1], '\0' };
        char *end;
        ct->info.m17.address[i] = (uint8_t)strtoul(byte, &end, 16);
        if (*end != '\0')
            return -EINVAL;
    }
    return 0;
}

/*
 * The fields of the line over a record; skipped columns and empty fields
 * leave it as it is. The DMR and M17 columns only apply in their mode.
 */
static int applyFields(struct importer *im, const int count, void *record)
{
    // The mode first: it decides which columns apply
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; (i < count) && (i < im->columns); i++) {
            const int col = im->map[i];
            const char *text = im->fields[i];
            const bool modeCol = (im->kind == KIND_CONTACTS) ?
                                     (col == CC_MODE) :
                                     ((im->kind == KIND_CHANNELS)
                                      && (col == (int)chtext_find("mode", 4)));
            if ((col < 0) || (text[0] == '\0') || (modeCol != (pass == 0)))
                continue;

            int ret;
            if (im->kind == KIND_CHANNELS) {
                ret = chtext_parse(record, (size_t)col, text, strlen(text));
            } else {
                contact_t *ct = record;
                const bool dmrCol = (col == CC_DMR_ID) || (col == CC_CALL_TYPE)
                                 || (col == CC_RX_TONE) || (col == CC_TIMESLOT);
                if ((dmrCol && (ct->mode != OPMODE_DMR))
                    || ((col == CC_M17_ADDRESS) && (ct->mode != OPMODE_M17)))
                    continue;
                ret = contactField(ct, col, text);
            }
            if (ret < 0) {
                log_write(LOG_LEVEL_WARN, "config", "%s: %s '%s' refused",
                          names[im->kind], columnName(im->kind, (size_t)col),
                          text);
                return ret;
            }
        }
    }

    return 0;
}

static int importChannel(struct importer *im, const int count,
                         const uint16_t pos)
{
    channel_t old;
    channel_t ch;

    if ((cps_readChannel(&old, pos) < 0) || (old.name[0] == '\0'))
        old = cps_getDefaultChannel();
    ch = old;

    int ret = applyFields(im, count, &ch);
    if (ret < 0)
        return ret;
    if (ch.name[0] == '\0')
        return -EINVAL;

    return (memcmp(&ch, &old, sizeof(ch)) == 0) ? 0 : cps_writeChannel(ch, pos);
}

static int importContact(struct importer *im, const int count,
                         const uint16_t pos)
{
    contact_t old;
    contact_t ct;

    if ((cps_readContact(&old, pos) < 0) || (old.name[0] == '\0')) {
        memset(&old, 0, sizeof(old));
        old.mode = OPMODE_DMR;
    }
    ct = old;

    int ret = applyFields(im, count, &ct);
    if (ret < 0)
        return ret;
    if (ct.name[0] == '\0')
        return -EINVAL;

    return (memcmp(&ct, &old, sizeof(ct)) == 0) ? 0 : cps_writeContact(ct, pos);
}

/*
 * A zone's channel numbers, separated by spaces, from 1.
 */
static int parseZoneChannels(struct importer *im, const char *text,
                             uint16_t *count)
{
    uint16_t n = 0;
    const char *p = text;

    while (*p != '\0') {
        while (*p == ' ')
            p++;
        if (*p == '\0')
            break;

        uint32_t v = 0;
        if (!isdigit((unsigned char)*p))
            return -EINVAL;
        while (isdigit((unsigned char)*p) && (v <= UINT16_MAX))
            v = (v * 10U) + (uint32_t)(*p++ - '0');
        if ((v == 0) || (v > im->channelSlots) || ((*p != ' ') && (*p != '\0')))
            return -EINVAL;
        if (n == CODEPLUG_CSV_ZONE_MAX)
            return -E2BIG;
        im->zone[n++] = v - 1U;
    }

    *count = n;
    return 0;
}

static int importZone(struct importer *im, const int count, const uint16_t pos)
{
    bankHdr_t old;
    bankHdr_t hdr;
    bool same = true;

    if (cps_readBankHeader(&old, pos) < 0)
        memset(&old, 0, sizeof(old));
    hdr = old;

    // The old list first, for a row without a channels field
    if (hdr.ch_count > CODEPLUG_CSV_ZONE_MAX)
        return -E2BIG;
    for (uint16_t i = 0; i < hdr.ch_count; i++) {
        const int ch = cps_readBankData(pos, i);
        if (ch < 0)
            return ch;
        im->zone[i] = (uint32_t)ch;
    }
    memcpy(im->zoneOld, im->zone, hdr.ch_count * sizeof(uint32_t));

    for (int i = 0; (i < count) && (i < im->columns); i++) {
        const char *text = im->fields[i];
        if ((im->map[i] < 0) || (text[0] == '\0'))
            continue;

        int ret;
        if (im->map[i] == ZC_NAME) {
            ret = setName(hdr.name, text);
        } else {
            uint16_t n = 0;
            ret = parseZoneChannels(im, text, &n);
            if ((ret == 0)
                && ((n != hdr.ch_count)
                    || (memcmp(im->zoneOld, im->zone, n * sizeof(uint32_t))
                        != 0)))
                same = false;
            hdr.ch_count = n;
        }
        if (ret < 0)
            return ret;
    }

    if (hdr.name[0] == '\0')
        return -EINVAL;
    if (same && (memcmp(&hdr, &old, sizeof(hdr)) == 0))
        return 0;

    return cps_writeBank(&hdr, im->zone, pos);
}

static int importLine(struct importer *im, char *line)
{
    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;

    const int count = csv_split(line, im->fields, COLUMNS_MAX);
    if (count < 0)
        return count;
    if (im->columns == 0)
        return parseHeader(im, count);

    // The record's number
    uint32_t number = 0;
    for (int i = 0; (i < count) && (i < im->columns); i++) {
        if (im->map[i] == -1) {
            int ret = parseUnsigned(im->fields[i], UINT16_MAX, &number);
            if (ret < 0)
                return ret;
        }
    }
    if ((number == 0) || (number > ((uint32_t)im->slots + 1U)))
        return -ERANGE;

    const uint16_t pos = (uint16_t)(number - 1U);
    const bool append = (pos == im->slots);
    if (append && ((im->slots % 8U) == 0)) {
        const size_t bytes = ((size_t)im->slots / 8U) + 1U;
        uint8_t *seen = realloc(im->seen, bytes);
        if (seen == NULL)
            return -ENOMEM;
        im->seen = seen;
        im->seen[bytes - 1] = 0;
    }

    int ret;
    switch (im->kind) {
        case KIND_CONTACTS:
            ret = importContact(im, count, pos);
            break;
        case KIND_CHANNELS:
            ret = importChannel(im, count, pos);
            break;
        default:
            ret = importZone(im, count, pos);
            break;
    }

    if (ret == 0) {
        if (append)
            im->slots++;
        im->seen[pos / 8] |= (uint8_t)(1U << (pos % 8));
    }

    return ret;
}

static void onLine(void *ctx, char *line, uint16_t lineNo)
{
    struct importer *im = ctx;
    const int ret = (line != NULL) ? importLine(im, line) : -E2BIG;

    textFile_count(&im->report, ret, names[im->kind], lineNo);
}

/*
 * The channels or contacts in the codeplug that the file left out.
 */
static int deleteUnseen(struct importer *im)
{
    for (uint16_t pos = 0; pos < im->slots; pos++) {
        if ((im->seen[pos / 8] & (1U << (pos % 8))) != 0)
            continue;

        if (im->kind == KIND_CHANNELS) {
            channel_t ch;
            if ((cps_readChannel(&ch, pos) == 0) && (ch.name[0] != '\0')) {
                ch.name[0] = '\0';
                const int ret = cps_writeChannel(ch, pos);
                if (ret < 0)
                    return ret;
            }
        } else {
            contact_t ct;
            if ((cps_readContact(&ct, pos) == 0) && (ct.name[0] != '\0')) {
                ct.name[0] = '\0';
                const int ret = cps_writeContact(ct, pos);
                if (ret < 0)
                    return ret;
            }
        }
    }
    return 0;
}

static int importKind(struct importer *im, const enum kind kind,
                      const uint16_t slots, const bool mirror,
                      struct textReport *total)
{
    memset(&im->report, 0, sizeof(im->report));
    im->kind = (uint8_t)kind;
    im->slots = slots;
    im->columns = 0;
    im->seen = calloc(((size_t)slots / 8U) + 1U, 1);
    if (im->seen == NULL)
        return -ENOMEM;

    int ret = cps_beginBatch(tables[kind]);
    if (ret < 0) {
        free(im->seen);
        return ret;
    }

    ret = textFile_read(paths[kind], im->line, sizeof(im->line), onLine, im);
    if (ret == -ENOENT) {
        ret = 0;
    } else if ((ret == 0) && (im->columns == 0)) {
        // Without the header nothing was read: a broken file deletes nothing
        ret = -EINVAL;
    } else if ((ret == 0) && mirror && (kind != KIND_ZONES)
               && (im->report.applied > 0) && (im->report.skipped == 0)) {
        ret = deleteUnseen(im);
    }

    const int written = cps_endBatch();
    if (ret == 0)
        ret = written;

    free(im->seen);
    total->applied += im->report.applied;
    total->skipped += im->report.skipped;
    if ((total->firstBad == 0) && (im->report.firstBad != 0))
        total->firstBad = im->report.firstBad;

    return ret;
}

int codeplugCsv_import(const uint8_t files, const bool mirror,
                       struct textReport *report)
{
    struct textReport total = { 0 };
    struct cpsSlots slots;

    if (!fs_isMounted())
        return -ENODEV;

    int ret = cps_slots(&slots);
    if (ret < 0)
        return ret;

    struct importer *im = malloc(sizeof(struct importer));
    uint32_t *zone = malloc(2 * CODEPLUG_CSV_ZONE_MAX * sizeof(uint32_t));
    if ((im == NULL) || (zone == NULL)) {
        free(im);
        free(zone);
        return -ENOMEM;
    }
    im->zone = zone;
    im->zoneOld = zone + CODEPLUG_CSV_ZONE_MAX;

    for (int kind = 0; kind < KIND_COUNT; kind++) {
        if ((files & (1U << kind)) == 0)
            continue;
        const int slotsRet = cps_slots(&slots);
        if (slotsRet < 0) {
            if (ret == 0)
                ret = slotsRet;
            break;
        }
        const uint16_t counts[KIND_COUNT] = {
            [KIND_CONTACTS] = slots.contacts,
            [KIND_CHANNELS] = slots.channels,
            [KIND_ZONES] = slots.banks,
        };
        im->channelSlots = slots.channels;
        const int r = importKind(im, (enum kind)kind, counts[kind], mirror,
                                 &total);
        if (ret == 0)
            ret = r;
    }

    free(zone);
    free(im);
    if (report != NULL)
        *report = total;
    return ret;
}
