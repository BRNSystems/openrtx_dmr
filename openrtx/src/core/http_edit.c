/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The text editor of the web page, docs/specs/net-services.md, Editor.
 */

#include "core/http_rows.h"
#include "core/crc.h"
#include "core/net_guard.h"
#include "core/state.h"
#include "core/text_file.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define TMP_DIR "/config"
#define TMP_PATH TMP_DIR "/edit.tmp"
#define CHUNK 96         ///< Bytes of the file in a row.
#define STAMP_SIZE 18    ///< "-2147483648.65535", terminated.
#define TEXT_FIELD "&x=" ///< The last one: its text has no '&'.

static bool isText(const char *data, const size_t len)
{
    for (size_t i = 0; i < len; i++) {
        const uint8_t ch = data[i];
        if (((ch < ' ') && (ch != '\n') && (ch != '\r') && (ch != '\t'))
            || (ch == 0x7F))
            return false;
    }

    return true;
}

/*
 * Look through a file, or find that there is none yet.
 *
 * @param stamp: filled.
 * @return 0, -EINVAL if it cannot be edited, or the file system's error.
 */
static int inspect(const char *path, struct textStamp *stamp)
{
    char data[CHUNK];
    struct fsInfo info;
    struct fsFile *file;

    *stamp = (struct textStamp){ .size = -1, .crc = 0 };
    int ret = fs_stat(path, &info);
    if (ret == -ENOENT)
        return 0;
    if (ret < 0)
        return ret;
    if ((info.type != FS_TYPE_FILE) || (info.size > HTTP_EDIT_TEXT))
        return -EINVAL;

    ret = fs_open(&file, path, FS_O_READ);
    if (ret < 0)
        return ret;
    stamp->size = 0;
    while ((ret = fs_read(file, data, sizeof(data))) > 0) {
        if (isText(data, ret) == false) {
            ret = -EINVAL;
            break;
        }
        stamp->size += ret;
        stamp->crc = crc_ccittUpdate(stamp->crc, data, ret);
    }
    fs_close(file);

    return ret;
}

static void stampText(char *out, const struct textStamp *stamp)
{
    sniprintf(out, STAMP_SIZE, "%ld.%u", (long)stamp->size, stamp->crc);
}

/*
 * The path in the query, if the network gets it.
 */
static int queryPath(const struct httpPage *page, char *path)
{
    const int len = httpRow_query(page, "p", path, FS_PATH_MAX + 1);

    if (len <= 0)
        return -ENOENT;
    if ((path[len - 1] == '/') || (netGuard_pathOk(path) == false))
        return -EACCES;

    return 0;
}

/*
 * The text between the tags: as http_putEscaped(), with its lines.
 */
static void putText(struct httpText *t, char *text)
{
    while (true) {
        const size_t len = strcspn(text, "\n\t");
        const char end = text[len];
        const char separator[] = { end, '\0' };

        text[len] = '\0';
        http_putEscaped(t, text);
        http_put(t, separator);
        if (end == '\0')
            return;
        text += len + 1;
    }
}

/*
 * @return true if the text follows.
 */
static bool putStart(const struct httpPage *page, const char *path,
                     struct httpText *t)
{
    struct textStamp stamp;
    char text[STAMP_SIZE];

    http_put(t, "<p>");
    http_putEscaped(t, path);
    const int ret = inspect(path, &stamp);
    if (ret < 0) {
        http_printf(t, "<p>%s",
                    (ret == -EINVAL) ? "No text, or over 8000 bytes." :
                                       "It cannot be read.");
        return false;
    }

    stampText(text, &stamp);
    http_put(t, "<form method=\"post\" action=\"/radio/edit?p=");
    http_putUrl(t, path);
    http_printf(t,
                "\"><input type=\"hidden\" name=\"t\" value=\"%s\">"
                "<input type=\"hidden\" name=\"s\" value=\"%s\">"
                // The first new line after the tag is none of the text
                "<textarea name=\"x\" spellcheck=\"false\" "
                "style=\"width:100%%;height:60vh\">\n",
                page->token, text);
    return true;
}

bool httpEdit_allowed(const struct httpPage *page)
{
    return state.settings.netEdit && page->changes && (page->air == false)
        && httpPages_allowed(NET_PAGE_FILES);
}

bool httpEdit_row(struct httpPage *page, const uint32_t index,
                  struct httpText *t)
{
    char path[FS_PATH_MAX + 1];
    char data[CHUNK + 1];
    struct fsFile *file;

    const int found = queryPath(page, path);
    if (index == 0) {
        if (page->changes == false)
            http_put(t, "<p>Changes are off: on the radio, USB Network &#62; "
                        "Page may change.");
        else if (found == 0)
            return putStart(page, path, t);
        else
            http_printf(t,
                        "%s<form>File <input name=\"p\" value=\"/\"> "
                        "<button>Open</button></form>",
                        (found == -EACCES) ? "<p>This file is closed." : "");
        return false;
    }

    int len = fs_open(&file, path, FS_O_READ);
    if (len == 0) {
        len = fs_seek(file, page->cursor);
        if (len == 0)
            len = fs_read(file, data, CHUNK);
        fs_close(file);
    }
    if (len <= 0) {
        http_put(t, "</textarea><p><button>Save</button></form>");
        return false;
    }

    data[len] = '\0';
    putText(t, data);
    page->cursor += len;
    return true;
}

/*
 * Write the encoded text. Browsers end its lines with CR LF.
 */
static int writeText(struct fsFile *file, const char *in, const char *end)
{
    char data[CHUNK];
    size_t len = 0;
    size_t total = 0;

    while (in < end) {
        char ch = *in++;

        if (ch == '+') {
            ch = ' ';
        } else if (ch == '%') {
            const int high = ((end - in) >= 2) ? http_hexDigit(in[0]) : -1;
            const int low = (high >= 0) ? http_hexDigit(in[1]) : -1;
            if (low < 0)
                return -EINVAL;
            ch = (char)((high << 4) | low);
            in += 2;
        }
        if (ch != '\r')
            data[len++] = ch;
        if ((len < sizeof(data)) && (in < end))
            continue;

        total += len;
        if ((isText(data, len) == false) || (total > HTTP_EDIT_TEXT))
            return -EINVAL;
        const int ret = fs_write(file, data, len);
        if (ret < 0)
            return ret;
        len = 0;
    }

    return 0;
}

int httpEdit_post(const struct httpPage *page, const char *form,
                  const size_t len)
{
    const size_t mark = sizeof(TEXT_FIELD) - 1;
    char path[FS_PATH_MAX + 1];
    char seen[STAMP_SIZE];
    char now[STAMP_SIZE];
    struct textStamp stamp;
    struct fsFile *file;

    int ret = queryPath(page, path);
    if (ret < 0)
        return ret;

    size_t text = 0;
    while (((text + mark) <= len)
           && (memcmp(form + text, TEXT_FIELD, mark) != 0))
        text++;
    if (((text + mark) > len)
        || (http_formValue(form, text, "s", seen, sizeof(seen)) < 0))
        return -EINVAL;

    // A write stops the processor for too long
    if (rtx_isTransmitting())
        return -EBUSY;
    ret = inspect(path, &stamp);
    if (ret < 0)
        return ret;
    stampText(now, &stamp);
    if (strcmp(now, seen) != 0)
        return -EEXIST;

    ret = textFile_create(&file, TMP_DIR, TMP_PATH);
    if (ret < 0)
        return ret;
    ret = writeText(file, form + text + mark, form + len);
    return textFile_commit(file, TMP_PATH, path, ret);
}
