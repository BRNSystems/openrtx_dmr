/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SELCALL

#include "core/settings_table.h"
#include "core/utils.h"
#include "ui/ui_default.h"

/*
 * Settings > Selcall: the 5-tone IDs of FM (docs/specs/selcall.md).
 */
const uint16_t ui_selcallSettings[] = {
    SETTING_SELCALL_STD,
    SETTING_SELCALL_WHEN,
    SETTING_SELCALL_ID,
    SETTING_SELCALL_RX,
    SETTING_FM_DATA_ID,
    SETTING_SAME_RX,
    SETTING_MARINE_RX,
    SETTING_SAME_PLACES,
    SETTING_SAME_SOUND,
    SETTING_MDC_TX,
    SETTING_MDC_ID,
    SETTING_MDC_DELAY,
    SETTING_DTMF_RX,
    SETTING_CODE_SQL,
    SETTING_DTMF_CODE,
    SETTING_CODE_SQL_HOLD,
    SETTING_CODE_SQL_BEEP,
};

const uint8_t ui_selcallSettingsNum = ARRAY_SIZE(ui_selcallSettings);

#endif
