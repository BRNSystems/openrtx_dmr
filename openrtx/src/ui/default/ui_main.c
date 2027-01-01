/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/converter.h"
#include "core/over_report.h"
#include "core/usb_sound.h"
#include "core/battery.h"
#include "core/dcs.h"
#include "core/rssi.h"
#include "interfaces/platform.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "core/ook_rx.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include "ui/ui_default.h"
#include "ui/ui_scan.h"
#include "ui/ui_dual.h"
#include "ui/ui_field.h"
#include <string.h>
#include "ui/ui_strings.h"
#ifdef CONFIG_SSTV
#include "protocols/data/sstv.h"
#endif
#include "core/utils.h"
#include "ui/utils.h"
#ifdef CONFIG_SSTV_RX
#include "rtx/sstv_rx.h"
#ifdef CONFIG_TX_STATUS
#include "rtx/rtx.h"
#endif
#endif
#ifdef CONFIG_USER_DB
#include "core/userdb.h"
#endif

/*
 * Longest text of a fitted line, which is cut to the screen width anyway.
 */
#define FITTED_TEXT_LEN 64
#define OOK_SHOWN_MS 60000 ///< A device heard, before the preset is back.

/*
 * Font for a line of maxWidth pixels: smaller until the text fits, down to
 * 6 pt, below which text is hard to read.
 */
static fontSize_t fittedFont(fontSize_t font, const uint16_t maxWidth,
                             const char *text)
{
    while ((gfx_getTextWidth(font, text) > maxWidth) && (font > FONT_SIZE_6PT))
        font = (fontSize_t)(font - 1);

    return font;
}

void _ui_printFitted(point_t pos, fontSize_t font, textAlign_t align,
                     color_t color, uint16_t maxWidth, const char *fmt, ...)
{
    char text[FITTED_TEXT_LEN];
    va_list ap;

    va_start(ap, fmt);
    vsniprintf(text, sizeof(text), fmt, ap);
    va_end(ap);

    font = fittedFont(font, maxWidth, text);
    text[gfx_fitText(font, text, maxWidth)] = '\0';
    gfx_print(pos, font, align, color, "%s", text);
}

void _ui_printFittedTail(point_t pos, fontSize_t font, textAlign_t align,
                         color_t color, uint16_t maxWidth, const char *text)
{
    font = fittedFont(font, maxWidth, text);
    while ((text[0] != '\0') && (gfx_getTextWidth(font, text) > maxWidth))
        text++;

    gfx_print(pos, font, align, color, "%s", text);
}

uint16_t _ui_lineWidth(void)
{
    return CONFIG_SCREEN_WIDTH - (2 * layout.horizontal_pad);
}

uint16_t _ui_lineWidthBeside(symbolSize_t size, symbol_t symbol)
{
    uint16_t side = gfx_getSymbolWidth(size, symbol) + layout.horizontal_pad;

    return _ui_lineWidth() - (2 * side);
}

#ifdef CONFIG_DMR
/*
 * Caller of a received DMR call, beside its symbol: callsign and name from
 * the user database when it holds the ID, else the ID.
 */
static void _ui_printDmrCaller(const uint32_t id, const char *alias)
{
    const uint16_t width = _ui_lineWidthBeside(layout.line1_symbol_size,
                                               SYMBOL_CALL_MADE);
#ifdef CONFIG_USER_DB
    struct userdbEntry user;

    if (userdb_lookup(id, &user) == 0) {
        _ui_printFitted(layout.line1_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_TEXT), width, "%s %s", user.callsign, user.name);
        return;
    }
#endif
    if (alias[0] != '\0') {
        _ui_printFitted(layout.line1_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_TEXT), width, "%s %lu", alias,
                        (unsigned long)id);
        return;
    }
    _ui_printFitted(layout.line1_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), width, "%lu", (unsigned long)id);
}
#endif

void _ui_drawMainBackground()
{
    // Print top bar line of hline_h pixel height
    gfx_drawHLine(layout.top_h, layout.hline_h, theme_color(THEME_DIM));
    // Print bottom bar line of 1 pixel height
    gfx_drawHLine(CONFIG_SCREEN_HEIGHT - layout.bottom_h - 1, layout.hline_h, theme_color(THEME_DIM));
}

void _ui_drawMainTop(ui_state_t * ui_state)
{
    bool middleUsed = false;
#ifdef CONFIG_DUAL_WATCH
    // Both sides in the middle of the top bar, in place of the clock
    middleUsed = ui_dualDrawTop();
#endif
#ifdef CONFIG_CHANNEL_DIR
    const char *dir = _ui_channelDirMark(&last_state.channel);
    if ((middleUsed == false) && (dir[0] != '\0')) {
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_WARNING), "%s", dir);
        middleUsed = true;
    }
#endif
#ifdef CONFIG_FIELD_TOOLS
    if (middleUsed == false)
        middleUsed = _ui_fieldDrawTop();
#endif
#ifdef CONFIG_RTC
    // Print clock on top bar, not over the talkaround or reverse mark
    datetime_t local_time = utcToLocalTime(last_state.time,
                                           last_state.settings.utc_timezone);
    if (middleUsed == false)
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%02d:%02d:%02d", local_time.hour,
                  local_time.minute, local_time.second);
#endif
    (void)middleUsed;
    // If the radio has no built-in battery, print input voltage
#ifdef CONFIG_BAT_NONE
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_RIGHT,
              theme_color(THEME_TEXT),"%u.%uV", last_state.v_bat/1000, (last_state.v_bat % 1000) /100);
#else
    if(last_state.settings.showBatteryIcon) {
        // print battery icon on top bar, use 4 px padding
        uint16_t bat_width = CONFIG_SCREEN_WIDTH / 9;
        uint16_t bat_height = layout.top_h - (layout.status_v_pad * 2);
        point_t bat_pos = {CONFIG_SCREEN_WIDTH - bat_width - layout.horizontal_pad,
                        layout.status_v_pad};
        gfx_drawBattery(bat_pos, bat_width, bat_height, last_state.charge);
    } else {
        // print the battery percentage
        point_t bat_pos = {layout.top_pos.x, layout.top_pos.y - 2};
        gfx_print(bat_pos , FONT_SIZE_6PT, TEXT_ALIGN_RIGHT,
        theme_color(THEME_TEXT),"%d%%", last_state.charge);
    }
#endif
    if (ui_state->input_locked == true)
      gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                     theme_color(THEME_TEXT), SYMBOL_LOCK);
#ifdef CONFIG_SCAN
    if (ui_scanRunning()) {
        point_t scanPos = { layout.top_pos.x, layout.top_pos.y - 2 };
        if (ui_state->input_locked == true)
            scanPos.x += layout.top_h;
        gfx_print(scanPos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT),
                  ui_scanOnPriority() ? "SCAN P" : "SCAN");
    }
#endif
#ifdef CONFIG_PARROT
    const char *relay = _ui_relayMark();
    if ((relay != NULL) && !ui_scanRunning()) {
        point_t relayPos = { layout.top_pos.x, layout.top_pos.y - 2 };
        if (ui_state->input_locked == true)
            relayPos.x += layout.top_h;
        gfx_print(relayPos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                  theme_color(THEME_WARNING), "%s", relay);
    }
#endif
}

void _ui_drawBankChannel()
{
#ifdef CONFIG_CHANNEL_TOOLS
    char typed[2 * CPS_STR_SIZE];

    if (_ui_channelDigitsText(typed, sizeof(typed))) {
        _ui_printFitted(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_TEXT), _ui_lineWidth(), "%s", typed);
        return;
    }
#endif
    // Print Bank number, channel number and Channel name
    uint16_t b = (last_state.bank_enabled) ? last_state.bank : 0;
    _ui_printFitted(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%01d-%03d: %.12s", b,
                    last_state.channel_index + 1, last_state.channel.name);
}

const char* _ui_getToneEnabledString(bool tone_tx_enable, bool tone_rx_enable,
        bool use_abbreviation)
{
    const char *strings[2][4] = {
        {
            currentLanguage->None,
            currentLanguage->Encode,
            currentLanguage->Decode,
            currentLanguage->Both,
        }, {
            "N",
            "T",
            "R",
            "B"
        }
    };


    uint8_t index = (tone_rx_enable << 1) | (tone_tx_enable);
    return strings[use_abbreviation][index];
}

#define RSSI_LEVEL_TEXT_SIZE 16 ///< " %lddBm" of any rssi_t, terminated.

#ifdef CONFIG_RSSI_CAL
bool _ui_drawSquelch(const ui_state_t *ui_state, point_t pos,
                     fontSize_t font)
{
    if (_ui_sqlAutoListening()) {
        gfx_print(pos, font, TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), "SQL auto...");
        return true;
    }
    if (getTick() >= ui_state->sql_shown_until)
        return false;

    if (ui_state->step_shown) {
        const uint32_t step = freq_steps[last_state.step_index];
        gfx_print(pos, font, TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                  "Step %lu.%02lu kHz", (unsigned long)(step / 1000),
                  (unsigned long)((step % 1000) / 10));
        return true;
    }

    const int8_t sql = last_state.settings.sqlDbm;
    char sunit[RSSI_SUNIT_NAME_SIZE];
    rssi_sUnitName(rssi_sMeterLevel(sql, last_state.settings.sMeterScale),
                   sunit);
    gfx_print(pos, font, TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), "SQL %ddBm %s", sql,
              sunit);
    return true;
}
#endif

void _ui_drawModeInfo(ui_state_t* ui_state)
{
    char bw_str[8] = { 0 };
    uint8_t mode = last_state.channel.mode;

#ifdef CONFIG_RX_ALL
    if (_ui_drawRxAllInfo(ui_state, &mode))
        return;
#endif

    switch(mode)
    {
        case OPMODE_FM:

            // Get Bandwidth string
            if(last_state.channel.bandwidth == BW_12_5)
                sniprintf(bw_str, 8, "NFM");
            else if(last_state.channel.bandwidth == BW_25)
                sniprintf(bw_str, 8, "FM");

            // Signal level in dBm, after the mode
            char level[RSSI_LEVEL_TEXT_SIZE] = { 0 };
#ifdef CONFIG_RSSI_CAL
            if (_ui_drawSquelch(ui_state, layout.line2_pos,
                                layout.line2_font))
                break;

            sniprintf(level, sizeof(level), " %lddBm",
                      (long)last_state.rssi);
#endif

#ifdef CONFIG_SELCALL
            // The ID of the caller, in place of the tones
            const rtxStatus_t fmStatus = rtx_getCurrentStatus();
            if (fmStatus.fmRxId[0] != '\0') {
                // Only an emergency has a word behind the ID
                const bool emergency = strchr(fmStatus.fmRxId, ' ') != NULL;
                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER,
                                theme_color(emergency ? THEME_WARNING :
                                                        THEME_TEXT),
                                _ui_lineWidth(), "%s ID %s%s", bw_str,
                                fmStatus.fmRxId, level);
                break;
            }
#endif

#ifdef CONFIG_FM_ADMIT
            if (rtx_getCurrentStatus().fmTxRefused != 0) {
                gfx_print(layout.line2_pos, layout.line2_font,
                          TEXT_ALIGN_CENTER, theme_color(THEME_WARNING),
                          "%s busy%s", bw_str, level);
                break;
            }
#endif

            // Get encdec string
            bool tone_tx_enable = last_state.channel.fm.txToneEn;
            bool tone_rx_enable = last_state.channel.fm.rxToneEn;
            // Print Bandwidth, Tone and encdec info
            if (tone_tx_enable || tone_rx_enable)
            {
                char tone[DCS_TONE_NAME_SIZE];
                dcs_toneName(last_state.channel.fm.txToneType,
                             last_state.channel.fm.txTone, tone);
                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(), "%s %s %s%s", bw_str, tone,
                                _ui_getToneEnabledString(tone_tx_enable,
                                                         tone_rx_enable,
                                                         true), level);
            }
            else
            {
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          theme_color(THEME_TEXT), "%s%s", bw_str, level);
            }
            break;

        case OPMODE_DMR:
        case OPMODE_DMR2:
        {
            #ifdef CONFIG_DMR
            rtxStatus_t rtxStatus = rtx_getCurrentStatus();
            const char *modeName = (mode == OPMODE_DMR2)
                                 ? "DMR2" : "DMR";

            if(rtxStatus.dmrRxActive && (rtxStatus.dmrRxSrc != 0))
            {
                // Caller and destination of the call being received
                gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size,
                               TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), SYMBOL_CALL_MADE);
                _ui_printDmrCaller(rtxStatus.dmrRxSrc, rtxStatus.dmrRxAlias);
                gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size,
                               TEXT_ALIGN_LEFT, theme_color(THEME_TEXT),
                               SYMBOL_CALL_RECEIVED);
                const char *destination_type = rtxStatus.dmrRxPrivate ? "ID" : "TG";
                // An emergency call is shown in the warning colour
                const bool emergency = rtxStatus.dmrRxEmergency;
                char place[16];
                if (rtxStatus.dmrRxPosition)
                    _ui_dmrPlace(place, sizeof(place), rtxStatus.dmrRxLatitude,
                                 rtxStatus.dmrRxLongitude);
                else
                    sniprintf(place, sizeof(place), "CC%d", rtxStatus.dmrRxCc);
                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER,
                                theme_color(emergency ? THEME_WARNING :
                                                        THEME_TEXT),
                                _ui_lineWidthBeside(layout.line2_symbol_size,
                                                    SYMBOL_CALL_RECEIVED),
                                "%s%s %lu %s", emergency ? "EMERGENCY " : "",
                                destination_type,
                                (unsigned long)rtxStatus.dmrRxDst, place);
            }
            else if(rtxStatus.dmrOwnId == 0)
            {
                gfx_print(layout.line2_pos, layout.line2_font,
                          TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), "%s: set ID",
                          modeName);
            }
            else if(rtxStatus.dmrAnySlot)
            {
                gfx_print(layout.line2_pos, layout.line2_font,
                          TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                          "%s listen all", modeName);
            }
            else if(rtxStatus.dmrCcFinder && rtxStatus.dmrSeenCcValid)
            {
                // Colour code finder: the colour code of the signal heard
                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(), "%s heard CC%d (set CC%d)",
                                modeName, rtxStatus.dmrSeenCc,
                                rtxStatus.dmrColorCode);
            }
            else
            {
                const char *mark = _ui_dmrTargetMark(rtxStatus.dmrCallKind);
                // Beside a mark and an ID the mode has no room
                const bool full = rtxStatus.dmrCallPrivate && (mark[0] != '\0');

                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(), "%s%s%s%s%lu TS%d CC%d",
                                full ? "" : modeName, full ? "" : " ", mark,
                                rtxStatus.dmrCallPrivate ? "ID" : "TG",
                                (unsigned long)rtxStatus.dmrCallId,
                                rtxStatus.dmrTimeslot, rtxStatus.dmrColorCode);
            }
            #else
            gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), "DMR TG%s", "");
            #endif
            break;
        }

        #ifdef CONFIG_RTTY
        case OPMODE_RTTY:
        {
    #ifdef CONFIG_DATA_RX
            rtxStatus_t rtxStatus = rtx_getCurrentStatus();
            _ui_printFittedTail(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(),
                                rtxStatus.rttyRxText[0] != '\0'
                                    ? rtxStatus.rttyRxText
                                    : "RTTY RX/TX");
    #else
            gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "RTTY TX only");
    #endif
            break;
        }
    #endif
    #ifdef CONFIG_POCSAG
        case OPMODE_POCSAG:
    #ifdef CONFIG_DATA_RX
            {
                rtxStatus_t rtxStatus = rtx_getCurrentStatus();
                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(), "%s",
                                rtxStatus.pocsagRxText[0] != '\0'
                                    ? rtxStatus.pocsagRxText
                                    : "POCSAG RX/TX");
                break;
            }
    #else
            gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_TEXT), "POCSAG TX only");
            break;
    #endif
    #endif
#ifdef CONFIG_OOK
        case OPMODE_OOK: {
#ifdef CONFIG_OOK_RX
            struct ookHeard heard;
            if ((ookRx_get(0, &heard) == 0)
                && (((uint32_t)getTick() - heard.tick) < OOK_SHOWN_MS)) {
                char text[OOK_RX_TEXT_SIZE];
                ookMessage_describe(&heard.message, text, sizeof(text));
                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(), "%s", text);
                break;
            }
#endif
            struct ookPreset preset;
            const bool set = ookPresets_getActive(&preset);
            if (set && (preset.frequency != 0)) {
                // Sent there, not on the frequency shown for the channel
                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(), "%s %lu.%03lu",
                                preset.remote.name,
                                (unsigned long)(preset.frequency / 1000000),
                                (unsigned long)((preset.frequency % 1000000)
                                                / 1000));
                break;
            }
            _ui_printFitted(layout.line2_pos, layout.line2_font,
                            TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), _ui_lineWidth(),
                            "OOK %s", set ? preset.remote.name : "no preset");
            break;
        }
#endif
    #ifdef CONFIG_CW
        case OPMODE_CW: {
            const char *label = state.settings.cw_keying == CW_KEYING_AUDIO
                                    ? "CW audio"
                                    : "CW carrier";
#ifdef CONFIG_DATA_RX
            const rtxStatus_t cwStatus = rtx_getCurrentStatus();
            if ((state.settings.cw_keying == CW_KEYING_AUDIO) &&
                (cwStatus.cwRxText[0] != '\0')) {
                _ui_printFittedTail(layout.line2_pos, layout.line2_font,
                                    TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                    _ui_lineWidth(), cwStatus.cwRxText);
                break;
            }
#endif
            _ui_printFitted(layout.line2_pos, layout.line2_font,
                            TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), _ui_lineWidth(),
                            "%s %u WPM", label, state.settings.cw_wpm);
            break;
        }
    #endif
#ifdef CONFIG_SSTV
        case OPMODE_SSTV: {
#ifdef CONFIG_SSTV_RX
            struct sstvRxStatus sstvStatus;
            sstvRx_getStatus(&sstvStatus);
            if ((sstvStatus.headers > 0) && (sstvStatus.supported == 0)) {
                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(), "SSTV VIS %u: no mode",
                                sstvStatus.vis);
                break;
            }
#endif
            const enum sstv_mode mode = settings_sstvTxMode(&state.settings)
                                      % SSTV_MODES;
            _ui_printFitted(layout.line2_pos, layout.line2_font,
                            TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                            _ui_lineWidth(), "SSTV %s %s", sstv_mode_name(mode),
                            state.sstvScreenshot ? "screen" : "test card");
            break;
        }
#endif
    #ifdef CONFIG_APRS
        case OPMODE_APRS:
#ifdef CONFIG_APRS_AUTO
            if (last_state.aprsSos) {
                gfx_print(layout.line2_pos, layout.line2_font,
                          TEXT_ALIGN_CENTER, theme_color(THEME_WARNING),
                          "SOS beacon on");
                break;
            }
#endif
            gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "APRS 1200 AFSK");
            break;
    #endif
#ifdef CONFIG_SONDE
        case OPMODE_SONDE: {
            const rtxStatus_t sondeStatus = rtx_getCurrentStatus();
            const struct aprs_station *sonde = &sondeStatus.aprsHeard;
            const bool heard = sonde->callsign[0] != '\0';
            _ui_printFitted(layout.line2_pos, layout.line2_font,
                            TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                            _ui_lineWidth(), "%s %s",
                            heard ? sonde->callsign : "SONDE",
                            heard ? sonde->comment : "RS41 DFM");
            break;
        }
#endif
#ifdef CONFIG_NXDN
        case OPMODE_NXDN:
            _ui_drawNxdnInfo();
            break;
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
            _ui_drawDstarInfo();
            break;
#endif
#ifdef CONFIG_P25
        case OPMODE_P25:
            _ui_drawP25Info();
            break;
#endif
#ifdef CONFIG_YSF
        case OPMODE_YSF: {
            rtxStatus_t rtxStatus = rtx_getCurrentStatus();

            if (rtxStatus.ysfRxActive == 0) {
                char dgId[12] = "";
                if (last_state.settings.ysfDgIdTx != 0)
                    sniprintf(dgId, sizeof(dgId), " DG-ID %u",
                              last_state.settings.ysfDgIdTx);
                gfx_print(layout.line2_pos, layout.line2_font,
                          TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                          "YSF DN ALL%s", dgId);
                break;
            }

            // Caller and destination of the call being received
            gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size,
                           TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), SYMBOL_CALL_MADE);
            _ui_printFitted(layout.line1_pos, layout.line2_font,
                            TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                            _ui_lineWidthBeside(layout.line1_symbol_size,
                                                SYMBOL_CALL_MADE),
                            "%s", rtxStatus.ysfRxSrc);
            gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size,
                           TEXT_ALIGN_LEFT, theme_color(THEME_TEXT),
                           SYMBOL_CALL_RECEIVED);
            _ui_printFitted(layout.line2_pos, layout.line2_font,
                            TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                            _ui_lineWidthBeside(layout.line2_symbol_size,
                                                SYMBOL_CALL_RECEIVED),
                            "%s%s%s DG%u", rtxStatus.ysfRxDst,
                            (rtxStatus.ysfRxVia[0] != '\0') ? " via " : "",
                            rtxStatus.ysfRxVia, rtxStatus.ysfRxDgId);
            break;
        }
#endif

        #ifdef CONFIG_M17
        case OPMODE_M17:
        {
            // Print M17 Destination ID on line 3 of 3
            rtxStatus_t rtxStatus = rtx_getCurrentStatus();

            if(rtxStatus.lsfOk)
            {
                // Destination address
                gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                               theme_color(THEME_TEXT), SYMBOL_CALL_RECEIVED);

                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidthBeside(layout.line2_symbol_size,
                                                    SYMBOL_CALL_RECEIVED),
                                "%s", rtxStatus.M17_dst);

                // Source address
                gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size, TEXT_ALIGN_LEFT,
                               theme_color(THEME_TEXT), SYMBOL_CALL_MADE);

                _ui_printFitted(layout.line1_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidthBeside(layout.line1_symbol_size,
                                                    SYMBOL_CALL_MADE),
                                "%s", rtxStatus.M17_src);

                // RF link (if present)
                if(rtxStatus.M17_link[0] != '\0')
                {
                    gfx_drawSymbol(layout.line4_pos, layout.line3_symbol_size, TEXT_ALIGN_LEFT,
                                   theme_color(THEME_TEXT), SYMBOL_ACCESS_POINT);

                    _ui_printFitted(layout.line4_pos, layout.line2_font,
                                    TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                    _ui_lineWidthBeside(
                                        layout.line3_symbol_size,
                                        SYMBOL_ACCESS_POINT),
                                    "%s", rtxStatus.M17_link);
                }

                // Meta text (if present)
                if(rtxStatus.M17_meta_text[0] != '\0')
                {
                    char msg[14];
                    
                    // Always display current position
                    scrollTextPeek(rtxStatus.M17_meta_text, msg, sizeof(msg),
                                   ui_state->m17_meta_text_scroll_position);
                    // Only advance scroll every 100ms
                    long long now = getTick();
                    if(now - ui_state->m17_meta_text_last_scroll_tick >= 100)
                    {
                        scrollTextAdvance(rtxStatus.M17_meta_text, sizeof(msg),
                                          &ui_state->m17_meta_text_scroll_position);
                        ui_state->m17_meta_text_last_scroll_tick = now;
                    }
                    _ui_printFitted(layout.line3_pos, layout.line2_font,
                                    TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                    _ui_lineWidth(), "%s", msg);
                }
                // Reflector (if present)
                else if(rtxStatus.M17_refl[0] != '\0')
                {                    
                    gfx_drawSymbol(layout.line3_pos, layout.line4_symbol_size, TEXT_ALIGN_LEFT,
                                   theme_color(THEME_TEXT), SYMBOL_NETWORK);

                    _ui_printFitted(layout.line3_pos, layout.line2_font,
                                    TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                    _ui_lineWidthBeside(
                                        layout.line4_symbol_size,
                                        SYMBOL_NETWORK),
                                    "%s", rtxStatus.M17_refl);
                }
                
                // Reset scroll position when meta text becomes empty
                if(rtxStatus.M17_meta_text[0] == '\0')
                {
                    ui_state->m17_meta_text_scroll_position = 0;
                }
            }
            else
            {
                const char *dst = NULL;
                if(ui_state->edit_mode)
                {
                    dst = ui_state->new_callsign;
                }
                else
                {
                    if(strnlen(rtxStatus.destination_address, 10) == 0)
                        dst = currentLanguage->broadcast;
                    else
                        dst = rtxStatus.destination_address;
                }

                _ui_printFitted(layout.line2_pos, layout.line2_font,
                                TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                                _ui_lineWidth(), "M17 #%s", dst);
            }
            break;
        }
        #endif
    }
}

/*
 * The frequency shown: that of TX while the PTT is held.
 */
static freq_t shownFrequency(void)
{
    return platform_getPttStatus() ? last_state.channel.tx_frequency
                                   : last_state.channel.rx_frequency;
}

/*
 * With a converter: the frequency at the antenna, marked C, or why the PTT does
 * nothing. The large digits have no room for it.
 */
static void drawConverted(void)
{
    const settings_t *settings = &last_state.settings;
    const bool refused = platform_getPttStatus()
                      && converter_txBlocked(settings);
    char text[CONVERTER_TEXT_SIZE];

    if (refused)
        snprintf(text, sizeof(text), "Offset: no TX");
    else
        converter_label(text, sizeof(text), settings, shownFrequency());

    _ui_printFitted(layout.line3_large_pos, layout.line3_large_font,
                    TEXT_ALIGN_CENTER,
                    theme_color(refused ? THEME_WARNING : THEME_TEXT),
                    _ui_lineWidth(), "%s", text);
}

void _ui_drawFrequency()
{
    freq_t freq = shownFrequency();

    if (converter_active(&last_state.settings)) {
        drawConverted();
        return;
    }

    char freq_str[16] = {0};
    sniprintf(freq_str, sizeof(freq_str), "%03lu.%05lu",
              (freq / 1000000lu), (freq % 1000000lu) / 10);

    size_t len = strlen(freq_str);
    char main_str[16] = {0};
    char small_str[3] = {0};
    strncpy(main_str, freq_str, len - 2);
    strncpy(small_str, freq_str + len - 2, 2);

    fontSize_t small_font = FONT_SIZE_5PT;
    if (layout.line3_large_font > FONT_SIZE_6PT)
    {
        small_font = (fontSize_t)(layout.line3_large_font - 2);
    }

    uint16_t main_width = gfx_getTextWidth(layout.line3_large_font, main_str);
    uint16_t small_width = gfx_getTextWidth(small_font, small_str);
    uint16_t total_width = main_width + small_width;
    int16_t start_x = (CONFIG_SCREEN_WIDTH - total_width) / 2;

    point_t main_pos = { (uint16_t)start_x, layout.line3_large_pos.y };
    gfx_print(main_pos, layout.line3_large_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_TEXT), "%s", main_str);

    point_t small_pos = { (uint16_t)(start_x + main_width), layout.line3_large_pos.y };
    gfx_print(small_pos, small_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_TEXT), "%s", small_str);
}

void _ui_drawVFOMiddleInput(ui_state_t* ui_state)
{
    // Add inserted number to string, skipping "Rx: "/"Tx: " and "."
    uint8_t insert_pos = ui_state->input_position + 3;
    if(ui_state->input_position > 3) insert_pos += 1;
    char input_char = ui_state->input_number + '0';

    if(ui_state->input_set == SET_RX)
    {
        if(ui_state->input_position == 0)
        {
            gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_TEXT), ">Rx:%03lu.%04lu",
                      (unsigned long)ui_state->new_rx_frequency/1000000,
                      (unsigned long)(ui_state->new_rx_frequency%1000000)/100);
        }
        else
        {
            // Replace Rx frequency with underscorses
            if(ui_state->input_position == 1)
                strcpy(ui_state->new_rx_freq_buf, ">Rx:___.____");
            ui_state->new_rx_freq_buf[insert_pos] = input_char;
            gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_TEXT), ui_state->new_rx_freq_buf);
        }
        const freq_t tx = last_state.channel.tx_frequency;
        if (converter_active(&last_state.settings)) {
            char shown[CONVERTER_TEXT_SIZE];
            converter_label(shown, sizeof(shown), &last_state.settings, tx);
            _ui_printFitted(layout.line3_large_pos, layout.input_font,
                            TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                            _ui_lineWidth(), "Tx:%s", shown);
        } else {
            gfx_print(layout.line3_large_pos, layout.input_font,
                      TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                      " Tx:%03lu.%04lu", (unsigned long)tx / 1000000,
                      (unsigned long)(tx % 1000000) / 100);
        }
    }
    else if(ui_state->input_set == SET_TX)
    {
        gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), " Rx:%03lu.%04lu",
                  (unsigned long)ui_state->new_rx_frequency/1000000,
                  (unsigned long)(ui_state->new_rx_frequency%1000000)/100);
        // Replace Rx frequency with underscorses
        if(ui_state->input_position == 0)
        {
            gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_TEXT), ">Tx:%03lu.%04lu",
                      (unsigned long)ui_state->new_rx_frequency/1000000,
                      (unsigned long)(ui_state->new_rx_frequency%1000000)/100);
        }
        else
        {
            if(ui_state->input_position == 1)
                strcpy(ui_state->new_tx_freq_buf, ">Tx:___.____");
            ui_state->new_tx_freq_buf[insert_pos] = input_char;
            gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_TEXT), ui_state->new_tx_freq_buf);
        }
    }
}

#ifdef CONFIG_TX_STATUS
/* Height of the TX timer bar along the top of the meter, pixels */
#define TX_BAR_H 2

uint16_t txstatus_timerS(const uint8_t index)
{
    return txTimer_limitS(index);
}

/*
 * The TX status line between the frequency and the meter: power, battery
 * under load and TX time, against the timer when one is set; the timer bar
 * fills along the top of the meter and turns red past the limit.
 */
static void _ui_drawTxStatus(const point_t meterPos, const uint16_t meterWidth)
{
    const uint32_t txMs = rtx_txTimeMs();

    if ((last_state.settings.tx_status == 0) || (txMs == 0))
        return;

    const uint32_t mw = rtx_txPower();
    const uint16_t mv = battery_trim(platform_getVbat(),
                                     last_state.settings.vbatTrim);
    const uint32_t s = txMs / 1000;
    const uint16_t limit = txstatus_timerS(last_state.settings.tx_timer);
    char pwr[12];
    char tim[24];

    if (mw >= 1000)
        sniprintf(pwr, sizeof(pwr), "%lu.%luW", (unsigned long)(mw / 1000),
                  (unsigned long)((mw % 1000) / 100));
    else
        sniprintf(pwr, sizeof(pwr), "%lumW", (unsigned long)mw);

    if (limit == 0)
        sniprintf(tim, sizeof(tim), "%lu:%02lu", (unsigned long)(s / 60),
                  (unsigned long)(s % 60));
    else
        sniprintf(tim, sizeof(tim), "%lu:%02lu/%u:%02u",
                  (unsigned long)(s / 60), (unsigned long)(s % 60),
                  (unsigned)(limit / 60), (unsigned)(limit % 60));

    const point_t textPos = { 0, (uint16_t)(meterPos.y - 1) };
    gfx_print(textPos, FONT_SIZE_5PT, TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
              "%s %u.%02uV %s", pwr, (unsigned)(mv / 1000),
              (unsigned)((mv % 1000) / 10), tim);

    if (limit == 0)
        return;

    const bool over = s >= limit;
    const uint32_t fill = over ? meterWidth
                               : (meterWidth * txMs) / (limit * 1000lu);
    gfx_drawRect(meterPos, (uint16_t)fill, TX_BAR_H,
                 theme_color(over ? THEME_WARNING : THEME_ACCENT), true);
}
#endif

#ifdef CONFIG_USB_SOUND
/*
 * The PC records silence, as the mode or a recording uses the audio: in place
 * of the meter or, where the mode has one, on the line of the TX status.
 */
static void _ui_drawUsbNotice(const point_t meterPos, const uint16_t height)
{
    if (!usbSound_blocked() || (rtx_txTimeMs() != 0))
        return;

    const uint8_t mode = last_state.channel.mode;
    const bool meter = (mode == OPMODE_FM) || (mode == OPMODE_M17)
                    || (mode == OPMODE_YSF) || (mode == OPMODE_NXDN)
                    || (mode == OPMODE_DSTAR) || (mode == OPMODE_P25)
                    || rtx_isDmrMode(mode);
    const int16_t below = meter ? -1 : (height / 2);
    const point_t textPos = { 0, (uint16_t)(meterPos.y + below) };
    gfx_print(textPos, meter ? FONT_SIZE_5PT : FONT_SIZE_8PT,
              TEXT_ALIGN_CENTER, theme_color(THEME_WARNING), "USB audio off: in use");
}
#endif

#ifdef CONFIG_OVER_REPORT
/*
 * The report of the last over, on the line of the TX status.
 */
static void _ui_drawOverReport(const point_t meterPos)
{
    const point_t textPos = { 0, (uint16_t)(meterPos.y - 1) };
    char line[OVER_REPORT_LINE_SIZE];

    if ((rtx_txTimeMs() != 0) || !_ui_overReportLine(line, sizeof(line)))
        return;
#ifdef CONFIG_USB_SOUND
    if (usbSound_blocked())
        return;
#endif

    gfx_print(textPos, FONT_SIZE_5PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", line);
}
#endif

void _ui_drawMainBottom()
{
    // Squelch bar
    rssi_t   rssi = rssi_sMeterLevel(last_state.rssi,
                                     last_state.settings.sMeterScale);
#ifdef CONFIG_RSSI_CAL
    uint8_t  squelch = rssi_sqlToLevel(last_state.settings.sqlDbm);
#else
    uint8_t  squelch = last_state.settings.sqlLevel;
#endif
    uint8_t  volume = last_state.volume;
    uint16_t meter_width = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    uint16_t meter_height = layout.bottom_h;
    point_t meter_pos = { layout.horizontal_pad,
                          CONFIG_SCREEN_HEIGHT - meter_height - layout.bottom_pad};
    uint8_t mic_level = platform_getMicLevel();
#ifdef CONFIG_TX_STATUS
    // In TX the FM meter shows the microphone, as in the digital modes
    const bool fmTx = (last_state.channel.mode == OPMODE_FM)
                   && (rtx_txTimeMs() != 0);

    if (fmTx)
        gfx_drawSmeterLevel(meter_pos, meter_width, meter_height, rssi,
                            mic_level, volume, true);
    else
#endif
    switch(last_state.channel.mode)
    {
        case OPMODE_FM:
            gfx_drawSmeter(meter_pos,
                           meter_width,
                           meter_height,
                           rssi,
                           squelch,
                           volume,
                           true,
                           theme_color(THEME_ACCENT));
            break;
        case OPMODE_DMR:
        case OPMODE_DMR2:
            gfx_drawSmeterLevel(meter_pos,
                                meter_width,
                                meter_height,
                                rssi,
                                mic_level,
                                volume,
                                true);
            break;
        #ifdef CONFIG_YSF
        case OPMODE_YSF:
        #endif
        #ifdef CONFIG_NXDN
        case OPMODE_NXDN:
        #endif
        #ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
        #endif
        #ifdef CONFIG_P25
        case OPMODE_P25:
        #endif
        #ifdef CONFIG_M17
        case OPMODE_M17:
            gfx_drawSmeterLevel(meter_pos,
                                meter_width,
                                meter_height,
                                rssi,
                                mic_level,
                                volume,
                                true);
            break;
        #endif
    }

#ifdef CONFIG_TX_STATUS
    _ui_drawTxStatus(meter_pos, meter_width);
#endif
#ifdef CONFIG_USB_SOUND
    _ui_drawUsbNotice(meter_pos, meter_height);
#endif
#ifdef CONFIG_OVER_REPORT
    _ui_drawOverReport(meter_pos);
#endif
}

/*
 * A copy of the rtx status is large. The tests that need one are kept out of
 * line, so that the copy is not on the stack while the screen is drawn.
 */
static bool __attribute__((noinline)) m17CallShown(void)
{
#ifdef CONFIG_M17
    rtxStatus_t status = rtx_getCurrentStatus();
    return (status.opMode == OPMODE_M17) && status.lsfOk;
#else
    return false;
#endif
}

#ifdef CONFIG_DMR
static bool __attribute__((noinline)) dmrCallShown(void)
{
    rtxStatus_t status = rtx_getCurrentStatus();
    return rtx_isDmrMode(status.opMode) && status.dmrRxActive
        && (status.dmrRxSrc != 0);
}
#endif

#ifdef UI_LARGE_HOME
/*
 * Lines of the large main screen: y of the baseline of text, of the top of
 * the digits. They end above the line of the TX status.
 */
enum homeLine {
    HOME_INFO_Y = 90,       ///< Mode, tones, signal.
    HOME_VFO_TOP = 28,      ///< Digits without a channel name.
    HOME_VFO_HEIGHT = 42,
    HOME_NAME_Y = 33,       ///< Channel above the digits.
    HOME_MEM_TOP = 41,
    HOME_MEM_HEIGHT = 33,
    HOME_NUMBER_Y = 27,     ///< Channel number above the large name.
    HOME_LARGE_NAME_Y = 54,
    HOME_SMALL_FREQ_Y = 74, ///< Frequency below it.
};

static bool __attribute__((noinline)) ysfCallShown(void)
{
#ifdef CONFIG_YSF
    const rtxStatus_t status = rtx_getCurrentStatus();
    return (status.opMode == OPMODE_YSF) && (status.ysfRxActive != 0);
#else
    return false;
#endif
}

static bool __attribute__((noinline)) nxdnCallShown(void)
{
#ifdef CONFIG_NXDN
    const rtxStatus_t status = rtx_getCurrentStatus();
    return (status.opMode == OPMODE_NXDN) && (status.nxdnRxActive != 0);
#else
    return false;
#endif
}

static bool __attribute__((noinline)) dstarCallShown(void)
{
#ifdef CONFIG_DSTAR
    const rtxStatus_t status = rtx_getCurrentStatus();
    return (status.opMode == OPMODE_DSTAR) && (status.dstarRxActive != 0);
#else
    return false;
#endif
}

static bool __attribute__((noinline)) p25CallShown(void)
{
#ifdef CONFIG_P25
    const rtxStatus_t status = rtx_getCurrentStatus();
    return (status.opMode == OPMODE_P25) && (status.p25RxActive != 0);
#else
    return false;
#endif
}

static bool callShown(void)
{
#ifdef CONFIG_DMR
    if (dmrCallShown())
        return true;
#endif
    return m17CallShown() || ysfCallShown() || nxdnCallShown()
        || dstarCallShown() || p25CallShown();
}

/*
 * The large name of the channel, with its number and frequency.
 */
static void drawLargeChannel(void)
{
    const uint16_t bank = last_state.bank_enabled ? last_state.bank : 0;
    const point_t numberPos = { layout.horizontal_pad, HOME_NUMBER_Y };
    const point_t namePos = { layout.horizontal_pad, HOME_LARGE_NAME_Y };

    gfx_print(numberPos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%01d-%03d", bank,
              last_state.channel_index + 1);
    _ui_printFitted(namePos, FONT_SIZE_16PT, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%.16s",
                    last_state.channel.name);

    layout.line3_large_font = FONT_SIZE_12PT;
    layout.line3_large_pos.y = HOME_SMALL_FREQ_Y;
    _ui_drawFrequency();
}

/*
 * The home screen with something large, which shows no converted frequency.
 */
static bool largeHome(void)
{
    return (last_state.settings.homeScreen != HOME_SCREEN_NORMAL)
        && !converter_active(&last_state.settings);
}

/*
 * The main screen with something large. The lines are those of the usual
 * screen, moved for as long as they are drawn. During a call they stay where
 * they are, in a larger font.
 */
static void drawLargeHome(ui_state_t *ui_state, const bool channel)
{
    const layout_t usual = layout;

    gfx_clearScreen();
    _ui_drawMainTop(ui_state);

    if (callShown()) {
        layout.line2_font = FONT_SIZE_12PT;
        _ui_drawModeInfo(ui_state);
        if (m17CallShown() == false)
            _ui_drawFrequency();
    } else {
        layout.line2_pos.y = HOME_INFO_Y;
        _ui_drawModeInfo(ui_state);
        if (channel == false) {
            _ui_drawLargeFrequency(shownFrequency(), HOME_VFO_TOP,
                                   HOME_VFO_HEIGHT);
        } else if (last_state.settings.homeScreen == HOME_SCREEN_CHANNEL) {
            drawLargeChannel();
        } else {
            layout.line1_pos.y = HOME_NAME_Y;
            _ui_drawBankChannel();
            _ui_drawLargeFrequency(shownFrequency(), HOME_MEM_TOP,
                                   HOME_MEM_HEIGHT);
        }
    }

    layout = usual;
    _ui_drawMainBottom();
}
#endif

void _ui_drawMainVFO(ui_state_t* ui_state)
{
#ifdef UI_LARGE_HOME
    if (largeHome()) {
        drawLargeHome(ui_state, false);
        return;
    }
#endif
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);
    _ui_drawModeInfo(ui_state);

    // Show VFO frequency if the OpMode is not M17 or there is no valid LSF data
    if (m17CallShown() == false)
        _ui_drawFrequency();

    _ui_drawMainBottom();
}

#ifdef CONFIG_SSTV_RX
void _ui_drawSstvRow(uint16_t row, const uint16_t *pixels)
{
    for (uint16_t x = 0; x < SSTV_RX_WIDTH; x++) {
        const uint16_t px = pixels[x];
        const color_t color = { (px >> 8) & 0xF8, (px >> 3) & 0xFC,
                                (px << 3) & 0xF8, 255 };
        const point_t pos = { (int16_t)x, (int16_t)row };

        gfx_setPixel(pos, color);
    }
}

bool _ui_drawSstvPicture(ui_state_t *ui_state, bool *drawn)
{
    struct sstvRxStatus status;
    sstvRx_getStatus(&status);
    *drawn = false;

    const bool mainScreen = (last_state.ui_screen == MAIN_VFO)
                         || (last_state.ui_screen == MAIN_MEM);
    if ((last_state.channel.mode != OPMODE_SSTV) || !mainScreen) {
        // A picture that started elsewhere is not shown
        ui_state->sstv_pictures = status.pictures;
        ui_state->sstv_picture = false;
    } else if (status.pictures != ui_state->sstv_pictures) {
        ui_state->sstv_pictures = status.pictures;
        ui_state->sstv_picture = true;
        gfx_clearScreen();
        *drawn = true;
    }

    // For the host link, which reads the picture back from the screen
    if (ui_state->sstv_picture != (status.shown != 0))
        sstvRx_setShown(ui_state->sstv_picture);

    if (!ui_state->sstv_picture)
        return false;

    if (sstvRx_popRows(_ui_drawSstvRow) > 0)
        *drawn = true;

    return true;
}
#endif

void _ui_drawMainVFOInput(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);
    _ui_drawVFOMiddleInput(ui_state);
    _ui_drawMainBottom();
}

void _ui_drawMainMEM(ui_state_t* ui_state)
{
#ifdef UI_LARGE_HOME
    if (largeHome()) {
        drawLargeHome(ui_state, true);
        return;
    }
#endif
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);
    _ui_drawModeInfo(ui_state);

    // Show channel data if the OpMode is not M17 or there is no valid LSF data
    bool callShown = m17CallShown();

    #ifdef CONFIG_DMR
    // A DMR call puts the caller on the channel name line
    bool dmrCall = dmrCallShown();
    #endif

    if (callShown == false)
    {
    #ifdef CONFIG_DMR
        if (dmrCall == false)
    #endif
            _ui_drawBankChannel();

        _ui_drawFrequency();
    }

    _ui_drawMainBottom();
}
