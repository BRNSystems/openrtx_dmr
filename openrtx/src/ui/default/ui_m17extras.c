/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/graphics.h"
#include "core/state.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

#ifdef CONFIG_M17_DEST
#include "core/m17_dest.h"

/**
 * The lines of the Destinations screen before the two lists.
 */
enum destRow {
    ROW_UNLINK = 0, ///< M17_CMD_UNLINK.
    ROW_INFO,       ///< M17_CMD_INFO.
    ROW_ECHO,       ///< M17_CMD_ECHO.
    ROW_SAVE_HEARD, ///< Add the last station heard.
    ROW_FIRST,      ///< First reflector.
};

static const char *const rowName[ROW_FIRST] = {
    [ROW_UNLINK] = "Unlink",
    [ROW_INFO] = "Info",
    [ROW_ECHO] = "Echo",
    [ROW_SAVE_HEARD] = "Save heard",
};

static const uint8_t rowCommand[ROW_SAVE_HEARD] = {
    [ROW_UNLINK] = M17_CMD_UNLINK,
    [ROW_INFO] = M17_CMD_INFO,
    [ROW_ECHO] = M17_CMD_ECHO,
};

static struct m17DestBook *book; ///< On the heap while the screen is open.
static const char *note;         ///< Shown in the title, NULL for none.

/*
 * The entry of a line past the commands, NULL for a command line.
 */
static const struct m17Dest *rowEntry(const size_t row)
{
    if (row < ROW_FIRST)
        return NULL;

    size_t i = row - ROW_FIRST;
    const size_t refl = book->count[M17_DEST_REFLECTORS];
    if (i < refl)
        return &book->entry[M17_DEST_REFLECTORS][i];

    i -= refl;
    if (i < book->count[M17_DEST_STATIONS])
        return &book->entry[M17_DEST_STATIONS][i];

    return NULL;
}

int _ui_m17DestEnter(void)
{
    // A screen left without its exit (low battery) frees the book here
    free(book);
    book = malloc(sizeof(*book));
    if (book == NULL)
        return -ENOMEM;

    int ret = m17dest_load(book);
    note = (ret == 0) ? NULL : "No file system";
    return 0;
}

void _ui_m17DestExit(void)
{
    free(book);
    book = NULL;
}

size_t _ui_m17DestCount(void)
{
    return ROW_FIRST + book->count[M17_DEST_REFLECTORS]
         + book->count[M17_DEST_STATIONS];
}

/*
 * A command sent at once needs no PTT; else the PTT sends it.
 */
static bool commandAllowed(const bool now)
{
    const bool blocked = now ? state_uiBlocksOwn() : state_uiBlocksPtt();

    return (state.channel.mode == OPMODE_M17) && !state.txDisable && !blocked
        && (state.channel.rx_only == false);
}

static void sendCommand(const uint8_t command, const struct m17Dest *refl,
                        bool *sync_rtx)
{
    char text[M17_DEST_CALL_SIZE];
    // Echo needs speech: always on the next PTT
    const bool now = (state.settings.m17CmdSend == M17_CMD_SEND_NOW)
                  && (command != M17_CMD_ECHO);

    if (commandAllowed(now) == false) {
        note = "Not in M17";
        return;
    }

    if (m17dest_commandText(command, refl, text) < 0)
        return;

    state_m17Command(text, now);
    note = now ? "Sent" : "On next PTT";
    *sync_rtx = true;
}

static void saveHeard(void)
{
    struct rtxM17Status st;
    rtx_getM17Status(&st);

    if (st.lastHeard[0] == '\0') {
        note = "Nobody heard";
        return;
    }

    int ret = m17dest_add(book, M17_DEST_STATIONS, st.lastHeard, 0);
    if (ret == -EEXIST)
        note = "Already there";
    else if (ret < 0)
        note = "List full";
    else
        note = (m17dest_save(book) == 0) ? "Saved" : "Not saved";
}

void _ui_m17DestSelect(const uint8_t row, bool *sync_rtx)
{
    if (row < ROW_SAVE_HEARD) {
        sendCommand(rowCommand[row], NULL, sync_rtx);
        return;
    }

    if (row == ROW_SAVE_HEARD) {
        saveHeard();
        return;
    }

    const struct m17Dest *dest = rowEntry(row);
    if (dest == NULL)
        return;

    m17dest_text(dest, state.settings.m17_dest);
    note = "Destination set";
    *sync_rtx = true;

    // Sent at once, a link goes out now; on the PTT it is the destination
    if ((dest->module != 0) && (state.settings.m17CmdSend == M17_CMD_SEND_NOW))
        sendCommand(M17_CMD_LINK, dest, sync_rtx);
}

void _ui_m17DestDelete(const uint8_t row)
{
    const struct m17Dest *dest = rowEntry(row);
    if (dest == NULL)
        return;

    const size_t refl = book->count[M17_DEST_REFLECTORS];
    const size_t i = row - ROW_FIRST;

    if (i < refl)
        m17dest_remove(book, M17_DEST_REFLECTORS, i);
    else
        m17dest_remove(book, M17_DEST_STATIONS, i - refl);

    note = (m17dest_save(book) == 0) ? "Removed" : "Not saved";
}

static int getEntry(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= _ui_m17DestCount())
        return -1;

    if (index < ROW_FIRST) {
        sniprintf(buf, max_len, "%s", rowName[index]);
        return 0;
    }

    char text[M17_DEST_CALL_SIZE];
    m17dest_text(rowEntry(index), text);
    sniprintf(buf, max_len, "%s", text);
    return 0;
}

static int getValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= _ui_m17DestCount())
        return -1;

    const struct m17Dest *dest = rowEntry(index);
    if (dest == NULL) {
        buf[0] = '\0';
        return 0;
    }

    char text[M17_DEST_CALL_SIZE];
    m17dest_text(dest, text);
    const bool current =
        strncmp(text, last_state.settings.m17_dest, sizeof(text)) == 0;
    sniprintf(buf, max_len, "%s%s", current ? "* " : "",
              (dest->module != 0) ? "Refl" : "Stn");
    return 0;
}

void _ui_drawM17Dest(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s",
              (note != NULL) ? note : "Destinations");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, getEntry,
                          getValue);
}
#endif // CONFIG_M17_DEST

#ifdef CONFIG_M17_BERT
void _ui_m17BertEnter(bool *sync_rtx)
{
    state.m17BertMode = M17_BERT_RX;
    state.m17BertGen++;
    *sync_rtx = true;
}

void _ui_m17BertExit(bool *sync_rtx)
{
    state.m17BertMode = M17_BERT_OFF;
    *sync_rtx = true;
}

void _ui_m17BertKey(const kbd_msg_t msg, bool *sync_rtx)
{
    if (msg.keys & KEY_ENTER) {
        state.m17BertGen++;
        *sync_rtx = true;
    } else if (msg.keys & KEY_HASH) {
        state.m17BertMode = (state.m17BertMode == M17_BERT_TX) ? M17_BERT_RX :
                                                                 M17_BERT_TX;
        *sync_rtx = true;
    }
}

/*
 * A rate as a percentage with three decimals, without floats.
 */
static void printRate(char *buf, const size_t size, const uint32_t num,
                      const uint32_t den)
{
    if (den == 0) {
        sniprintf(buf, size, "-");
        return;
    }

    const uint32_t milli = (uint32_t)(((uint64_t)num * 100000) / den);
    sniprintf(buf, size, "%lu.%03lu%%", (unsigned long)(milli / 1000),
              (unsigned long)(milli % 1000));
}

void _ui_drawM17Bert(void)
{
    struct rtxM17Status st;
    char ber[16];
    char chBer[16];

    rtx_getM17Status(&st);
    printRate(ber, sizeof(ber), st.bertErrors, st.bertBits);
    printRate(chBer, sizeof(chBer), st.bertErrors + st.bertCorrected,
              st.bertBits);

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "BERT %s",
              (last_state.m17BertMode == M17_BERT_TX) ? "TX" : "RX");
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_TEXT), "%s %lu fr",
              st.bertLocked ? "Locked" : "No lock",
              (unsigned long)st.bertFrames);
    gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_TEXT), "Bits %lu Err %lu",
              (unsigned long)st.bertBits, (unsigned long)st.bertErrors);
    gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_TEXT), "BER %s Ch %s", ber, chBer);
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Enter clear, # TX/RX");
}
#endif // CONFIG_M17_BERT
