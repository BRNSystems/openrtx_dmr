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
#include "core/state.h"
#include "core/utils.h"
#include "ui/ui_default.h"

/*
 * Settings > Security and the power-on lock (docs/specs/pin-lock.md).
 */
const uint16_t ui_securitySettings[] = {
    SETTING_PIN,
#ifdef CONFIG_TX_LOCK
    SETTING_TX_LOCK,
#endif
#ifdef CONFIG_AUTO_TX
    SETTING_AUTO_TX_MINUTE,
    SETTING_AUTO_TX_HOUR,
#endif
    SETTING_BLACKOUT,
    SETTING_AUTO_LOCK,
    SETTING_LOCK_PTT,
#ifdef CONFIG_STANDBY
    SETTING_STANDBY,
    SETTING_STANDBY_TIME,
    SETTING_STANDBY_TX,
    SETTING_STANDBY_START,
    SETTING_STANDBY_PIN,
#endif
#ifdef CONFIG_RX_SAVE
    SETTING_RX_SAVE,
    SETTING_RX_SAVE_SLEEP,
#endif
#ifdef CONFIG_SAFE_START
    SETTING_SAFE_START,
    SETTING_SAFE_START_TIME,
    SETTING_SAFE_START_VOLUME,
#endif
#ifdef CONFIG_IDLE_OFF
    SETTING_IDLE_OFF,
    SETTING_IDLE_OFF_RX,
#endif
};

const uint8_t ui_securitySettingsNum = ARRAY_SIZE(ui_securitySettings);

bool _ui_autoLockDue(const long long idleMs)
{
    static const uint16_t seconds[AUTO_LOCK_NUM] = {
        [AUTO_LOCK_10S] = 10,
        [AUTO_LOCK_30S] = 30,
        [AUTO_LOCK_1M] = 60,
        [AUTO_LOCK_5M] = 300,
    };
    const uint8_t choice = state.settings.autoLock;

    if ((choice == AUTO_LOCK_OFF) || (choice >= AUTO_LOCK_NUM))
        return false;

    return idleMs >= (seconds[choice] * 1000LL);
}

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
