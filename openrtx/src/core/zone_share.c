/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/zone_share.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/channel_text.h"
#include "core/codeplug_csv.h"
#include "core/csv.h"
#include "core/fs.h"
#include "core/fs_path.h"
#include "core/text_file.h"
#include "core/xfer.h"
#include "interfaces/cps_io.h"
#include "protocols/data/filexfer.h"

#define TMP_PATH XFER_SHARE "/zone.tmp"
#define ZONE_MARK "#zone,"
#define COLUMNS_MAX 32

/*
 * Fields that name something in the sender's codeplug.
 */
static const char *const localFields[] = { "contact", "scan_list",
                                           "group_list" };

static bool isLocal(const char *name)
{
    for (size_t i = 0; i < (sizeof(localFields) / sizeof(localFields[0]));
         i++) {
        if (strcmp(name, localFields[i]) == 0)
            return true;
    }

    return false;
}

bool zoneShare_isZoneFile(const char *name)
{
    const size_t len = strlen(name);
    const size_t suffix = strlen(ZONE_SHARE_SUFFIX);

    return (len > suffix) && (strcmp(name + len - suffix, ZONE_SHARE_SUFFIX)
                              == 0);
}

/*
 * Export
 */

static int putLine(struct fsFile *file, char *line)
{
    const int ret = textFile_put(file, line);

    line[0] = '\0';
    return (ret < 0) ? ret : textFile_put(file, "\n");
}

static int writeChannelLines(struct fsFile *file, const uint16_t zone,
                             const uint16_t count, char *line,
                             const size_t size)
{
    char value[CHTEXT_VALUE_MAX];
    int ret = 0;

    csv_append(line, size, "number");
    for (size_t f = 0; f < chtext_count(); f++)
        csv_append(line, size, chtext_name(f));
    ret = putLine(file, line);

    for (uint16_t i = 0; (i < count) && (ret == 0); i++) {
        channel_t ch;
        const int pos = cps_readBankData(zone, i);

        if ((pos < 0) || (cps_readChannel(&ch, (uint16_t)pos) < 0)
            || (ch.name[0] == '\0'))
            continue;

        snprintf(value, sizeof(value), "%u", (unsigned)(i + 1U));
        csv_append(line, size, value);
        for (size_t f = 0; f < chtext_count(); f++) {
            if (isLocal(chtext_name(f)))
                value[0] = '\0';
            else
                chtext_format(&ch, f, value);
            csv_append(line, size, value);
        }
        ret = putLine(file, line);
    }

    return ret;
}

int zoneShare_export(const uint16_t zone, char *path, const size_t size)
{
    bankHdr_t hdr;
    char name[CPS_STR_SIZE + 1];
    char clean[FILEXFER_NAME_MAX + 1];
    struct fsFile *file;
    int ret;

    if (!fs_isMounted())
        return -ENODEV;
    if ((cps_readBankHeader(&hdr, zone) < 0) || (hdr.name[0] == '\0'))
        return -ENOENT;

    memcpy(name, hdr.name, CPS_STR_SIZE);
    name[CPS_STR_SIZE] = '\0';
    // Room for the suffix inside the 40 characters carried on the air
    filexfer_cleanName(clean, name, strlen(name));
    snprintf(path, size, "%s/%s%s", XFER_SHARE, clean, ZONE_SHARE_SUFFIX);

    char *line = malloc(CODEPLUG_CSV_LINE_MAX);
    if (line == NULL)
        return -ENOMEM;
    line[0] = '\0';

    ret = textFile_create(&file, XFER_SHARE, TMP_PATH);
    if (ret == 0) {
        snprintf(line, CODEPLUG_CSV_LINE_MAX, ZONE_MARK "%s", name);
        ret = putLine(file, line);
        if (ret == 0)
            ret = writeChannelLines(file, zone, hdr.ch_count, line,
                                    CODEPLUG_CSV_LINE_MAX);
        ret = textFile_commit(file, TMP_PATH, path, ret);
    }

    free(line);
    return ret;
}

/*
 * Import
 */

struct importer {
    struct zoneShareReport report;
    struct cpsSlots slots;
    uint32_t *list;                 ///< Channels of the zone, CODEPLUG_CSV_ZONE_MAX.
    char *fields[COLUMNS_MAX];
    int map[COLUMNS_MAX];           ///< Column to chtext field, -1 for none.
    char zoneName[CPS_STR_SIZE + 1];
    uint16_t listCount;
    uint16_t columns;               ///< Columns of the header, 0 before it.
    bool named;                     ///< The "#zone" line was read.
    int ret;                        ///< First error that stops the import.
};

/*
 * Position of a channel the codeplug has, equal to ch, or -1.
 */
static int findChannel(const struct importer *im, const channel_t *ch)
{
    char a[CHTEXT_VALUE_MAX];
    char b[CHTEXT_VALUE_MAX];

    for (uint16_t pos = 0; pos < im->slots.channels; pos++) {
        channel_t old;
        bool same = true;

        if ((cps_readChannel(&old, pos) < 0) || (old.name[0] == '\0'))
            continue;
        for (size_t f = 0; same && (f < chtext_count()); f++) {
            if (isLocal(chtext_name(f)))
                continue;
            chtext_format(ch, f, a);
            chtext_format(&old, f, b);
            same = (strcmp(a, b) == 0);
        }
        if (same)
            return pos;
    }

    return -1;
}

static int freeChannelSlot(const struct importer *im)
{
    for (uint16_t pos = 0; pos < im->slots.channels; pos++) {
        channel_t old;
        if ((cps_readChannel(&old, pos) < 0) || (old.name[0] == '\0'))
            return pos;
    }

    return -ENOSPC;
}

static int parseChannel(struct importer *im, const int count, channel_t *ch)
{
    const size_t modeField = chtext_find("mode", 4);

    *ch = cps_getDefaultChannel();
    // The mode first: it decides which fields apply
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; (i < count) && (i < (int)im->columns); i++) {
            const char *text = im->fields[i];
            if ((im->map[i] < 0) || (text[0] == '\0')
                || (((size_t)im->map[i] == modeField) != (pass == 0)))
                continue;
            const int ret = chtext_parse(ch, (size_t)im->map[i], text,
                                         strlen(text));
            if (ret < 0)
                return ret;
        }
    }

    return (ch->name[0] == '\0') ? -EINVAL : 0;
}

static int header(struct importer *im, const int count)
{
    bool number = false;

    for (int i = 0; i < count; i++) {
        im->map[i] = -1;
        if (strcmp(im->fields[i], "number") == 0) {
            number = true;
            continue;
        }
        const size_t f = chtext_find(im->fields[i], strlen(im->fields[i]));
        if ((f < chtext_count()) && !isLocal(im->fields[i]))
            im->map[i] = (int)f;
    }

    if (!number)
        return -EINVAL;

    im->columns = (uint16_t)count;
    return 1;
}

static int channelLine(struct importer *im, const int count)
{
    channel_t ch;
    int ret = parseChannel(im, count, &ch);

    if (ret < 0)
        return ret;
    if (im->listCount >= CODEPLUG_CSV_ZONE_MAX)
        return -E2BIG;

    int pos = findChannel(im, &ch);
    if (pos >= 0) {
        im->report.reused++;
    } else {
        pos = freeChannelSlot(im);
        if (pos < 0)
            return pos;
        ret = cps_writeChannel(ch, (uint16_t)pos);
        if (ret < 0)
            return ret;
        im->report.added++;
    }
    im->list[im->listCount++] = (uint32_t)pos;

    return 0;
}

static int importLine(struct importer *im, char *line)
{
    if (line[0] == '\0')
        return 1;
    if (strncmp(line, ZONE_MARK, strlen(ZONE_MARK)) == 0) {
        const char *name = line + strlen(ZONE_MARK);
        if (im->named || (strlen(name) == 0) || (strlen(name) > CPS_STR_SIZE))
            return -EINVAL;
        strcpy(im->zoneName, name);
        im->named = true;
        return 1;
    }
    if (!im->named)
        return -EINVAL;

    const int count = csv_split(line, im->fields, COLUMNS_MAX);
    if (count < 0)
        return count;
    if (im->columns == 0)
        return header(im, count);

    return channelLine(im, count);
}

static void onLine(void *ctx, char *line, uint16_t lineNo)
{
    struct importer *im = ctx;
    int ret;

    (void)lineNo;
    if (im->ret < 0)
        return;
    ret = (line != NULL) ? importLine(im, line) : -E2BIG;
    if (ret < 0) {
        im->report.skipped++;
        // No header or no name: not a zone file
        if (!im->named || (im->columns == 0))
            im->ret = -EINVAL;
        if (ret == -ENOSPC)
            im->ret = ret;
    }
}

static int writeZone(struct importer *im)
{
    bankHdr_t hdr;
    int slot = -1;

    for (uint16_t pos = 0; pos < im->slots.banks; pos++) {
        if ((cps_readBankHeader(&hdr, pos) < 0) || (hdr.name[0] == '\0')) {
            if (slot < 0)
                slot = pos;
        } else if (strncmp(hdr.name, im->zoneName, CPS_STR_SIZE) == 0) {
            slot = pos;
            break;
        }
    }
    if (slot < 0)
        return -ENOSPC;

    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.name, im->zoneName, strlen(im->zoneName));
    hdr.ch_count = im->listCount;
    const int ret = cps_writeBank(&hdr, im->list, (uint16_t)slot);
    if (ret == 0)
        im->report.zone = (uint16_t)(slot + 1);

    return ret;
}

int zoneShare_import(const char *path, struct zoneShareReport *report)
{
    struct importer *im;
    char *line;
    int ret;

    if (!fs_isMounted())
        return -ENODEV;

    im = calloc(1, sizeof(*im));
    line = malloc(CODEPLUG_CSV_LINE_MAX);
    if (im != NULL)
        im->list = malloc(CODEPLUG_CSV_ZONE_MAX * sizeof(uint32_t));
    if ((im == NULL) || (line == NULL) || (im->list == NULL)) {
        ret = -ENOMEM;
    } else {
        ret = cps_slots(&im->slots);
        if (ret == 0)
            ret = textFile_read(path, line, CODEPLUG_CSV_LINE_MAX, onLine, im);
        if (ret == 0)
            ret = im->ret;
        if ((ret == 0) && (!im->named || (im->columns == 0)))
            ret = -EINVAL;
        if (ret == 0)
            ret = writeZone(im);
        if (report != NULL)
            *report = im->report;
    }

    if (im != NULL)
        free(im->list);
    free(im);
    free(line);
    return ret;
}
