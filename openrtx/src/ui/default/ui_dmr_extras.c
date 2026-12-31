/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_DMR

#include "core/settings_table.h"
#include "core/utils.h"
#include "ui/ui_default.h"

/*
 * Settings > DMR Extras: talker alias, call alert, radio check, emergency
 * and the colour code finder (docs/specs/dmr-extras.md). The mic gain of
 * DMR is in Settings > DMR, that of FM in Settings > FM.
 */
const uint16_t ui_dmrExtrasSettings[] = {
    SETTING_DMR_REPLY,          SETTING_DMR_ADMIT,
    SETTING_DMR_TONES,          SETTING_DMR_ALIAS_TX,
    SETTING_DMR_CALL_ALERT_ACK, SETTING_DMR_RADIO_CHECK_REPLY,
    SETTING_DMR_EMERGENCY,      SETTING_DMR_CC_FINDER,
    SETTING_DMR_DATA_ACK,       SETTING_USB_NET_TX,
    SETTING_DMR_UDP_COMPRESS,   SETTING_DMR_PING_REPLY,
    SETTING_DMR_PREAMBLE,
#ifdef CONFIG_DMR_ROAM
    SETTING_DMR_ROAM,           SETTING_DMR_ROAM_WAKE,
#endif
};

const uint8_t ui_dmrExtrasSettingsNum = ARRAY_SIZE(ui_dmrExtrasSettings);

#endif
