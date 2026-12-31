/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_P25

#include "core/graphics.h"
#include "core/state.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

#define P25_NOT_ENCRYPTED 0x80 ///< P25::CallDecoder::CLEAR

static void drawCaller(const rtxStatus_t *status, const color_t color)
{
    const uint16_t width = _ui_lineWidthBeside(layout.line1_symbol_size,
                                               SYMBOL_CALL_MADE);

    gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size, TEXT_ALIGN_LEFT,
                   color, SYMBOL_CALL_MADE);
    if (status->p25RxSrc == 0)
        _ui_printFitted(layout.line1_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        color, width, "P25 call");
    else
        _ui_printFitted(layout.line1_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        color, width, "%lu%s", (unsigned long)status->p25RxSrc,
                        status->p25RxEmergency ? " EMERGENCY" : "");
}

/*
 * Whom the call is for, the access code, and whether it is encrypted.
 */
static void drawDetails(const rtxStatus_t *status, const color_t color)
{
    const uint16_t width = _ui_lineWidthBeside(layout.line2_symbol_size,
                                               SYMBOL_CALL_RECEIVED);
    const uint8_t algorithm = status->p25RxAlgorithm;
    const bool encrypted = (algorithm != 0) && (algorithm != P25_NOT_ENCRYPTED);
    const char *lock = encrypted ? " ENC" : "";

    gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                   color, SYMBOL_CALL_RECEIVED);
    if (status->p25RxSrc == 0)
        _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        color, width, "NAC %03X%s", status->p25RxNac, lock);
    else
        _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        color, width, "%s%lu NAC %03X%s",
                        status->p25RxIndividual ? "P" : "TG",
                        (unsigned long)status->p25RxDst, status->p25RxNac,
                        lock);
}

void _ui_drawP25Info(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    if (status.p25RxActive == 0) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "P25 IDs, no voice");
        return;
    }

    const color_t color = theme_color(status.p25RxEmergency ? THEME_WARNING :
                                                              THEME_TEXT);
    drawCaller(&status, color);
    drawDetails(&status, color);
}

#endif // CONFIG_P25
