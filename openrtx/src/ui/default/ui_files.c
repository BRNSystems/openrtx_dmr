/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_FILE_BROWSER

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/file_browser.h"
#include "core/fs.h"
#include "core/fs_path.h"
#include "core/graphics.h"
#include "core/input.h"
#ifdef CONFIG_VOICE_RECORDER
#include "core/rec_file.h"
#include "core/recorder.h"
#endif
#include "core/state.h"
#ifdef CONFIG_FILE_TRANSFER
#include "core/xfer.h"
#include "core/zone_share.h"
#include "interfaces/delays.h"
#endif
#include "core/voicePromptUtils.h"
#include "ui/ui_default.h"

#define FILES_ROWS_MAX 8     ///< Rows of a directory page, at most.
#define FILES_TEXT_CHUNK 320 ///< Bytes of a file read for one page.
#define FILES_PAGES_BACK 32  ///< Page offsets kept for going back.
#define FILES_ACTIONS_MAX 8  ///< Actions of an entry, at most.
#define PERCENT 100U

/**
 * Parts of the file browser screen.
 */
enum filesView {
    FILES_LIST = 0, ///< The directory.
    FILES_ACTIONS,  ///< What to do with the selected entry.
    FILES_CONFIRM,  ///< Delete or send the selected entry?
    FILES_RENAME,   ///< Its new name, typed.
    FILES_TEXT,     ///< A page of the selected file.
    FILES_EDIT,     ///< The selected file in the editor, ui_editor.c.
    FILES_IMAGE,    ///< The selected picture, ui_imageview.c.
};

/**
 * What can be done with an entry.
 */
enum filesAction {
    FILES_ACTION_VIEW = 0, ///< Show a file's text.
    FILES_ACTION_RENAME,   ///< Give it a new name.
    FILES_ACTION_DELETE,   ///< Remove it.
    FILES_ACTION_EDIT,     ///< Change a text file.
    FILES_ACTION_NEW_FILE, ///< Create a file in the directory and edit it.
    FILES_ACTION_NEW_DIR,  ///< Create a directory in the directory.
    FILES_ACTION_PLAY,     ///< Play a recording to the speaker.
    FILES_ACTION_SEND,     ///< Send a recording over the air.
    FILES_ACTION_XFER,     ///< Send a file, or those of a folder.
    FILES_ACTION_SHARE,    ///< Send a file to a talkgroup.
    FILES_ACTION_ZONE_IN,  ///< Import a zone file into the codeplug.
    FILES_ACTION_ZONE_OUT, ///< Write the current zone to /share.
};

/**
 * What the screen keeps, on the heap while it is open.
 */
struct fileBrowser {
    uint32_t pageBack[FILES_PAGES_BACK]; ///< Offsets of earlier pages.
    uint32_t textOffset;                 ///< Offset of the page shown.
    uint32_t textSize;                   ///< Bytes of the file viewed.
    uint32_t freeBytes;                  ///< Free space of the volume.
    struct fsInfo rows[FILES_ROWS_MAX];  ///< Entries of the page.
    char path[FS_PATH_MAX + 1];          ///< Directory listed.
    char entry[FS_PATH_MAX + 1];         ///< Path of the selection.
    char target[FS_PATH_MAX + 1];        ///< New path of a rename.
    char name[FS_NAME_MAX + 1];          ///< Name being typed.
    char text[FILES_TEXT_CHUNK + 1];     ///< The page's text.
    char error[FBROWSER_ERROR_TEXT];     ///< Last error, shown.
    uint32_t xferDst;                    ///< DMR ID or talkgroup of a file.
    uint8_t actions[FILES_ACTIONS_MAX];  ///< enum filesAction offered.
    uint16_t total;                      ///< Entries of the directory.
    uint16_t selected;                   ///< Entry selected.
    uint16_t first;                      ///< Entry of rows[0].
    uint16_t textLen;                    ///< Characters of the page.
    uint8_t rowCount;                    ///< Entries in rows.
    uint8_t view;                        ///< enum filesView.
    uint8_t actionCount;                 ///< Entries of actions.
    uint8_t action;                      ///< Action selected.
    uint8_t nameFor;                     ///< enum filesAction of the name.
    uint8_t confirmFor;                  ///< enum filesAction confirmed.
    uint8_t backHead;                    ///< Next slot of pageBack.
    uint8_t backCount;                   ///< Offsets in pageBack.
    uint8_t pixelShift;                  ///< Smooth scroll: rows' offset.
    int8_t glide;                        ///< Smooth scroll: direction.
    bool glideHeld;                      ///< Glide until the key is up.
    bool hasError;                       ///< error is shown.
};

/**
 * Where the viewer's text goes on the screen.
 */
struct textArea {
    int16_t x;      ///< Left edge.
    uint16_t maxX;  ///< Right edge, for the wrap.
    int16_t top;    ///< First row.
    int16_t bottom; ///< Last row.
};

/**
 * The rows above the entries of a directory.
 */
enum newRow {
    NEW_ROW_FILE = 0, ///< Create a file and edit it.
    NEW_ROW_DIR,      ///< Create a folder.
    NEW_ROWS,
};

static const char *const newRowNames[NEW_ROWS] = {
    [NEW_ROW_FILE] = "<new file>",
    [NEW_ROW_DIR] = "<new folder>",
};

static const char *const actionNames[] = {
    [FILES_ACTION_VIEW] = "View",         [FILES_ACTION_RENAME] = "Rename",
    [FILES_ACTION_DELETE] = "Delete",     [FILES_ACTION_EDIT] = "Edit",
    [FILES_ACTION_NEW_FILE] = "New file", [FILES_ACTION_NEW_DIR] = "New folder",
    [FILES_ACTION_PLAY] = "Play",         [FILES_ACTION_SEND] = "Send (TX)",
    [FILES_ACTION_XFER] = "Send file (TX)",
    [FILES_ACTION_SHARE] = "Send to group (TX)",
    [FILES_ACTION_ZONE_IN] = "Import zone",
    [FILES_ACTION_ZONE_OUT] = "Zone to file",
};

static void textArea(struct textArea *area)
{
    area->x = (int16_t)layout.horizontal_pad;
    area->maxX = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;
    area->top = (int16_t)(layout.top_h + 1);
    area->bottom = CONFIG_SCREEN_HEIGHT - 1;
}

#define GLIDE_PX 2 ///< Smooth scroll: pixels a UI cycle (25 ms).

/*
 * Height of a text row.
 */
static uint16_t rowHeight(const struct textArea *area)
{
    return gfx_measureText(layout.message_font, "x", (uint16_t)area->x,
                           area->maxX, 1);
}

/*
 * Characters of the first row of a text, its newline included.
 */
static size_t firstRow(const char *text, const size_t len,
                       const struct textArea *area)
{
    const uint16_t one = rowHeight(area);
    size_t count = 0;

    if ((len > 0) && (text[0] == '\n'))
        return 1;

    while ((count < len)
           && (gfx_measureText(layout.message_font, text, (uint16_t)area->x,
                               area->maxX, count + 1)
               <= one))
        count++;

    if ((count < len) && (text[count] == '\n'))
        count++;

    return count;
}

static bool textFits(const char *text, size_t count, void *arg)
{
    const struct textArea *area = arg;
    const uint16_t height = gfx_measureText(
        layout.message_font, text, (uint16_t)area->x, area->maxX, count);

    return height <= (uint16_t)(area->bottom - area->top);
}

static void showError(struct fileBrowser *fb, const int err)
{
    fbrowser_errorText(fb->error, err);
    fb->hasError = true;
}

/*
 * Rows of a page: the menu rows but the bottom one, kept for the free space.
 */
static uint8_t pageRows(void)
{
    uint8_t rows = _ui_menuRows();

    if (rows > 1)
        rows--;
    if (rows > FILES_ROWS_MAX)
        rows = FILES_ROWS_MAX;

    return rows;
}

/*
 * The list shows NEW_ROWS rows to create a file or a folder, then the
 * entries of the directory: fb->selected and fb->first count both, the
 * entries in fb->rows start at the entry dirFirst().
 */
static uint16_t listCount(const struct fileBrowser *fb)
{
    return fb->total + NEW_ROWS;
}

static uint16_t dirFirst(const struct fileBrowser *fb)
{
    return (fb->first > NEW_ROWS) ? (fb->first - NEW_ROWS) : 0;
}

static const struct fsInfo *entryAt(const struct fileBrowser *fb,
                                    const uint16_t index)
{
    if (index < NEW_ROWS)
        return NULL;

    const uint16_t row = index - NEW_ROWS - dirFirst(fb);
    return (row < fb->rowCount) ? &fb->rows[row] : NULL;
}

static const struct fsInfo *selectedRow(const struct fileBrowser *fb)
{
    return entryAt(fb, fb->selected);
}

static void announceSelected(const struct fileBrowser *fb)
{
    const struct fsInfo *row = selectedRow(fb);

    if ((state.settings.vpLevel < vpLow)
        || ((row == NULL) && (fb->selected >= NEW_ROWS)))
        return;

    vp_flush();
    vp_announceText((row != NULL) ? row->name : newRowNames[fb->selected],
                    vpqDefault);
    vp_play();
}

static void loadPage(struct fileBrowser *fb)
{
    const uint8_t shown = (fb->first < NEW_ROWS) ? (NEW_ROWS - fb->first) : 0;
    const uint8_t rows = pageRows();
    int ret = 0;

    if (rows > shown)
        ret = fbrowser_readPage(fb->path, dirFirst(fb), fb->rows, rows - shown);

    fb->rowCount = (ret > 0) ? (uint8_t)ret : 0;
    if (ret < 0)
        showError(fb, ret);
}

/*
 * List the directory again, keeping the selection on the same row number
 * or the last one.
 */
static void loadDir(struct fileBrowser *fb)
{
    const int count = fbrowser_count(fb->path);

    fb->total = (count > 0) ? (uint16_t)count : 0;
    fb->rowCount = 0;
    if (count < 0) {
        showError(fb, count);
        return;
    }

    // An empty directory selects <new file>
    if (fb->total == 0)
        fb->selected = NEW_ROW_FILE;
    if (fb->selected >= listCount(fb))
        fb->selected = listCount(fb) - 1;
    fb->first = fbrowser_pageFirst(fb->selected, pageRows());
    loadPage(fb);

    if (fbrowser_freeBytes(&fb->freeBytes) < 0)
        fb->freeBytes = 0;
}

static void selectEntry(struct fileBrowser *fb, const uint16_t index)
{
    const uint16_t first = fbrowser_pageFirst(index, pageRows());

    fb->selected = index;
    if (first != fb->first) {
        fb->first = first;
        loadPage(fb);
    }

    announceSelected(fb);
}

/*
 * The path of the selected entry, in fb->entry.
 */
static int selectedPath(struct fileBrowser *fb)
{
    const struct fsInfo *row = selectedRow(fb);

    if (row == NULL)
        return -ENOENT;

    return fspath_join(fb->entry, sizeof(fb->entry), fb->path, row->name);
}

static void enterDir(struct fileBrowser *fb)
{
    if (selectedPath(fb) < 0)
        return;

    memcpy(fb->path, fb->entry, sizeof(fb->path));
    fb->selected = NEW_ROWS;
    loadDir(fb);
    announceSelected(fb);
}

/*
 * A file the recorder plays and sends.
 */
static bool isRecording(const struct fsInfo *row)
{
#ifdef CONFIG_VOICE_RECORDER
    return (row->type == FS_TYPE_FILE) && recFile_isRecording(row->name);
#else
    (void)row;
    return false;
#endif
}

/*
 * The actions of the selected entry. Files and folders are created from
 * the rows at the top of the list.
 */
static void openActions(struct fileBrowser *fb)
{
    const struct fsInfo *row = selectedRow(fb);

    if (row == NULL)
        return;

    fb->actionCount = 0;
    if (isRecording(row)) {
        fb->actions[fb->actionCount++] = FILES_ACTION_PLAY;
        fb->actions[fb->actionCount++] = FILES_ACTION_SEND;
    } else if (row->type == FS_TYPE_FILE) {
        fb->actions[fb->actionCount++] = FILES_ACTION_VIEW;
        if (!_ui_isImage(row->name))
            fb->actions[fb->actionCount++] = FILES_ACTION_EDIT;
#ifdef CONFIG_FILE_TRANSFER
        fb->actions[fb->actionCount++] = FILES_ACTION_XFER;
        fb->actions[fb->actionCount++] = FILES_ACTION_SHARE;
        if (zoneShare_isZoneFile(row->name))
            fb->actions[fb->actionCount++] = FILES_ACTION_ZONE_IN;
#endif
    } else {
#ifdef CONFIG_FILE_TRANSFER
        fb->actions[fb->actionCount++] = FILES_ACTION_XFER;
        fb->actions[fb->actionCount++] = FILES_ACTION_SHARE;
        fb->actions[fb->actionCount++] = FILES_ACTION_ZONE_OUT;
#endif
    }
    fb->actions[fb->actionCount++] = FILES_ACTION_RENAME;
    fb->actions[fb->actionCount++] = FILES_ACTION_DELETE;
    fb->action = 0;
    fb->view = FILES_ACTIONS;
}

/*
 * Read and lay out the page of the viewed file starting at offset.
 */
static void loadText(struct fileBrowser *fb, const uint32_t offset)
{
    struct textArea area;
    struct fsFile *file;
    int len = fs_open(&file, fb->entry, FS_O_READ);

    fb->textOffset = offset;
    fb->textLen = 0;
    fb->text[0] = '\0';
    if (len < 0) {
        showError(fb, len);
        return;
    }

    len = fs_seek(file, offset);
    if (len == 0)
        len = fs_read(file, fb->text, FILES_TEXT_CHUNK);
    fs_close(file);
    if (len < 0) {
        showError(fb, len);
        return;
    }

    fbrowser_sanitize(fb->text, (size_t)len);
    textArea(&area);
    // Gliding, a row more shows partly below
    if (state.settings.textScroll == TEXT_SCROLL_SMOOTH)
        area.bottom += (int16_t)rowHeight(&area);
    fb->textLen = (uint16_t)fbrowser_pageBreak(
        fb->text, (size_t)len, (offset + (uint32_t)len) < fb->textSize,
        textFits, &area);
    fb->text[fb->textLen] = '\0';
}

static bool hasNextPage(const struct fileBrowser *fb)
{
    return (fb->textLen > 0) && ((fb->textOffset + fb->textLen) < fb->textSize);
}

static void nextPage(struct fileBrowser *fb)
{
    if (!hasNextPage(fb))
        return;

    fb->pageBack[fb->backHead] = fb->textOffset;
    fb->backHead = (fb->backHead + 1) % FILES_PAGES_BACK;
    if (fb->backCount < FILES_PAGES_BACK)
        fb->backCount++;

    loadText(fb, fb->textOffset + fb->textLen);
}

static void previousPage(struct fileBrowser *fb)
{
    if (fb->backCount == 0) {
        // Older than the pages kept: back to the start
        if (fb->textOffset > 0)
            loadText(fb, 0);
        return;
    }

    fb->backHead = (fb->backHead + FILES_PAGES_BACK - 1) % FILES_PAGES_BACK;
    fb->backCount--;
    loadText(fb, fb->pageBack[fb->backHead]);
}

static void firstPage(struct fileBrowser *fb)
{
    fb->backCount = 0;
    fb->backHead = 0;
    loadText(fb, 0);
}

/*
 * The page that ends the file: from a chunk before the end, after its first
 * newline, then forward until the end is on the page.
 */
static void lastPage(struct fileBrowser *fb)
{
    uint32_t offset = 0;

    if (fb->textSize > FILES_TEXT_CHUNK) {
        offset = fb->textSize - FILES_TEXT_CHUNK;
        loadText(fb, offset);
        offset += (uint32_t)fbrowser_skipLine(fb->text, fb->textLen);
    }

    fb->backCount = 0;
    fb->backHead = 0;
    loadText(fb, offset);
    while (hasNextPage(fb))
        nextPage(fb);
}

/*
 * Line scrolling: the start of the row after, or before, the first one
 * shown. The row before is found by laying the text out again from a line
 * start at most a chunk back.
 */
static void nextRow(struct fileBrowser *fb)
{
    struct textArea area;

    if (!hasNextPage(fb))
        return;

    textArea(&area);
    const size_t row = firstRow(fb->text, fb->textLen, &area);
    if (row > 0)
        loadText(fb, fb->textOffset + (uint32_t)row);
}

static void previousRow(struct fileBrowser *fb)
{
    struct textArea area;
    const uint32_t target = fb->textOffset;
    uint32_t base = 0;

    if (target == 0)
        return;

    textArea(&area);
    if (target > FILES_TEXT_CHUNK) {
        base = target - FILES_TEXT_CHUNK;
        loadText(fb, base);
        base += (uint32_t)fbrowser_skipLine(fb->text, fb->textLen);
    }

    // Rows from the line start until the one that ends at the target
    uint32_t row = base;
    loadText(fb, base);
    for (;;) {
        const size_t len = firstRow(fb->text, fb->textLen, &area);
        if ((len == 0) || ((row + len) >= target))
            break;
        row += (uint32_t)len;
        loadText(fb, row);
    }

    loadText(fb, row);
}

/*
 * Smooth scrolling: move the rows a few pixels; a whole row moves the text
 * itself. The glide stops at either end of the file.
 */
static bool glideStep(struct fileBrowser *fb)
{
    struct textArea area;

    textArea(&area);
    const uint8_t height = (uint8_t)rowHeight(&area);

    if (fb->glide > 0) {
        if (!hasNextPage(fb) && (fb->pixelShift == 0))
            return false;
        fb->pixelShift += GLIDE_PX;
        if (fb->pixelShift >= height) {
            // Let go, the glide ends on the row
            fb->pixelShift = fb->glideHeld ? fb->pixelShift - height : 0;
            nextRow(fb);
            return fb->glideHeld;
        }
        return true;
    }

    if ((fb->textOffset == 0) && (fb->pixelShift == 0))
        return false;
    if (fb->pixelShift >= GLIDE_PX) {
        fb->pixelShift -= GLIDE_PX;
        return (fb->pixelShift > 0) || fb->glideHeld;
    }
    previousRow(fb);
    fb->pixelShift = (uint8_t)(fb->pixelShift + height - GLIDE_PX);
    return true;
}

bool _ui_filesTick(ui_state_t *ui_state)
{
    struct fileBrowser *fb = ui_state->files;

    if ((fb == NULL) || (fb->view != FILES_TEXT) || (fb->glide == 0))
        return false;

    if (!glideStep(fb)) {
        fb->glide = 0;
        fb->glideHeld = false;
    }

    return true;
}

static void openText(struct fileBrowser *fb)
{
    struct fsInfo info;
    int ret = selectedPath(fb);

    if (ret == 0)
        ret = fs_stat(fb->entry, &info);
    if (ret < 0) {
        showError(fb, ret);
        fb->view = FILES_LIST;
        return;
    }

    fb->textSize = info.size;
    fb->view = FILES_TEXT;
    firstPage(fb);
}

static void startRename(ui_state_t *ui_state, struct fileBrowser *fb)
{
    const struct fsInfo *row = selectedRow(fb);
    const size_t len = strlen(row->name);

    // The old name in the keypad input, the next key adding to its end
    memcpy(fb->name, row->name, len + 1);
    ui_state->input_position = (uint8_t)(len - 1);
    ui_state->input_set = 0;
    ui_state->input_number = UINT8_MAX;
    ui_state->last_keypress = 1;
    fb->nameFor = FILES_ACTION_RENAME;
    fb->view = FILES_RENAME;
}

/*
 * The name of a new file or directory, typed from empty.
 */
static void startNew(ui_state_t *ui_state, struct fileBrowser *fb,
                     const uint8_t action)
{
    memset(fb->name, 0, sizeof(fb->name));
    ui_state->input_position = 0;
    ui_state->input_set = 0;
    ui_state->input_number = UINT8_MAX;
    ui_state->last_keypress = 0;
    fb->nameFor = action;
    fb->view = FILES_RENAME;
}

static void openEditor(struct fileBrowser *fb, const char *path)
{
    const int ret = _ui_editorOpen(path);

    if (ret < 0) {
        showError(fb, ret);
        fb->view = FILES_LIST;
        return;
    }

    fb->view = FILES_EDIT;
}

/*
 * View: a picture in the image viewer, anything else as text.
 */
static void openView(struct fileBrowser *fb)
{
    const struct fsInfo *row = selectedRow(fb);

    if ((row == NULL) || !_ui_isImage(row->name)) {
        openText(fb);
        return;
    }

    int ret = selectedPath(fb);
    if (ret == 0)
        ret = _ui_imageOpen(fb->entry);
    if (ret < 0) {
        showError(fb, ret);
        fb->view = FILES_LIST;
        return;
    }

    fb->view = FILES_IMAGE;
}

#ifdef CONFIG_FILE_TRANSFER
static uint32_t lastDestination; ///< DMR ID the last file went to.
static uint32_t lastGroup;       ///< Talkgroup the last one for many went to.

static bool isTransfer(const uint8_t action)
{
    return (action == FILES_ACTION_XFER) || (action == FILES_ACTION_SHARE);
}

/*
 * The DMR ID or the talkgroup a file goes to, typed with the number keys; the
 * last one is the start.
 */
static void startDestination(ui_state_t *ui_state, struct fileBrowser *fb,
                             const uint8_t action)
{
    const uint32_t before = (action == FILES_ACTION_SHARE) ? lastGroup :
                                                             lastDestination;

    memset(fb->name, 0, sizeof(fb->name));
    if (before != 0)
        snprintf(fb->name, sizeof(fb->name), "%lu", (unsigned long)before);

    const size_t len = strlen(fb->name);
    ui_state->input_position = (len > 0) ? (uint8_t)(len - 1) : 0;
    ui_state->input_set = 0;
    ui_state->input_number = UINT8_MAX;
    ui_state->last_keypress = (len > 0) ? 1 : 0;
    fb->nameFor = action;
    fb->view = FILES_RENAME;
}

static void showMessage(struct fileBrowser *fb, const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    vsnprintf(fb->error, sizeof(fb->error), fmt, args);
    va_end(args);
    fb->hasError = true;
}

static void zoneImport(struct fileBrowser *fb)
{
    struct zoneShareReport report;
    int ret = selectedPath(fb);

    fb->view = FILES_LIST;
    if (ret == 0)
        ret = zoneShare_import(fb->entry, &report);
    if (ret < 0)
        showError(fb, ret);
    else
        showMessage(fb, "Zone %u: +%u, %u had", (unsigned)report.zone,
                    (unsigned)report.added, (unsigned)report.reused);
}

static void zoneExport(struct fileBrowser *fb)
{
    char path[FS_PATH_MAX + 1];
    int ret = state.bank_enabled ? 0 : -ENOENT;

    fb->view = FILES_LIST;
    if (ret == 0)
        ret = zoneShare_export(state.bank, path, sizeof(path));
    loadDir(fb);
    if (ret < 0)
        showError(fb, ret);
    else
        showMessage(fb, "Saved %s", fspath_name(path));
}

/*
 * Send the selected file to a talkgroup.
 */
static int startShare(struct fileBrowser *fb)
{
    static const uint8_t percent[SHARE_SPARE_NUM] = {
        [SHARE_SPARE_25] = 25,
        [SHARE_SPARE_50] = 50,
        [SHARE_SPARE_100] = 100,
    };
    const uint8_t spare = state.settings.shareSpare;

    return xfer_share(fb->entry, fb->xferDst,
                      percent[(spare < SHARE_SPARE_NUM) ? spare : 0],
                      (uint32_t)getTick());
}

static void startTransfer(struct fileBrowser *fb)
{
    const bool share = (fb->confirmFor == FILES_ACTION_SHARE);
    int ret = selectedPath(fb);

    if (ret == 0)
        ret = xfer_canSend();
    if ((ret == 0) && share)
        ret = startShare(fb);
    else if (ret == 0)
        ret = xfer_send(fb->entry, fb->xferDst, (uint32_t)getTick());
    if (ret < 0) {
        if (ret == -ENOTSUP)
            showMessage(fb, "Needs DMR or M17");
        else if (ret == -EPERM)
            showMessage(fb, "TX off or no DMR ID");
        else
            showError(fb, ret);
        return;
    }

    if (share)
        lastGroup = fb->xferDst;
    else
        lastDestination = fb->xferDst;
    _ui_xferShow(FILE_BROWSER);
}
#endif

static void doAction(ui_state_t *ui_state, struct fileBrowser *fb)
{
    switch (fb->actions[fb->action]) {
        case FILES_ACTION_VIEW:
            openView(fb);
            break;
        case FILES_ACTION_EDIT:
            if (selectedPath(fb) == 0)
                openEditor(fb, fb->entry);
            break;
        case FILES_ACTION_RENAME:
            startRename(ui_state, fb);
            break;
        case FILES_ACTION_DELETE:
        case FILES_ACTION_SEND:
            fb->confirmFor = fb->actions[fb->action];
            fb->view = FILES_CONFIRM;
            break;
#ifdef CONFIG_FILE_TRANSFER
        case FILES_ACTION_XFER:
        case FILES_ACTION_SHARE:
            startDestination(ui_state, fb, fb->actions[fb->action]);
            break;
        case FILES_ACTION_ZONE_IN:
            zoneImport(fb);
            break;
        case FILES_ACTION_ZONE_OUT:
            zoneExport(fb);
            break;
#endif
#ifdef CONFIG_VOICE_RECORDER
        case FILES_ACTION_PLAY: {
            int ret = selectedPath(fb);
            if (ret == 0)
                ret = recorder_play(fb->entry);
            fb->view = FILES_LIST;
            if (ret < 0) {
                _ui_recorderErrorText(fb->error, ret);
                fb->hasError = true;
            }
            break;
        }
#endif
    }
}

/*
 * Send the selected recording, once confirmed: the recorder asks the rtx
 * thread for the transmission.
 */
static void sendSelected(struct fileBrowser *fb)
{
#ifdef CONFIG_VOICE_RECORDER
    int ret = selectedPath(fb);

    if (ret == 0)
        ret = recorder_send(fb->entry);
    if (ret < 0) {
        _ui_recorderErrorText(fb->error, ret);
        fb->hasError = true;
    }
#else
    (void)fb;
#endif
}

static void deleteSelected(struct fileBrowser *fb)
{
    int ret = selectedPath(fb);

    if (ret == 0)
        ret = fs_remove(fb->entry);

    loadDir(fb);
    if (ret < 0)
        showError(fb, ret);
}

static bool listKey(ui_state_t *ui_state, struct fileBrowser *fb,
                    const kbd_msg_t msg)
{
    const uint16_t count = listCount(fb);

    if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT)) {
        selectEntry(fb, (fb->selected > 0) ? (fb->selected - 1) : (count - 1));
    } else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT)) {
        selectEntry(fb, ((fb->selected + 1) < count) ? (fb->selected + 1) : 0);
    } else if (msg.keys & KEY_ENTER) {
        const struct fsInfo *row = selectedRow(fb);
        if (fb->selected == NEW_ROW_FILE)
            startNew(ui_state, fb, FILES_ACTION_NEW_FILE);
        else if (fb->selected == NEW_ROW_DIR)
            startNew(ui_state, fb, FILES_ACTION_NEW_DIR);
        else if ((row != NULL) && (row->type == FS_TYPE_DIR))
            enterDir(fb);
        else
            openActions(fb);
    } else if (msg.keys & KEY_HASH) {
#ifdef CONFIG_VOICE_RECORDER
        // While a recording plays or is sent, # stops it
        if (_ui_recorderStopPlaying())
            return true;
#endif
        openActions(fb);
    } else if (msg.keys & KEY_ESC) {
        if (strcmp(fb->path, "/") == 0)
            return false;

        fspath_parent(fb->path);
        fb->selected = NEW_ROWS;
        loadDir(fb);
        announceSelected(fb);
    }

    return true;
}

static void actionsKey(ui_state_t *ui_state, struct fileBrowser *fb,
                       const kbd_msg_t msg)
{
    if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT))
        fb->action = (fb->action + fb->actionCount - 1) % fb->actionCount;
    else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT))
        fb->action = (fb->action + 1) % fb->actionCount;
    else if (msg.keys & KEY_ENTER)
        doAction(ui_state, fb);
    else if (msg.keys & KEY_ESC)
        fb->view = FILES_LIST;
}

/*
 * Up or down in the mode of the text_scroll setting. Left and right always
 * turn a page.
 */
static void scrollKey(struct fileBrowser *fb, const kbd_msg_t msg,
                      const int8_t dir)
{
    const bool page = (msg.keys & (KEY_LEFT | KEY_RIGHT)) != 0;

    switch (page ? TEXT_SCROLL_PAGE : state.settings.textScroll) {
        case TEXT_SCROLL_LINE:
            if (dir > 0)
                nextRow(fb);
            else
                previousRow(fb);
            break;
        case TEXT_SCROLL_SMOOTH:
            fb->glide = dir;
            fb->glideHeld = msg.long_press;
            break;
        default:
            fb->pixelShift = 0;
            if (dir > 0)
                nextPage(fb);
            else
                previousPage(fb);
            break;
    }
}

static void textKey(struct fileBrowser *fb, const kbd_msg_t msg)
{
    // A key let go ends a glide held down, at the next whole row
    if (msg.keys == 0) {
        fb->glideHeld = false;
        return;
    }

    if ((msg.keys & KEY_DOWN) || (msg.keys & KEY_RIGHT)
        || (msg.keys & KNOB_RIGHT))
        scrollKey(fb, msg, 1);
    else if ((msg.keys & KEY_UP) || (msg.keys & KEY_LEFT)
             || (msg.keys & KNOB_LEFT))
        scrollKey(fb, msg, -1);
    else if (msg.keys & KEY_1)
        firstPage(fb);
    else if (msg.keys & KEY_9)
        lastPage(fb);
    else if (msg.keys & KEY_ESC)
        fb->view = FILES_LIST;
}

int _ui_filesEnter(ui_state_t *ui_state)
{
    struct fileBrowser *fb = calloc(1, sizeof(struct fileBrowser));

    if (fb == NULL)
        return -ENOMEM;

    strcpy(fb->path, "/");
    fb->selected = NEW_ROWS;
    ui_state->files = fb;
    if (fs_isMounted())
        loadDir(fb);

    return 0;
}

void _ui_filesExit(ui_state_t *ui_state)
{
    _ui_editorClose();
    _ui_imageClose();
    free(ui_state->files);
    ui_state->files = NULL;
}

bool _ui_filesKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    struct fileBrowser *fb = ui_state->files;

    // A release keeps the error on the screen until the next key
    if (msg.keys == 0)
        return true;

    fb->hasError = false;
    if (!fs_isMounted())
        return (msg.keys & KEY_ESC) == 0;

    switch (fb->view) {
        case FILES_LIST:
            return listKey(ui_state, fb, msg);
        case FILES_ACTIONS:
            actionsKey(ui_state, fb, msg);
            break;
        case FILES_CONFIRM:
            if (msg.keys & KEY_ENTER) {
                fb->view = FILES_LIST;
                if (fb->confirmFor == FILES_ACTION_SEND)
                    sendSelected(fb);
#ifdef CONFIG_FILE_TRANSFER
                else if (isTransfer(fb->confirmFor))
                    startTransfer(fb);
#endif
                else
                    deleteSelected(fb);
            } else if (msg.keys & KEY_ESC) {
                fb->view = FILES_LIST;
            }
            break;
        case FILES_TEXT:
            textKey(fb, msg);
            break;
        case FILES_EDIT:
            if (!_ui_editorKey(msg)) {
                _ui_editorClose();
                fb->view = FILES_LIST;
                loadDir(fb);
            }
            break;
        case FILES_IMAGE:
            if (!_ui_imageKey(msg)) {
                _ui_imageClose();
                fb->view = FILES_LIST;
            }
            break;
        default:
            break;
    }

    return true;
}

bool _ui_filesRenameNumeric(ui_state_t *ui_state)
{
    const struct fileBrowser *fb = ui_state->files;

    return (fb->view == FILES_RENAME)
        && ((fb->nameFor == FILES_ACTION_XFER)
            || (fb->nameFor == FILES_ACTION_SHARE));
}

char *_ui_filesRenameBuffer(ui_state_t *ui_state)
{
    struct fileBrowser *fb = ui_state->files;

    return (fb->view == FILES_RENAME) ? fb->name : NULL;
}

/*
 * Create the file or directory named in fb->target, never over an existing
 * one; a new file opens in the editor.
 */
static void createNew(struct fileBrowser *fb, int ret)
{
    struct fsInfo info;

    if ((ret == 0) && (fs_stat(fb->target, &info) == 0))
        ret = -EEXIST;

    if ((ret == 0) && (fb->nameFor == FILES_ACTION_NEW_DIR))
        ret = fs_mkdir(fb->target);

    loadDir(fb);
    if (ret < 0) {
        showError(fb, ret);
        return;
    }

    if (fb->nameFor == FILES_ACTION_NEW_FILE)
        openEditor(fb, fb->target);
}

void _ui_filesRenameEnd(ui_state_t *ui_state, const bool confirm)
{
    struct fileBrowser *fb = ui_state->files;
    int ret;

    fb->view = FILES_LIST;
    if (!confirm)
        return;

#ifdef CONFIG_FILE_TRANSFER
    if (isTransfer(fb->nameFor)) {
        // The DMR ID, then a confirmation: it transmits
        const unsigned long id = strtoul(fb->name, NULL, 10);

        if ((id == 0) || (id > 0xFFFFFF)) {
            showMessage(fb, "Not a DMR ID");
            return;
        }
        fb->xferDst = (uint32_t)id;
        fb->confirmFor = fb->nameFor;
        fb->view = FILES_CONFIRM;
        return;
    }
#endif
    ret = fspath_checkName(fb->name);
    if (ret == 0)
        ret = fspath_join(fb->target, sizeof(fb->target), fb->path, fb->name);

    if (fb->nameFor != FILES_ACTION_RENAME) {
        createNew(fb, ret);
        return;
    }

    if (ret == 0)
        ret = selectedPath(fb);
    if (ret == 0)
        ret = fbrowser_rename(fb->entry, fb->target);

    loadDir(fb);
    if (ret < 0)
        showError(fb, ret);
}

static void drawRow(const struct fsInfo *row, const point_t pos,
                    const bool selected)
{
    const color_t color = selected ? theme_color(THEME_BACKGROUND) :
                                     theme_color(THEME_TEXT);
    const uint16_t line = _ui_lineWidth();
    char size[FBROWSER_SIZE_TEXT] = "/";
    char name[FS_NAME_MAX + 1];
    uint16_t nameWidth;
    size_t len;

    if (selected) {
        const point_t rect = { 0, (int16_t)(pos.y - layout.menu_h + 3) };
        gfx_drawRect(rect, CONFIG_SCREEN_WIDTH, layout.menu_h,
                     theme_color(THEME_HIGHLIGHT), true);
    }

    if (row->type == FS_TYPE_FILE)
        fbrowser_sizeText(size, row->size);

    // The size whole on the right, the name in what is left
    nameWidth = line - gfx_getTextWidth(layout.menu_font, size)
              - (2 * gfx_getTextWidth(layout.menu_font, " "));
    len = gfx_fitText(layout.menu_font, row->name, nameWidth);
    memcpy(name, row->name, len);
    name[len] = '\0';
    gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, "%s", name);
    gfx_print(pos, layout.menu_font, TEXT_ALIGN_RIGHT, color, "%s", size);
}

static void drawNewRow(const char *name, const point_t pos, const bool selected)
{
    if (selected) {
        const point_t rect = { 0, (int16_t)(pos.y - layout.menu_h + 3) };
        gfx_drawRect(rect, CONFIG_SCREEN_WIDTH, layout.menu_h,
                     theme_color(THEME_HIGHLIGHT), true);
    }

    gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT,
              selected ? theme_color(THEME_BACKGROUND) :
                         theme_color(THEME_TEXT),
              "%s", name);
}

static void drawBottom(const struct fileBrowser *fb)
{
    char space[FBROWSER_SIZE_TEXT];

    if (fb->hasError) {
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", fb->error);
        return;
    }

#ifdef CONFIG_VOICE_RECORDER
    if (_ui_recorderPlaying()) {
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Playing: # stop");
        return;
    }
#endif

    fbrowser_sizeText(space, fb->freeBytes);
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s free", space);
}

static void drawList(const struct fileBrowser *fb)
{
    point_t pos = layout.line1_pos;

    _ui_printFittedTail(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_TEXT), _ui_lineWidth(), fb->path);

    for (uint16_t i = fb->first; i < listCount(fb); i++) {
        const struct fsInfo *row = entryAt(fb, i);
        const bool selected = (i == fb->selected);

        if (i < NEW_ROWS)
            drawNewRow(newRowNames[i], pos, selected);
        else if (row != NULL)
            drawRow(row, pos, selected);
        else
            break;
        pos.y += layout.menu_h;
    }

    drawBottom(fb);
}

/*
 * The name of an action for an entry.
 */
static const char *actionName(const struct fsInfo *row, const uint8_t action)
{
    if ((action == FILES_ACTION_XFER) && (row->type == FS_TYPE_DIR))
        return "Send files (TX)";

    return actionNames[action];
}

static void drawActions(const struct fileBrowser *fb)
{
    const struct fsInfo *row = selectedRow(fb);
    point_t pos = layout.line1_pos;

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", row->name);

    for (uint8_t i = 0; i < fb->actionCount; i++) {
        color_t color = theme_color(THEME_TEXT);
        if (i == fb->action) {
            const point_t rect = { 0, (int16_t)(pos.y - layout.menu_h + 3) };
            gfx_drawRect(rect, CONFIG_SCREEN_WIDTH, layout.menu_h,
                         theme_color(THEME_HIGHLIGHT), true);
            color = theme_color(THEME_BACKGROUND);
        }
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, "%s",
                  actionName(row, fb->actions[i]));
        pos.y += layout.menu_h;
    }
}

static void drawConfirm(const struct fileBrowser *fb)
{
    const struct fsInfo *row = selectedRow(fb);

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s",
              actionName(row, fb->confirmFor));
    _ui_printFitted(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s?", row->name);
#ifdef CONFIG_FILE_TRANSFER
    if (isTransfer(fb->confirmFor))
        gfx_print(layout.line3_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "to %s%lu (TX)",
                  (fb->confirmFor == FILES_ACTION_SHARE) ? "TG " : "",
                  (unsigned long)fb->xferDst);
#endif
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Enter: yes  Esc: no");
}

static void drawRename(const ui_state_t *ui_state, const struct fileBrowser *fb)
{
    const uint16_t width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2U);
    const uint16_t height =
        (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h)) / 2U;
    const point_t origin = { (CONFIG_SCREEN_WIDTH - width) / 2,
                             (CONFIG_SCREEN_HEIGHT - height) / 2 };
    const uint8_t fontHeight = gfx_getFontHeight(layout.message_font);
    const int16_t x = origin.x + 2;
    const uint16_t maxX = origin.x + width - 2U;
    const int16_t top = origin.y + 1;
    const int16_t bottom = origin.y + height - 1;
    const int16_t scroll = gfx_scrollOffsetForCursor(layout.message_font,
                                                     fb->name,
                                                     ui_state->input_position,
                                                     x, maxX, bottom - top);
    const point_t start = { x, (int16_t)(top + fontHeight - scroll) };

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", actionNames[fb->nameFor]);
    gfx_drawRect(origin, width, height, theme_color(THEME_TEXT), false);
    gfx_printBufferClipped(start, layout.message_font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT), fb->name, maxX, top,
                           bottom);
}

static void drawText(const struct fileBrowser *fb)
{
    const struct fsInfo *row = selectedRow(fb);
    struct textArea area;
    const uint32_t end = fb->textOffset + fb->textLen;
    const uint32_t percent = (fb->textSize > 0) ?
                                 ((end * PERCENT) / fb->textSize) :
                                 PERCENT;

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s %lu%%",
                    (row != NULL) ? row->name : "", (unsigned long)percent);

    if (fb->hasError) {
        gfx_print(layout.line3_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", fb->error);
        return;
    }

    textArea(&area);
    const point_t start = {
        area.x,
        (int16_t)(area.top + gfx_getFontHeight(layout.message_font)
                  - fb->pixelShift),
    };
    gfx_printBufferClipped(start, layout.message_font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT), fb->text, area.maxX,
                           area.top, area.bottom);
}

void _ui_drawFiles(const ui_state_t *ui_state)
{
    const struct fileBrowser *fb = ui_state->files;

    gfx_clearScreen();
    if (fb == NULL)
        return;

    if (!fs_isMounted()) {
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Files");
        gfx_print(layout.line3_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "No file system");
        return;
    }

    switch (fb->view) {
        case FILES_ACTIONS:
            drawActions(fb);
            break;
        case FILES_CONFIRM:
            drawConfirm(fb);
            break;
        case FILES_RENAME:
            drawRename(ui_state, fb);
            break;
        case FILES_TEXT:
            drawText(fb);
            break;
        case FILES_EDIT:
            _ui_drawEditor();
            break;
        case FILES_IMAGE:
            _ui_drawImage();
            break;
        default:
            drawList(fb);
            break;
    }
}

#endif // CONFIG_FILE_BROWSER
