/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_PARROT

#include "core/settings.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"

/*
 * Tools > More tools > Relay: the settings of what the radio sends again by
 * itself, docs/specs/parrot.md.
 */

static const uint16_t options[] = {
    SETTING_PARROT,      SETTING_PARROT_PAUSE,    SETTING_PARROT_ID,
    SETTING_GATEWAY,     SETTING_GATEWAY_CHANNEL, SETTING_RELAY_TIME,
    SETTING_RELAY_SHARE, SETTING_HOTSPOT_TX,
};

static uint8_t option;

const char *_ui_relayMark(void)
{
    const bool voice = last_state.settings.parrot != RELAY_OFF;
    const bool text = last_state.settings.gateway != RELAY_OFF;

    if (voice && text)
        return "P+GW";
    if (voice)
        return "PAR";
    return text ? "GATE" : NULL;
}

/*
 * Digits type the number of the channel, '#' clears it.
 */
static void typeChannel(const kbd_msg_t msg)
{
    int64_t value = 0;

    if (!input_isCharPressed(msg)
        || (options[option] != SETTING_GATEWAY_CHANNEL))
        return;

    const uint8_t key = input_getPressedChar(msg);
    settings_getNumber(&state.settings, SETTING_GATEWAY_CHANNEL, &value);
    if (key < 10)
        value = ((value * 10) + key) % 10000;
    else
        value = 0;
    settings_setNumber(&state.settings, SETTING_GATEWAY_CHANNEL, value);
}

static int enter(void)
{
    option = 0;
    return 0;
}

static bool onKey(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    option = _ui_fieldMove(option, ARRAY_SIZE(options), msg);
    if (msg.keys & (KEY_ENTER | KEY_RIGHT))
        _ui_settingsListChange(options[option], true);
    else if (msg.keys & KEY_LEFT)
        _ui_settingsListChange(options[option], false);
    else
        typeChannel(msg);

    return true;
}

static void optionRow(const size_t index, char *left, char *right,
                      const size_t size)
{
    _ui_settingsListLabel(left, (uint8_t)size, options[index]);
    _ui_settingsListValue(right, (uint8_t)size, options[index]);
}

static void draw(void)
{
    _ui_fieldList(ui_relayTool.name, ARRAY_SIZE(options), option, optionRow);
}

const struct fieldTool ui_relayTool = {
    .name = "Relay",
    .enter = enter,
    .key = onKey,
    .draw = draw,
};

#endif // CONFIG_PARROT
