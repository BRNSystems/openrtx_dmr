/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_NXDN

#include <stdio.h>
#include "core/graphics.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

const uint16_t ui_nxdnSettings[] = {
    SETTING_NXDN_RATE, SETTING_NXDN_RX_RAN, SETTING_NXDN_TX_RAN,
    SETTING_NXDN_ID,   SETTING_NXDN_DEST,   SETTING_NXDN_PRIVATE,
};

const uint8_t ui_nxdnSettingsNum = ARRAY_SIZE(ui_nxdnSettings);

/*
 * NXDN::CallType and NXDN::Cipher, by value.
 */
static const char *const callTypes[] = {
    "All", "Group", "Call", "Call", "Private", "Call", "Phone", "Phone",
};
static const char *const cipherNames[] = { "", "scrambled", "DES", "AES" };

/*
 * Whom the PTT calls, or why it does not.
 */
static void drawIdle(const rtxStatus_t *status)
{
    const char *rate = status->nxdnRate ? "96" : "48";
    char text[32];

    if (status->nxdnOwnId == 0)
        sniprintf(text, sizeof(text), "NXDN%s RX only: no ID", rate);
    else if (status->nxdnDstId == NXDN_ID_ALL)
        sniprintf(text, sizeof(text), "NXDN%s all RAN %u", rate,
                  status->nxdnRan);
    else
        sniprintf(text, sizeof(text), "NXDN%s %s%u RAN %u", rate,
                  status->nxdnPrivate ? "P" : "TG", status->nxdnDstId,
                  status->nxdnRan);

    _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", text);
}

/*
 * What has to be known of a call besides the IDs: that it is an emergency, or
 * why nothing is heard. NULL for an ordinary one.
 */
static const char *callNotice(const rtxStatus_t *status)
{
    if (status->nxdnRxCipher != 0)
        return cipherNames[status->nxdnRxCipher];
    if (status->nxdnRxFullRate)
        return "full rate";
    return NULL;
}

void _ui_drawNxdnInfo(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    if (status.nxdnRxActive == 0) {
        drawIdle(&status);
        return;
    }

    const char *notice = callNotice(&status);
    const color_t color = theme_color(status.nxdnRxEmergency ? THEME_WARNING :
                                                               THEME_TEXT);

    gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size, TEXT_ALIGN_LEFT,
                   color, SYMBOL_CALL_MADE);
    _ui_printFitted(
        layout.line1_pos, layout.line2_font, TEXT_ALIGN_CENTER, color,
        _ui_lineWidthBeside(layout.line1_symbol_size, SYMBOL_CALL_MADE), "%u%s",
        status.nxdnRxSrc, status.nxdnRxEmergency ? " EMERGENCY" : "");

    gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                   color, SYMBOL_CALL_RECEIVED);
    if (notice != NULL)
        _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_WARNING),
                        _ui_lineWidthBeside(layout.line2_symbol_size,
                                            SYMBOL_CALL_RECEIVED),
                        "%u %s: no voice", status.nxdnRxDst, notice);
    else
        _ui_printFitted(
            layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER, color,
            _ui_lineWidthBeside(layout.line2_symbol_size, SYMBOL_CALL_RECEIVED),
            "%s %u RAN %u", callTypes[status.nxdnRxType], status.nxdnRxDst,
            status.nxdnRxRan);
}

#endif // CONFIG_NXDN
