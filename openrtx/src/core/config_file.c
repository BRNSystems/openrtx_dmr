/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/channel_text.h"
#include "core/config_file.h"
#include "core/fs.h"
#include "core/settings_help.h"
#include "core/settings_table.h"
#include "core/utils.h"
#include "core/text_file.h"

#define CHUNK 128        ///< Bytes of scratch while saving.
#define COMMENT_WIDTH 78 ///< Comment lines are wrapped at this column.
#define NBSP '\x1f'      ///< A space that does not break a comment line.
#define BYTES_MAX 128    ///< Largest bytes setting.

static const char header[] =
    "; OpenRTX settings\n"
    ";\n"
    "; This file holds every setting of the radio. Edit it with any text\n"
    "; editor, on the radio's USB Files or with rtxctl.py, then restart the\n"
    "; radio or run 'rtxctl.py config reload'.\n"
    ";\n"
    "; - One 'key = value' per line. Text goes in \"quotes\"; inside them\n"
    ";   \\\" is a quote and \\\\ a backslash.\n"
    "; - ';' starts a comment. Above each key: where it is in the menus,\n"
    ";   what it does, and the meaning of each value ('0 = Off').\n"
    "; - A key missing from the file keeps its value. A line the radio does\n"
    ";   not understand, or a value out of range, is skipped and logged in\n"
    ";   /log/current.txt; the other lines still apply.\n"
    "; - The radio rewrites this file when a setting changes: comments you\n"
    ";   add are not kept.\n"
    "; - [vfo_a] and [vfo_b] are the VFOs, with the columns of\n"
    ";   channels.csv: frequencies in Hz, tones as 88.5 or D023N, off.\n";

static const char vfoHelp[] =
    "\n\n; The VFOs: A is the one shown in VFO mode, B the other side of dual\n"
    "; watch. Same fields as the columns of channels.csv; a field left out\n"
    "; keeps its value.\n"
    ";   name, descr     text, up to 31 characters\n"
    ";   mode            fm, dmr, m17, ysf, rtty, pocsag, ook, aprs, cw,\n"
    ";                   sstv, scope\n"
    ";   rx_hz, tx_hz    frequency in Hz, e.g. 145500000\n"
    ";   bandwidth_khz   12.5 or 25\n"
    ";   power_mw        TX power in mW\n"
    ";   rx_only         1: never transmit\n"
    ";   rx_tone, tx_tone (FM) off, a CTCSS tone in Hz (88.5) or a DCS code\n"
    ";                   (D023N, D023I inverted)\n"
    ";   rx_cc, tx_cc    (DMR) colour code 0-15; timeslot 1 or 2\n"
    ";   rx_can, tx_can  (M17) channel access number 0-15\n"
    ";   contact         (DMR, M17) contact number\n"
    ";   scan_list, group_list  scan list and RX group numbers\n";

/**
 * Where the lines of a load go.
 */
enum target {
    TARGET_SETTINGS = 0, ///< The settings table.
    TARGET_VFO_A,        ///< VFO A.
    TARGET_VFO_B,        ///< VFO B, settings_t dualVfoB.
};

/**
 * The state of a load or a save, on the heap.
 */
struct parser {
    settings_t *settings;
    channel_t *vfo;
    struct fsFile *file;
    const char *name;   ///< The file's, for the log.
    bool (*stop)(void); ///< Whether to give up a save; may be NULL.
    bool (*wanted)(const uint16_t id); ///< Settings taken; NULL for all.
    struct textReport report;
    uint8_t target;
    char line[CONFIG_LINE_MAX + 1];
    char text[CONFIG_LINE_MAX]; ///< A value, unquoted.
    char chunk[CHUNK];          ///< Scratch while saving.
    char help[HELP_SIZE];       ///< Unpacked while saving.
    uint8_t bytes[BYTES_MAX];
};

static const char *skipSpaces(const char *p, const char *end)
{
    while ((p < end) && ((*p == ' ') || (*p == '\t')))
        p++;

    return p;
}

static const char *trimEnd(const char *start, const char *end)
{
    while ((end > start)
           && ((end[-1] == ' ') || (end[-1] == '\t') || (end[-1] == '\r')))
        end--;

    return end;
}

/*
 * A value: a quoted text with \" and \\ escapes, unquoted into out; or the
 * text up to a comment, trimmed. Returns its length, -1 if malformed.
 */
static int value(const char *p, const char *end, char *out, const size_t size)
{
    size_t len = 0;

    if ((p < end) && (*p == '"')) {
        for (p++; p < end; p++) {
            if (*p == '"') {
                p = skipSpaces(p + 1, end);
                return ((p == end) || (*p == ';')) ? (int)len : -1;
            }
            if (*p == '\\') {
                p++;
                if ((p == end) || ((*p != '\\') && (*p != '"')))
                    return -1;
            }
            if (len == (size - 1))
                return -1;
            out[len++] = *p;
        }
        return -1;
    }

    const char *stop = memchr(p, ';', (size_t)(end - p));
    if (stop == NULL)
        stop = end;
    stop = trimEnd(p, stop);
    len = (size_t)(stop - p);
    if (len >= size)
        return -1;
    memcpy(out, p, len);
    return (int)len;
}

static int hexDigit(const char c)
{
    if (isdigit((unsigned char)c))
        return c - '0';
    if ((c >= 'a') && (c <= 'f'))
        return c - 'a' + 10;
    if ((c >= 'A') && (c <= 'F'))
        return c - 'A' + 10;
    return -1;
}

static int applyNumber(struct parser *ps, const uint16_t id, const char *v,
                       const int len)
{
    int64_t number = 0;
    bool negative = false;
    int i = 0;

    if ((len > 0) && (v[0] == '-')) {
        negative = true;
        i = 1;
    }
    if (i == len)
        return -EINVAL;
    for (; i < len; i++) {
        if (!isdigit((unsigned char)v[i]) || (number > (INT64_MAX / 20)))
            return -EINVAL;
        number = (number * 10) + (v[i] - '0');
    }

    return settings_setNumber(ps->settings, id, negative ? -number : number);
}

static int applySetting(struct parser *ps, const char *key, const size_t keyLen,
                        const char *v, const int len)
{
    const uint16_t id = settings_find(key, keyLen);
    if (id == SETTING_COUNT)
        return -ENOENT;
    if ((ps->wanted != NULL) && !ps->wanted(id))
        return -EACCES;

    const struct settingInfo *info = settings_info(id);
    switch (info->type) {
        case SETTING_INT:
        case SETTING_UINT:
            return applyNumber(ps, id, v, len);
        case SETTING_STRING:
            return settings_setData(ps->settings, id, (const uint8_t *)v,
                                    (size_t)len);
        default:
            break;
    }

    if (((len % 2) != 0) || ((size_t)(len / 2) > sizeof(ps->bytes)))
        return -EINVAL;
    for (int i = 0; i < len; i += 2) {
        const int hi = hexDigit(v[i]);
        const int lo = hexDigit(v[i + 1]);
        if ((hi < 0) || (lo < 0))
            return -EINVAL;
        ps->bytes[i / 2] = (uint8_t)((hi << 4) | lo);
    }

    return settings_setData(ps->settings, id, ps->bytes, (size_t)(len / 2));
}

static int sectionLine(struct parser *ps, const char *p, const char *end)
{
    const char *close = memchr(p, ']', (size_t)(end - p));
    if (close == NULL)
        return -EINVAL;
    const char *rest = skipSpaces(close + 1, end);
    if ((rest != end) && (*rest != ';'))
        return -EINVAL;

    const size_t len = (size_t)(close - p - 1);
    const char *name = p + 1;
    ps->target = TARGET_SETTINGS;
    if ((len == 5) && (strncmp(name, "vfo_a", 5) == 0))
        ps->target = TARGET_VFO_A;
    else if ((len == 5) && (strncmp(name, "vfo_b", 5) == 0))
        ps->target = TARGET_VFO_B;

    return 1;
}

/*
 * One line of the file, without its newline, NUL terminated.
 */
static int parseLine(struct parser *ps)
{
    const char *end = ps->line + strlen(ps->line);
    const char *p = skipSpaces(ps->line, end);

    end = trimEnd(p, end);
    if ((p == end) || (*p == ';') || (*p == '#'))
        return 1;
    if (*p == '[')
        return sectionLine(ps, p, end);

    const char *eq = memchr(p, '=', (size_t)(end - p));
    if (eq == NULL)
        return -EINVAL;

    const char *keyEnd = trimEnd(p, eq);
    char *text = ps->text;
    const int len = value(skipSpaces(eq + 1, end), end, text, sizeof(ps->text));
    if (len < 0)
        return -EINVAL;

    const size_t keyLen = (size_t)(keyEnd - p);
    if (ps->target == TARGET_SETTINGS)
        return applySetting(ps, p, keyLen, text, len);
    if (ps->vfo == NULL)
        return -EACCES;

    const size_t field = chtext_find(p, keyLen);
    if (field == chtext_count())
        return -ENOENT;
    channel_t *ch = (ps->target == TARGET_VFO_A) ? ps->vfo :
                                                   &ps->settings->dualVfoB;
    return chtext_parse(ch, field, text, (size_t)len);
}

static void onLine(void *ctx, char *line, uint16_t lineNo)
{
    struct parser *ps = ctx;
    int ret = -E2BIG;

    // line is ps->line, which parseLine() reads
    if (line != NULL)
        ret = parseLine(ps);
    textFile_count(&ps->report, ret, ps->name, lineNo);
}

static int load(const char *path, struct parser *ps, struct textReport *report)
{
    const int ret = textFile_read(path, ps->line, sizeof(ps->line), onLine, ps);

    if (report != NULL)
        *report = ps->report;
    free(ps);
    return ret;
}

int configFile_load(settings_t *settings, channel_t *vfo,
                    struct textReport *report)
{
    if (!fs_isMounted())
        return -ENODEV;

    struct parser *ps = calloc(1, sizeof(struct parser));
    if (ps == NULL)
        return -ENOMEM;

    ps->settings = settings;
    ps->vfo = vfo;
    ps->name = "settings.ini";
    return load(CONFIG_SETTINGS_PATH, ps, report);
}

int configFile_loadKeys(const char *path, settings_t *settings,
                        bool (*wanted)(const uint16_t id),
                        struct textReport *report)
{
    if (!fs_isMounted())
        return -ENODEV;

    struct parser *ps = calloc(1, sizeof(struct parser));
    if (ps == NULL)
        return -ENOMEM;

    ps->settings = settings;
    ps->wanted = wanted;
    ps->name = path;
    return load(path, ps, report);
}

/*
 * Saving
 */

static int put(struct parser *ps, const char *text)
{
    if ((ps->stop != NULL) && ps->stop())
        return -ECANCELED;

    return textFile_put(ps->file, text);
}

/*
 * A text in quotes, " and \ escaped, into out of size bytes.
 */
static void quote(char *out, const size_t size, const char *text,
                  const size_t max)
{
    size_t n = 0;

    out[n++] = '"';
    for (size_t i = 0; (i < max) && (text[i] != '\0') && (n < (size - 3));
         i++) {
        if ((text[i] == '"') || (text[i] == '\\'))
            out[n++] = '\\';
        out[n++] = text[i];
    }
    out[n++] = '"';
    out[n] = '\0';
}

/*
 * A value read back unquoted would lose its spaces at the ends or a
 * comment.
 */
static bool needsQuotes(const char *text)
{
    const size_t len = strlen(text);

    return (len == 0) || (text[0] == ' ') || (text[0] == '"')
        || (text[len - 1] == ' ') || (strchr(text, ';') != NULL);
}

static void formatValue(struct parser *ps, const uint16_t id, char *out,
                        const size_t size)
{
    const struct settingInfo *info = settings_info(id);
    int64_t number;

    switch (info->type) {
        case SETTING_INT:
        case SETTING_UINT:
            settings_getNumber(ps->settings, id, &number);
            snprintf(out, size, "%" PRId64, number);
            return;
        case SETTING_STRING:
            quote(out, size, (const char *)settings_getData(ps->settings, id),
                  (size_t)info->max);
            return;
        default:
            break;
    }

    static const char digits[] = "0123456789abcdef";
    const uint8_t *data = settings_getData(ps->settings, id);
    size_t n = 0;
    for (int32_t i = 0; (i < info->max) && (n < (size - 2)); i++) {
        out[n++] = digits[data[i] >> 4];
        out[n++] = digits[data[i] & 0x0F];
    }
    out[n] = '\0';
}

static void formatRange(const struct settingInfo *info, char *out,
                        const size_t size)
{
    switch (info->type) {
        case SETTING_INT:
            snprintf(out, size, "%" PRId32 "..%" PRId32, info->min, info->max);
            break;
        case SETTING_UINT:
            snprintf(out, size, "%" PRIu32 "..%" PRIu32, (uint32_t)info->min,
                     (uint32_t)info->max);
            break;
        case SETTING_STRING:
            if (info->min > 0)
                snprintf(out, size,
                         "%s, empty or %" PRId32 " to %" PRId32 " characters",
                         (info->flags & SETTING_DIGITS) ? "digits" : "text",
                         info->min, info->max - 1);
            else
                snprintf(out, size, "%s, up to %" PRId32 " characters",
                         (info->flags & SETTING_DIGITS) ? "digits" : "text",
                         info->max - 1);
            return;
        default:
            snprintf(out, size, "hex, %" PRId32 " bytes", info->max);
            return;
    }

    if (info->step > 1) {
        const size_t len = strlen(out);
        snprintf(out + len, size - len, " step %u", info->step);
    }
}

/*
 * A comment of words wrapped at COMMENT_WIDTH, each line starting with
 * "; ", the first with prefix. A '\n' in text starts a new line.
 */
static int putComment(struct parser *ps, const char *prefix, const char *text)
{
    size_t start = (size_t)snprintf(ps->line, sizeof(ps->line), "; %s", prefix);
    size_t len = start;
    const char *p = text;
    int ret = 0;

    while ((*p != '\0') && (ret == 0)) {
        const char *end = p;
        while ((*end != '\0') && (*end != ' ') && (*end != '\n'))
            end++;
        const size_t word = (size_t)(end - p);

        // A word that does not fit goes on the next line, indented
        if (((len + 1 + word) > COMMENT_WIDTH) && (len > start)) {
            ps->line[len++] = '\n';
            ps->line[len] = '\0';
            ret = put(ps, ps->line);
            len = start = (size_t)snprintf(ps->line, sizeof(ps->line), ";   ");
        }
        if (len > start)
            ps->line[len++] = ' ';
        // NBSP joins the words of one choice: written as a space
        for (size_t i = 0; (i < word) && (len < (sizeof(ps->line) - 2)); i++)
            ps->line[len++] = (p[i] == NBSP) ? ' ' : p[i];
        ps->line[len] = '\0';

        p = end;
        while (*p == ' ')
            p++;
        if ((*p == '\n') && (ret == 0)) {
            ps->line[len++] = '\n';
            ps->line[len] = '\0';
            ret = put(ps, ps->line);
            len = start = (size_t)snprintf(ps->line, sizeof(ps->line), "; ");
            p++;
        }
    }

    if ((ret == 0) && (len > start)) {
        ps->line[len++] = '\n';
        ps->line[len] = '\0';
        ret = put(ps, ps->line);
    }

    return ret;
}

/*
 * "0 = Off, 1 = On" from the '|' separated names, numbered from min.
 */
static int putChoices(struct parser *ps, const char *choices, int32_t value)
{
    char *list = ps->text;
    size_t len = 0;

    for (const char *p = choices;
         (*p != '\0') && (len < (sizeof(ps->text) - 24));) {
        const char *end = strchr(p, '|');
        if (end == NULL)
            end = p + strlen(p);
        const size_t first = len;
        len += (size_t)snprintf(list + len, sizeof(ps->text) - len,
                                "%s%" PRId32 " = %.*s", (len > 0) ? ", " : "",
                                value++, (int)(end - p), p);
        for (size_t i = first + ((first > 0) ? 2 : 0); i < len; i++) {
            if (list[i] == ' ')
                list[i] = NBSP;
        }
        p = (*end == '|') ? end + 1 : end;
    }

    return putComment(ps, "", list);
}

static int writeHelp(struct parser *ps, const uint16_t id)
{
    static const enum settingHelpPart comments[] = { HELP_WHERE, HELP_TEXT };
    const struct settingInfo *info = settings_info(id);

    int ret = put(ps, "\n");
    for (size_t i = 0; (i < ARRAY_SIZE(comments)) && (ret == 0); i++) {
        if (settings_help(id, comments[i], ps->help, sizeof(ps->help)) > 0)
            ret = putComment(ps, "", ps->help);
    }
    if ((ret == 0)
        && (settings_help(id, HELP_CHOICES, ps->help, sizeof(ps->help)) > 0))
        ret = putChoices(ps, ps->help, info->min);

    return ret;
}

static int writeSection(struct parser *ps, const uint8_t section)
{
    char *range = ps->chunk;
    int ret;

    snprintf(ps->line, sizeof(ps->line), "\n\n[%s] ; %s\n",
             settings_sectionName(section), settings_sectionHelp(section));
    ret = put(ps, ps->line);

    for (uint16_t id = 0; (id < SETTING_COUNT) && (ret == 0); id++) {
        const struct settingInfo *info = settings_info(id);
        if ((settings_section(id) != section)
            || (info->flags & SETTING_READ_ONLY))
            continue;

        ret = writeHelp(ps, id);
        if (ret < 0)
            break;

        size_t len = (size_t)snprintf(ps->line, sizeof(ps->line),
                                      "%s = ", info->name);
        formatValue(ps, id, ps->line + len, sizeof(ps->line) - len);
        len = strlen(ps->line);
        formatRange(info, range, sizeof(ps->chunk));
        snprintf(ps->line + len, sizeof(ps->line) - len, " ; %s\n", range);
        ret = put(ps, ps->line);
    }

    return ret;
}

static int writeVfo(struct parser *ps, const char *name, const channel_t *ch)
{
    char text[CHTEXT_VALUE_MAX];
    char *quoted = ps->chunk;

    // VFO B stays empty until dual watch first uses it
    if (ch->rx_frequency == 0)
        return 0;

    snprintf(ps->line, sizeof(ps->line), "\n[%s]\n", name);
    int ret = put(ps, ps->line);

    for (size_t f = 0; (f < chtext_count()) && (ret == 0); f++) {
        chtext_format(ch, f, text);
        if (text[0] == '\0')
            continue;
        const char *out = text;
        if (needsQuotes(text)) {
            quote(quoted, sizeof(ps->chunk), text, sizeof(text));
            out = quoted;
        }
        snprintf(ps->line, sizeof(ps->line), "%s = %s\n", chtext_name(f), out);
        ret = put(ps, ps->line);
    }

    return ret;
}

int configFile_save(const settings_t *settings, const channel_t *vfo,
                    bool (*stop)(void))
{
    if (!fs_isMounted())
        return -ENODEV;
    if ((stop != NULL) && stop())
        return -ECANCELED;

    struct parser *ps = calloc(1, sizeof(struct parser));
    if (ps == NULL)
        return -ENOMEM;

    // The parser only reads the settings while saving
    ps->settings = (settings_t *)settings;
    ps->stop = stop;
    int ret = textFile_create(&ps->file, CONFIG_DIR, CONFIG_SETTINGS_TMP);
    if (ret < 0) {
        free(ps);
        return ret;
    }

    ret = put(ps, header);
    for (uint8_t sec = 0; (sec < SECTION_COUNT) && (ret == 0); sec++)
        ret = writeSection(ps, sec);
    if (ret == 0)
        ret = put(ps, vfoHelp);
    if (ret == 0)
        ret = writeVfo(ps, "vfo_a", vfo);
    if (ret == 0)
        ret = writeVfo(ps, "vfo_b", &settings->dualVfoB);

    // Closing and removing the temporary file would write too: the next save
    // starts it anew
    if ((ret == 0) && (stop != NULL) && stop())
        ret = -ECANCELED;
    if (ret == -ECANCELED)
        fs_discard(ps->file);
    else
        ret = textFile_commit(ps->file, CONFIG_SETTINGS_TMP,
                              CONFIG_SETTINGS_PATH, ret);
    free(ps);
    return ret;
}

/*
 * The wanted settings of a section, its header first if there are any.
 */
static int writeKeys(struct parser *ps, const uint8_t section)
{
    bool started = false;
    int ret = 0;

    for (uint16_t id = 0; (id < SETTING_COUNT) && (ret == 0); id++) {
        if ((settings_section(id) != section) || !ps->wanted(id))
            continue;

        if (started == false) {
            snprintf(ps->line, sizeof(ps->line), "\n[%s]\n",
                     settings_sectionName(section));
            ret = put(ps, ps->line);
            started = true;
        }
        if (ret < 0)
            break;

        // One byte stays free for the newline
        size_t len = (size_t)snprintf(ps->line, sizeof(ps->line),
                                      "%s = ", settings_info(id)->name);
        formatValue(ps, id, ps->line + len, sizeof(ps->line) - len - 1);
        len = strlen(ps->line);
        ps->line[len] = '\n';
        ps->line[len + 1] = '\0';
        ret = put(ps, ps->line);
    }

    return ret;
}

int configFile_saveKeys(const char *dir, const char *path,
                        const settings_t *settings,
                        bool (*wanted)(const uint16_t id), const char *head)
{
    if (!fs_isMounted())
        return -ENODEV;

    struct parser *ps = calloc(1, sizeof(struct parser));
    if (ps == NULL)
        return -ENOMEM;

    // The parser only reads the settings while saving
    ps->settings = (settings_t *)settings;
    ps->wanted = wanted;
    int ret = textFile_create(&ps->file, dir, CONFIG_KEYS_TMP);
    if (ret == 0) {
        ret = put(ps, head);
        for (uint8_t sec = 0; (sec < SECTION_COUNT) && (ret == 0); sec++)
            ret = writeKeys(ps, sec);
        ret = textFile_commit(ps->file, CONFIG_KEYS_TMP, path, ret);
    }

    free(ps);
    return ret;
}
