/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_CHANNEL_TOOLS

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/cps_edit.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/state.h"
#include "core/theme.h"
#include "interfaces/cps_io.h"
#include "ui/ui_default.h"

/*
 * Find by name in Channels, Contacts or Banks, docs/specs/channel-tools.md.
 */

#define FIND_MAX 100   ///< Matches kept.
#define FIND_BATCH 256 ///< Records looked at in a pass of the UI thread.
#define FIND_OPENS 8   ///< Times a pass opens the codeplug, at most.
#define FIND_TEXT CPS_EDIT_NAME_MAX

/**
 * The search, on the heap while it is open.
 */
struct finder {
    uint16_t found[FIND_MAX];  ///< Positions, in ascending order.
    uint16_t next;             ///< Record to look at next.
    uint8_t count;             ///< Matches.
    uint8_t selected;          ///< The selected one.
    uint8_t kind;              ///< enum cpsKind.
    bool done;                 ///< Every record was looked at.
    char text[FIND_TEXT + 2U]; ///< As typed.
};

static struct finder *finder;

static enum cpsTable tableOf(const uint8_t kind)
{
    switch (kind) {
        case CPS_KIND_CHANNEL:
            return CPS_TABLE_CHANNELS;
        case CPS_KIND_CONTACT:
            return CPS_TABLE_CONTACTS;
        default:
            return CPS_TABLE_BANKS;
    }
}

static void restart(void)
{
    finder->next = 0;
    finder->count = 0;
    finder->selected = 0;
    // Without a text nothing is looked for
    finder->done = (finder->text[0] == '\0');
}

int _ui_findEnter(ui_state_t *ui_state, const uint8_t kind)
{
    // Left without its exit, by a low battery
    free(finder);
    finder = calloc(1, sizeof(*finder));
    if (finder == NULL)
        return -ENOMEM;

    finder->kind = kind;
    restart();
    ui_state->input_position = 0;
    ui_state->input_set = 0;
    ui_state->input_number = 0;
    ui_state->last_keypress = 0;
    state.ui_screen = CPS_FIND;
    return 0;
}

uint8_t _ui_findExit(void)
{
    const uint8_t kind = finder->kind;

    free(finder);
    finder = NULL;
    return kind;
}

bool _ui_findTick(void)
{
    if ((finder == NULL) || finder->done)
        return false;

    const struct cpsMatch match = { .station = NULL, .text = finder->text };
    const uint8_t before = finder->count;
    const uint32_t end = finder->next + (uint32_t)FIND_BATCH;

    for (uint8_t i = 0;
         (i < FIND_OPENS) && !finder->done && (finder->next < end); i++) {
        const int ret = cps_find(tableOf(finder->kind), &match, &finder->next,
                                 (uint16_t)(end - finder->next));

        if (ret >= 0)
            finder->found[finder->count++] = (uint16_t)ret;
        finder->done = ((ret < 0) && (ret != -EAGAIN))
                    || (finder->count == FIND_MAX);
    }

    return finder->done || (finder->count != before);
}

enum findResult _ui_findKey(const kbd_msg_t msg, uint16_t *pos)
{
    if (msg.keys == 0)
        return FIND_STAY;

    if (msg.keys & KEY_ESC) {
        if (msg.long_press || (finder->text[0] == '\0'))
            return FIND_LEAVE;
        _ui_textInputDel(finder->text);
        restart();
        return FIND_STAY;
    }

    if (input_isCharPressed(msg)) {
        if (!msg.long_press) {
            _ui_textInputKeypad(finder->text, FIND_TEXT, msg, false);
            restart();
        }
        return FIND_STAY;
    }

    if (finder->count == 0)
        return FIND_STAY;

    if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        if (finder->selected > 0)
            finder->selected--;
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        if ((finder->selected + 1U) < finder->count)
            finder->selected++;
    }

    *pos = finder->found[finder->selected];
    if (msg.keys & KEY_ENTER)
        return FIND_USE;
    if (msg.keys & KEY_F1)
        return FIND_EDIT;

    return FIND_STAY;
}

static int matchName(char *buf, uint8_t max_len, uint8_t index)
{
    const uint16_t pos = (index < finder->count) ? finder->found[index] : 0;
    union {
        channel_t channel;
        contact_t contact;
        bankHdr_t zone;
    } rec;
    const char *name;
    int ret;

    if (index >= finder->count)
        return -1;

    switch (finder->kind) {
        case CPS_KIND_CHANNEL:
            ret = cps_readChannel(&rec.channel, pos);
            name = rec.channel.name;
            break;
        case CPS_KIND_CONTACT:
            ret = cps_readContact(&rec.contact, pos);
            name = rec.contact.name;
            break;
        default:
            ret = cps_readBankHeader(&rec.zone, pos);
            name = rec.zone.name;
            break;
    }

    // Deleted meanwhile, over the host link
    snprintf(buf, max_len, "%.*s", CPS_STR_SIZE, (ret == 0) ? name : "?");
    return 0;
}

void _ui_drawFind(void)
{
    static const char *const names[] = {
        [CPS_KIND_CHANNEL] = "channel",
        [CPS_KIND_CONTACT] = "contact",
        [CPS_KIND_ZONE] = "zone",
    };
    const color_t color = theme_color(THEME_TEXT);

    gfx_clearScreen();
    if (finder->text[0] == '\0')
        _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                        color, _ui_lineWidth(), "Find %s", names[finder->kind]);
    else
        _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                        color, _ui_lineWidth(), "Find: %s_", finder->text);

    if (finder->count > 0) {
        _ui_drawMenuList(finder->selected, matchName);
        return;
    }

    const char *message = "Searching";
    if (finder->text[0] == '\0')
        message = "Type a name";
    else if (finder->done)
        message = "No match";
    gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER, color,
              "%s", message);
}

#endif // CONFIG_CHANNEL_TOOLS
