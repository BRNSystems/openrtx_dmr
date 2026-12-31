/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_DSTAR

#include <stdio.h>
#include "core/graphics.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

const uint16_t ui_dstarSettings[] = {
    SETTING_DSTAR_UR,   SETTING_DSTAR_RPT1,   SETTING_DSTAR_RPT2,
    SETTING_DSTAR_TEXT, SETTING_DSTAR_SUFFIX, SETTING_DSTAR_TX,
};

const uint8_t ui_dstarSettingsNum = ARRAY_SIZE(ui_dstarSettings);

/*
 * Whom the PTT calls, or why it does not.
 */
static void drawIdle(const rtxStatus_t *status)
{
    const settings_t *s = &last_state.settings;
    const char *via = (s->dstarRpt1[0] != '\0') ? " via " : "";
    char text[40];

    if (s->dstarTx == 0)
        sniprintf(text, sizeof(text), "D-STAR RX only");
    else if (status->source_address[0] == '\0')
        sniprintf(text, sizeof(text), "D-STAR RX: no callsign");
    else
        sniprintf(text, sizeof(text), "D-STAR %s%s%s",
                  status->destination_address, via, s->dstarRpt1);

    _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", text);
}

/*
 * The second line of a call: the message once it has come, else whom it is
 * for and the repeater it comes from.
 */
static void drawDetails(const rtxStatus_t *status, const color_t color)
{
    const uint16_t width = _ui_lineWidthBeside(layout.line2_symbol_size,
                                               SYMBOL_CALL_RECEIVED);

    if (status->dstarRxData)
        _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_WARNING), width, "%s data: no voice",
                        status->dstarRxUr);
    else if (status->dstarRxText[0] != '\0')
        _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        color, width, "%s", status->dstarRxText);
    else
        _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        color, width, "%s%s%s", status->dstarRxUr,
                        (status->dstarRxVia[0] != '\0') ? " via " : "",
                        status->dstarRxVia);
}

void _ui_drawDstarInfo(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    if (status.dstarRxActive == 0) {
        drawIdle(&status);
        return;
    }

    const color_t color = theme_color(status.dstarRxUrgent ? THEME_WARNING :
                                                             THEME_TEXT);
    const char *caller = status.dstarRxMy;

    gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size, TEXT_ALIGN_LEFT,
                   color, SYMBOL_CALL_MADE);
    _ui_printFitted(
        layout.line1_pos, layout.line2_font, TEXT_ALIGN_CENTER, color,
        _ui_lineWidthBeside(layout.line1_symbol_size, SYMBOL_CALL_MADE),
        "%s%s%s", (caller[0] != '\0') ? caller : "Caller unknown",
        (status.dstarRxSuffix[0] != '\0') ? "/" : "", status.dstarRxSuffix);

    gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                   color, SYMBOL_CALL_RECEIVED);
    drawDetails(&status, color);
}

#endif // CONFIG_DSTAR
