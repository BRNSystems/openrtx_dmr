/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_FILE_TRANSFER

#include <stdio.h>
#include <string.h>
#include "core/file_browser.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/state.h"
#include "core/xfer.h"
#include "ui/ui_default.h"

#define BAR_HEIGHT 10    ///< Pixels of the progress bar.
#define PERCENT 100U
#define FILES_TEXT 32    ///< Bytes of "File 255/255, 255 refused".

static uint8_t backScreen = MAIN_VFO; ///< Where the screen goes back to.
static uint32_t shownGeneration;      ///< Transfers whose end was shown.
static uint16_t shownChunk;           ///< Progress last drawn.
static uint8_t shownState;
static uint8_t shownRetries;
static bool shownWaiting;

static bool onMainScreen(void)
{
    return (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
}

void _ui_xferShow(const uint8_t back)
{
    backScreen = ((back == MAIN_VFO) || (back == MAIN_MEM)) ? back : MAIN_VFO;
    state.ui_screen = XFER_PROGRESS;
}

bool _ui_xferTick(void)
{
    struct xferStatus st;

    xfer_status(&st);
    if (state.ui_screen != XFER_PROGRESS) {
        // A transfer under way, or whose end was not shown, takes a main
        // screen; elsewhere it waits
        const bool ended = (st.state == FILEXFER_DONE)
                        || (st.state == FILEXFER_FAILED);
        const bool news = (st.state == FILEXFER_ACTIVE)
                       || (ended && (st.generation != shownGeneration));

        if (news && onMainScreen()) {
            _ui_xferShow(state.ui_screen);
            return true;
        }
        return false;
    }

    const bool changed = (st.chunk != shownChunk) || (st.state != shownState)
                      || (st.retries != shownRetries)
                      || (st.waiting != shownWaiting);
    shownChunk = st.chunk;
    shownState = st.state;
    shownRetries = st.retries;
    shownWaiting = st.waiting;

    return changed;
}

void _ui_xferKey(const kbd_msg_t msg)
{
    struct xferStatus st;

    xfer_status(&st);
    if (st.state == FILEXFER_ACTIVE) {
        if (msg.keys & KEY_ESC)
            xfer_cancel();
        return;
    }

    if (msg.keys & (KEY_ESC | KEY_ENTER)) {
        shownGeneration = st.generation;
        xfer_dismiss();
        state.ui_screen = backScreen;
    }
}

static const char *title(const struct xferStatus *st)
{
    const bool send = (st->direction == XFER_SEND);

    switch (st->state) {
        case FILEXFER_ACTIVE:
            if (st->waiting)
                return "Asking again";
            return send ? "Sending" : "Receiving";
        case FILEXFER_DONE:
            return send ? "Sent" : "Received";
        default:
            return "Transfer failed";
    }
}

void _ui_drawXfer(void)
{
    struct xferStatus st;
    char text[FILES_TEXT];

    xfer_status(&st);
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", title(&st));
    _ui_printFitted(layout.line1_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", st.name);
    gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s %lu",
              (st.direction == XFER_RECEIVE) ? "from" :
              st.group                       ? "to TG" :
                                               "to",
              (unsigned long)st.peer);

    if (st.state == FILEXFER_FAILED) {
        fbrowser_errorText(text, st.error);
        gfx_print(layout.line3_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", text);
    } else {
        const uint16_t width = CONFIG_SCREEN_WIDTH
                             - (2U * layout.horizontal_pad);
        const uint32_t done = (st.state == FILEXFER_DONE) ? st.count :
                                                            st.chunk;
        const uint32_t fill = (st.count > 0) ? ((width * done) / st.count) : 0;
        const point_t bar = { (int16_t)layout.horizontal_pad,
                              (int16_t)(layout.line3_pos.y - BAR_HEIGHT) };

        gfx_drawRect(bar, width, BAR_HEIGHT, theme_color(THEME_TEXT), false);
        if (fill > 0)
            gfx_drawRect(bar, (uint16_t)fill, BAR_HEIGHT,
                         theme_color(THEME_GOOD), true);
        if (st.group)
            gfx_print(layout.line4_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_TEXT), "%u/%u", (unsigned)done,
                      (unsigned)st.count);
        else
            gfx_print(layout.line4_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_TEXT), "%u/%u  retries %u",
                      (unsigned)done, (unsigned)st.count,
                      (unsigned)st.retries);
    }

    const char *esc = (st.state == FILEXFER_ACTIVE) ? "Esc: cancel" :
                                                      "Esc: close";
    if (st.refused > 0)
        snprintf(text, sizeof(text), "File %u/%u, %u refused", st.file,
                 st.files, st.refused);
    else if (st.files > 0)
        snprintf(text, sizeof(text), "File %u/%u  %s", st.file, st.files, esc);
    else
        snprintf(text, sizeof(text), "%s", esc);
    _ui_printFitted(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", text);
}

#endif // CONFIG_FILE_TRANSFER
