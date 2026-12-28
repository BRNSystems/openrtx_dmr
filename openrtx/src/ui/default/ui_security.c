/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_PIN_LOCK

#include <string.h>

#include "core/graphics.h"
#include "core/settings_table.h"
#include "core/utils.h"
#include "ui/ui_default.h"

/*
 * Settings > Security and the power-on lock (docs/specs/pin-lock.md).
 */
const uint16_t ui_securitySettings[] = {
    SETTING_PIN,
    SETTING_BLACKOUT,
};

const uint8_t ui_securitySettingsNum = ARRAY_SIZE(ui_securitySettings);

void _ui_drawPinLock(const ui_state_t *ui_state)
{
    static const char stars[SETTINGS_PIN_MAX + 1] = "********";
    const int typed = (int)strlen(ui_state->pin_entry);

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Locked");
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s",
              ui_state->pin_wrong ? "Wrong PIN" : "Enter PIN");
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%.*s_", typed, stars);
}

#endif
