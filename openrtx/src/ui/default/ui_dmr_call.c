/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_DMR

#include <stdio.h>
#include <string.h>
#include "core/dmr_call.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "ui/ui_default.h"

#define KEY_STAR_INDEX 10 ///< input_getPressedChar() of '*'.

/// The target typed in, ID 0 for the channel's contact.
static struct dmrCallTarget typed;

void _ui_dmrCallEnter(void)
{
    if (!dmrCall_getQuick(&state.channel, &typed))
        typed.id = 0;
}

static void setTarget(bool *sync_rtx)
{
    if (!rtx_isDmrMode(state.channel.mode))
        return;

    if (typed.id == 0)
        dmrCall_clearQuick();
    else if (dmrCall_setQuick(&state.channel, &typed) < 0)
        return;

    *sync_rtx = true;
}

bool _ui_dmrCallKey(const kbd_msg_t msg, bool *sync_rtx)
{
    if ((msg.keys & KEY_ESC) != 0) {
        if (msg.long_press || (typed.id == 0))
            return false;
        typed.id /= 10U;
        typed.timeslot = 0;
        return true;
    }
    if (msg.long_press)
        return true;

    if ((msg.keys & KEY_ENTER) != 0) {
        // The caller leaves the tools once the target is set
        setTarget(sync_rtx);
        return true;
    }

    if (!input_isCharPressed(msg))
        return true;

    const uint8_t key = input_getPressedChar(msg);
    if (key == KEY_STAR_INDEX) {
        typed.privateCall = !typed.privateCall;
    } else if (key < KEY_STAR_INDEX) {
        const uint32_t id = (typed.id * 10U) + key;
        if (id <= DMR_CALL_ID_MAX)
            typed.id = id;
        // The timeslot was that of the contact chosen before
        typed.timeslot = 0;
    }

    return true;
}

void _ui_drawDmrCall(void)
{
    const color_t color = theme_color(THEME_TEXT);
    const bool dmr = rtx_isDmrMode(state.channel.mode);
    char id[12] = "contact";
    point_t pos = layout.line1_pos;

    if (typed.id != 0)
        sniprintf(id, sizeof(id), "%lu", (unsigned long)typed.id);

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(dmr ? THEME_TEXT : THEME_WARNING),
                    _ui_lineWidth(), "%s", dmr ? "DMR call" : "Needs DMR");
    _ui_toolsRow(pos, false, typed.privateCall ? "Private" : "Talkgroup", id);
    pos.y += 2 * layout.menu_h;
    _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT, color,
                    _ui_lineWidth(), "* group/private");
    pos.y += layout.menu_h;
    _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT, color,
                    _ui_lineWidth(), "Empty: the contact");
}

bool _ui_dmrCallContact(const uint16_t pos)
{
    contact_t contact;

    if (!rtx_isDmrMode(state.channel.mode)
        || (cps_readContact(&contact, pos) < 0))
        return false;

    if (contact.mode == OPMODE_M17)
        return false;

    const struct dmrCallTarget target = {
        .id = contact.info.dmr.id,
        .privateCall = (contact.info.dmr.contactType == PRIVATE),
        .timeslot = cps_contactSlot(&contact),
    };

    return dmrCall_setQuick(&state.channel, &target) == 0;
}

const char *_ui_dmrTargetMark(const uint8_t kind)
{
    switch (kind) {
        case DMR_TARGET_QUICK:
            return ">";
        case DMR_TARGET_REPLY:
            return "Re ";
        default:
            return "";
    }
}

#endif // CONFIG_DMR
