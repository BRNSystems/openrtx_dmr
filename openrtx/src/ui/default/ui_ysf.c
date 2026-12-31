/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_YSF

#include "core/settings_table.h"
#include "core/utils.h"
#include "ui/ui_default.h"

const uint16_t ui_ysfSettings[] = {
    SETTING_YSF_DGID_TX,
    SETTING_YSF_DGID_RX,
};

const uint8_t ui_ysfSettingsNum = ARRAY_SIZE(ui_ysfSettings);

#endif // CONFIG_YSF
