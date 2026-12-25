/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_FILE_BROWSER

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "core/fs.h"
#include "core/fs_path.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/text_edit.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"

#define EDIT_WINDOW 320 ///< Characters drawn around the cursor.
#define EDIT_BEFORE 160 ///< Of them, at most before the cursor.
#define CURSOR_MARK '|' ///< Drawn at the cursor.
#define TMP_SUFFIX "~"  ///< Name of a file being saved.
#define KEY_STAR_INDEX 10
#define KEY_HASH_INDEX 11

/*
 * Symbols of each key, in the order of input_getPressedChar(): the digits,
 * then '*' and '#'. '#' starts a new line.
 */
static const char *const keySymbols[] = {
    " 0\n",    ".,?!1'\"",  "abc2ABC",           "def3DEF",
    "ghi4GHI", "jkl5JKL",   "mno6MNO",           "pqrs7PQRS",
    "tuv8TUV", "wxyz9WXYZ", "*-/+=:;()_@&%<>[]", "\n#",
};

/**
 * The editor, on the heap while it is open: the text follows the struct.
 */
struct editor {
    struct textEdit te;           ///< The text and its cursor.
    const char *note;             ///< Message on the bottom line.
    size_t escCursor;             ///< Cursor before the ESC's delete.
    char path[FS_PATH_MAX + 1];   ///< The file.
    char window[EDIT_WINDOW + 2]; ///< What is drawn, with the cursor.
    char escChar;                 ///< Character an ESC deleted, or 0.
    bool escDirty;                ///< dirty before that delete.
    bool confirmExit;             ///< Asking whether to save.
    char text[];                  ///< FILES_EDIT_MAX + 1 bytes.
};

static struct editor *ed;

/*
 * A text file is one without control bytes but tab, CR and newline.
 */
static bool isText(const char *buf, const size_t len)
{
    for (size_t i = 0; i < len; i++) {
        const uint8_t c = (uint8_t)buf[i];
        if ((c < 0x20) && (c != '\n') && (c != '\r') && (c != '\t'))
            return false;
        if (c == 0x7F)
            return false;
    }

    return true;
}

static int loadFile(void)
{
    struct fsFile *file;
    int ret = fs_open(&file, ed->path, FS_O_READ);

    if (ret == -ENOENT)
        return 0;
    if (ret < 0)
        return ret;

    ret = fs_size(file);
    if (ret > FILES_EDIT_MAX)
        ret = -EFBIG;
    else if (ret > 0)
        ret = fs_read(file, ed->text, (size_t)ret);
    fs_close(file);

    if (ret < 0)
        return ret;
    if (!isText(ed->text, (size_t)ret))
        return -EILSEQ;

    return ret;
}

int _ui_editorOpen(const char *path)
{
    free(ed);
    ed = calloc(1, sizeof(struct editor) + FILES_EDIT_MAX + 1);
    if (ed == NULL)
        return -ENOMEM;

    strncpy(ed->path, path, FS_PATH_MAX);
    const int len = loadFile();
    if (len < 0) {
        _ui_editorClose();
        return len;
    }

    textedit_init(&ed->te, ed->text, (size_t)len, FILES_EDIT_MAX);
    return 0;
}

void _ui_editorClose(void)
{
    free(ed);
    ed = NULL;
}

/*
 * Write the text under a temporary name, then rename it over the file, so a
 * power cut leaves the old file or the new one.
 */
static int saveFile(void)
{
    char tmp[FS_PATH_MAX + sizeof(TMP_SUFFIX)];
    struct fsFile *file;

    strcpy(tmp, ed->path);
    strcat(tmp, TMP_SUFFIX);
    if (strlen(tmp) > FS_PATH_MAX)
        return -ENAMETOOLONG;

    int ret = fs_open(&file, tmp, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);
    if (ret < 0)
        return ret;

    ret = fs_write(file, ed->te.buf, ed->te.len);
    const int closed = fs_close(file);
    if (ret >= 0)
        ret = closed;
    if (ret >= 0)
        ret = fs_rename(tmp, ed->path);
    if (ret < 0) {
        fs_remove(tmp);
        return ret;
    }

    ed->te.dirty = false;
    return 0;
}

static void save(void)
{
    textedit_commit(&ed->te);
    ed->note = (saveFile() == 0) ? "Saved" : "Not saved";
}

/*
 * ESC deletes; held, it leaves, putting back what its press deleted.
 */
static bool escKey(const kbd_msg_t msg)
{
    if (!msg.long_press) {
        ed->escChar = 0;
        if (ed->te.cursor > 0) {
            ed->escChar = ed->te.buf[ed->te.cursor - 1];
            ed->escCursor = ed->te.cursor;
            ed->escDirty = ed->te.dirty;
        }
        textedit_backspace(&ed->te);
        return true;
    }

    if ((ed->escChar != 0) && (ed->te.cursor == (ed->escCursor - 1))) {
        textedit_insert(&ed->te, ed->escChar);
        ed->te.dirty = ed->escDirty;
    }
    ed->escChar = 0;

    if (!ed->te.dirty)
        return false;

    ed->confirmExit = true;
    return true;
}

static bool confirmKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ENTER) {
        save();
        if (!ed->te.dirty)
            return false;
        ed->confirmExit = false;
    } else if (msg.keys & KEY_HASH) {
        return false;
    } else if (msg.keys & KEY_ESC) {
        ed->confirmExit = false;
    }

    return true;
}

bool _ui_editorKey(const kbd_msg_t msg)
{
    if (msg.keys == 0)
        return true;

    if (ed->confirmExit)
        return confirmKey(msg);

    ed->note = NULL;
    if (msg.keys & KEY_ESC)
        return escKey(msg);
    if (msg.long_press)
        return true;

    if (msg.keys & KEY_ENTER) {
        save();
    } else if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT)) {
        textedit_move(&ed->te, false);
    } else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT)) {
        textedit_move(&ed->te, true);
    } else if (msg.keys & KEY_LEFT) {
        textedit_moveLine(&ed->te, false);
    } else if (msg.keys & KEY_RIGHT) {
        textedit_moveLine(&ed->te, true);
    } else if (input_isCharPressed(msg)) {
        const uint8_t key = input_getPressedChar(msg);
        if ((key <= KEY_HASH_INDEX)
            && (textedit_tap(&ed->te, key, keySymbols[key], getTick(),
                             input_longPressMs())
                < 0))
            ed->note = "Full";
    }

    return true;
}

/*
 * The part of the text around the cursor, from the start of a line, with
 * the cursor mark in it. Returns the mark's index in the window.
 */
static size_t fillWindow(void)
{
    const struct textEdit *te = &ed->te;
    size_t from = (te->cursor > EDIT_BEFORE) ? (te->cursor - EDIT_BEFORE) : 0;

    from = textedit_lineStart(te, from);
    if ((te->cursor - from) > EDIT_BEFORE)
        from = te->cursor - EDIT_BEFORE;

    size_t before = te->cursor - from;
    size_t after = te->len - te->cursor;
    if ((before + after) > EDIT_WINDOW)
        after = EDIT_WINDOW - before;

    memcpy(ed->window, te->buf + from, before);
    ed->window[before] = CURSOR_MARK;
    memcpy(ed->window + before + 1, te->buf + te->cursor, after);
    ed->window[before + 1 + after] = '\0';

    // Tabs and CRs are drawn as spaces
    for (size_t i = 0; ed->window[i] != '\0'; i++) {
        if ((ed->window[i] == '\t') || (ed->window[i] == '\r'))
            ed->window[i] = ' ';
    }

    return before;
}

static void drawConfirm(void)
{
    gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Save changes?");
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Ent yes # no Esc back");
}

void _ui_drawEditor(void)
{
    gfx_clearScreen();
    if (ed == NULL)
        return;

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s%s",
                    fspath_name(ed->path), ed->te.dirty ? "*" : "");

    if (ed->confirmExit) {
        drawConfirm();
        return;
    }

    const int16_t x = (int16_t)layout.horizontal_pad;
    const uint16_t maxX = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;
    const int16_t top = (int16_t)(layout.top_h + 1);
    const int16_t bottom = (int16_t)(CONFIG_SCREEN_HEIGHT - layout.bottom_h);
    const size_t mark = fillWindow();
    const int16_t scroll = gfx_scrollOffsetForCursor(
        layout.message_font, ed->window, mark, (uint16_t)x, maxX, bottom - top);
    const point_t start = {
        x,
        (int16_t)(top + gfx_getFontHeight(layout.message_font) - scroll),
    };

    gfx_printBufferClipped(start, layout.message_font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT), ed->window, maxX, top,
                           bottom);
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s",
              (ed->note != NULL) ? ed->note : "Ent save, Esc del/exit");
}

#endif // CONFIG_FILE_BROWSER
