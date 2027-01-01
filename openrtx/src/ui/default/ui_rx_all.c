/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_RX_ALL

#include "core/graphics.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

const uint16_t ui_rxAllSettings[] = {
    SETTING_RX_ALL,
    SETTING_RX_ALL_HOLD,
    SETTING_RX_ALL_FM,
};

const uint8_t ui_rxAllSettingsNum = ARRAY_SIZE(ui_rxAllSettings);

/*
 * Whether the mode in use shows a call on its own line. The fields of modes
 * the target does not have are missing.
 */
static bool hasCall(const rtxStatus_t *status)
{
    switch (status->opMode) {
#ifdef CONFIG_DMR
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return status->dmrRxActive && (status->dmrRxSrc != 0);
#endif
#ifdef CONFIG_YSF
        case OPMODE_YSF:
            return status->ysfRxActive != 0;
#endif
#ifdef CONFIG_NXDN
        case OPMODE_NXDN:
            return status->nxdnRxActive != 0;
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
            return status->dstarRxActive != 0;
#endif
#ifdef CONFIG_P25
        case OPMODE_P25:
            return status->p25RxActive != 0;
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:
            return status->lsfOk;
#endif
        default:
            return false;
    }
}

bool _ui_drawRxAllInfo(const ui_state_t *ui_state, uint8_t *mode)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    if ((status.rxAllHome == 0) || (status.opMode == status.rxAllHome))
        return false;

    if (hasCall(&status)) {
        *mode = status.opMode;
        return false;
    }

#ifdef CONFIG_RSSI_CAL
    if (_ui_drawSquelch(ui_state, layout.line2_pos, layout.line2_font))
        return true;
#endif

    // While it searches: in what the PTT sends
    const bool searches = (status.opMode == OPMODE_DETECT);
    const uint8_t shown = searches ? status.rxAllHome : status.opMode;
    _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "ALL %s%s %lddBm",
                    searches ? "TX " : "RX ", _ui_modeName(shown),
                    (long)last_state.rssi);
    return true;
}

#endif // CONFIG_RX_ALL
