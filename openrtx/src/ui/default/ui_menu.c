/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/settings_table.h"
#include "core/settings_help.h"
#include "core/net_address.h"
#include "core/http_pages.h"
#include "core/battery.h"
#include "core/dcs.h"
#include "core/gps.h"
#include "rtx/rtx.h"
#include "core/tone_search.h"
#include "core/roger_beep.h"
#include "core/dtmf_keys.h"
#include "core/mesh.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>
#include <stddef.h>
#include "core/input.h"
#include "core/utils.h"
#include "ui/ui_default.h"
#include "ui/ui_scan.h"
#include "ui/ui_dual.h"
#include "ui/ui_field.h"
#include "interfaces/nvmem.h"
#include "interfaces/cps_io.h"
#include "core/cps_edit.h"
#include "core/dmr_call.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "core/ook_rx.h"
#include "core/memory_profiling.h"
#include "ui/ui_strings.h"
#include "core/voicePromptUtils.h"
#include "core/log.h"
#if defined(CONFIG_POCSAG) && defined(CONFIG_DATA_RX)
#include "core/datetime.h"
#include "core/pocsag_rx.h"
#endif
#ifdef CONFIG_SMS_HISTORY
#include "core/msg_contacts.h"
#endif
#ifdef CONFIG_USB_MTP
#include "interfaces/usb_files.h"
#include "interfaces/usb_net.h"
#endif
#ifdef CONFIG_SSTV
#include "protocols/data/sstv.h"
#endif
#ifdef CONFIG_SSTV_SAVE
#include "core/sstv_file.h"
#include "core/sstv_save.h"
#include "core/usb_sync.h"
#endif

#ifdef PLATFORM_TTWRPLUS
#include "drivers/baseband/SA8x8.h"
#endif

#ifdef CONFIG_CHIP_MODEM
/*
 * Values of the radio modem's debug options, by enum chipIdle, chipDibits
 * and chipTimeout.
 */
static const char *const chipIdleNames[] = { "+1 -1", "+1", "-1", "+3 -3" };
static const char *const chipDibitNames[] = { "ETSI", "Binary", "Gray",
                                              "Swapped" };
static const char *const chipTimeoutNames[] = { "200 ms", "100 ms", "400 ms",
                                                "800 ms" };
#endif

/* UI main screen helper functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBottom();
extern const char* _ui_getToneEnabledString(bool tone_tx_enable,
                            bool tone_rx_enable, bool use_abbreviation);

static char priorSelectedMenuName[MAX_ENTRY_LEN] = "\0";
static char priorSelectedMenuValue[MAX_ENTRY_LEN] = "\0";
static bool priorEditMode = false;
static uint32_t lastValueUpdate=0;

const char *const display_timer_values[] =
{
    "OFF",
    "5 s",
    "10 s",
    "15 s",
    "20 s",
    "25 s",
    "30 s",
    "1 min",
    "2 min",
    "3 min",
    "4 min",
    "5 min",
    "15 min",
    "30 min",
    "45 min",
    "1 hour"
};
/*
 * Value of a tuning setting as shown in its menu, from last_state.
 */
static void _ui_getTuningValue(char *buf, const uint8_t max_len,
                               const enum tuningSetting id)
{
    const settings_t *s = &last_state.settings;
    int16_t shift = 0;

    switch (id) {
        case TUNE_FM_MIC_GAIN:
            sniprintf(buf, max_len, "%d dB", s->fmMicGain);
            return;
        case TUNE_DMR_MIC_GAIN:
            sniprintf(buf, max_len, "%d dB",
                      DMR_MIC_GAIN_DB_MIN
                          + (s->dmrMicGain * DMR_MIC_GAIN_DB_STEP));
            return;
        case TUNE_DMR_TX_SHIFT:
            shift = s->dmrTxShift;
            break;
        case TUNE_POCSAG_TX_SHIFT:
            shift = s->pocsagTxShift;
            break;
        case TUNE_YSF_PREAMBLE:
            sniprintf(buf, max_len, "%u", s->ysfPreamble);
            return;
        case TUNE_SQL_HYSTERESIS:
            sniprintf(buf, max_len, "%u dB", s->sqlHysteresis + 1U);
            return;
        case TUNE_TONE_TAIL_DCS:
            sniprintf(buf, max_len, "%s",
                      (s->toneTailDcs == TONE_TAIL_DCS_NO_CODE) ? "No code"
                                                                : "Turn-off");
            return;
        case TUNE_TONE_SEARCH_KIND: {
            static const char *const kinds[TONE_SEARCH_KINDS] = {
                "All",
                "CTCSS",
                "DCS",
            };
            sniprintf(buf, max_len, "%s",
                      kinds[(s->toneSearchKind < TONE_SEARCH_KINDS)
                                ? s->toneSearchKind
                                : TONE_SEARCH_ALL]);
            return;
        }
        case TUNE_ROGER_BEEP:
            // Off as the other On/Off entries show it
            sniprintf(buf, max_len, "%s",
                      (s->rogerBeep == ROGER_BEEP_OFF)
                          ? currentLanguage->off
                          : rogerBeep_name(s->rogerBeep));
            return;
        case TUNE_SMETER_SCALE:
            sniprintf(buf, max_len, "%s",
                      (s->sMeterScale == SMETER_S9_93) ? "-93 dBm"
                                                       : "-73 dBm");
            return;
        case TUNE_LONG_PRESS:
            sniprintf(buf, max_len, "%u ms", input_longPressMs());
            return;
        case TUNE_MENU_MEMORY:
            sniprintf(buf, max_len, "%s",
                      s->menuMemory ? currentLanguage->on
                                    : currentLanguage->off);
            return;
        case TUNE_HOME_SCREEN: {
            static const char *const names[HOME_SCREENS] = { "Normal",
                                                             "Frequency",
                                                             "Channel" };
            sniprintf(buf, max_len, "%s", names[s->homeScreen % HOME_SCREENS]);
            return;
        }
        case TUNE_BOOT_SCREEN:
            sniprintf(buf, max_len, "%s",
                      (s->bootScreenHigh != 0) ? "Picture" :
                      (s->bootScreen != 0)     ? "Callsign" :
                                                 "Logo");
            return;
        case TUNE_TEXT_SCROLL: {
            static const char *const names[TEXT_SCROLLS] = { "Page", "Line",
                                                             "Smooth" };
            sniprintf(buf, max_len, "%s", names[s->textScroll % TEXT_SCROLLS]);
            return;
        }
        case TUNE_SQL_STEP: {
            static const uint8_t stepDb[SQL_STEPS] = { 1, 3, 6 };
            sniprintf(buf, max_len, "%u dB", stepDb[s->sqlStep % SQL_STEPS]);
            return;
        }
        case TUNE_SQL_AUTO_MARGIN: {
            static const uint8_t marginDb[SQL_MARGINS] = { 3, 6, 10 };
            sniprintf(buf, max_len, "+%u dB",
                      marginDb[s->sqlAutoMargin % SQL_MARGINS]);
            return;
        }
        case TUNE_SQL_MODE: {
            static const char *const modes[SQL_MODES] = {
                "RSSI",
                "Noise",
                "Both",
            };
            sniprintf(buf, max_len, "%s", modes[s->sqlMode % SQL_MODES]);
            return;
        }
        case TUNE_NOISE_SQL:
            sniprintf(buf, max_len, "%u", s->noiseSql);
            return;
        case TUNE_USB_SOUND: {
            static const char *const modes[USB_SOUND_MODES] = {
                "Off",
                "Radio",
                "Mic",
            };
            sniprintf(buf, max_len, "%s",
                      modes[s->usbSound % USB_SOUND_MODES]);
            return;
        }
        case TUNE_USB_TX: {
            static const char *const modes[USB_TX_MODES] = {
                "Off",
                "PTT",
                "Auto",
            };
            sniprintf(buf, max_len, "%s",
                      modes[s->usbSoundTx % USB_TX_MODES]);
            return;
        }
        case TUNE_USB_VOX:
            sniprintf(buf, max_len, "%u.%u s", s->usbVoxHang / 10,
                      s->usbVoxHang % 10);
            return;
        case TUNE_USB_SPK:
            sniprintf(buf, max_len, "%s", s->usbSoundSpk ? "On" : "Off");
            return;
        case TUNE_USB_48K:
            sniprintf(buf, max_len, "%s", s->usbSound48k ? "On" : "Off");
            return;
        case TUNE_VOX_LEVEL:
            if (s->voxLevel == 0)
                sniprintf(buf, max_len, "Off");
            else
                sniprintf(buf, max_len, "%u", s->voxLevel);
            return;
        case TUNE_VOX_HANG: {
            static const char *const hang[VOX_HANG_NUM] = {
                "0.5 s",
                "1 s",
                "2 s",
                "3 s",
            };
            sniprintf(buf, max_len, "%s", hang[s->voxHang % VOX_HANG_NUM]);
            return;
        }
#ifdef CONFIG_FM_ADMIT
        case TUNE_FM_ADMIT: {
            static const char *const admit[] = {
                [FM_ADMIT_ALWAYS] = "Send",
                [FM_ADMIT_FREE] = "Refuse",
                [FM_ADMIT_TONE] = "RX tone",
                [FM_ADMIT_NUM] = "",
            };
            sniprintf(buf, max_len, "%s", admit[s->fmAdmit]);
            return;
        }
#endif
#ifdef CONFIG_DTMF_KEYS
        case TUNE_DTMF_KEYS: {
            static const char *const keys[] = {
                [DTMF_KEYS_NO_HASH] = "0-9 *",
                [DTMF_KEYS_ALL] = "0-9 * #",
                [DTMF_KEYS_OFF] = "Off",
                [DTMF_KEYS_NUM] = "Off",
            };
            sniprintf(buf, max_len, "%s", keys[s->dtmfKeys]);
            return;
        }
#endif
    }

    // A TX shift, in 100 Hz units, as kHz with its sign
    const char sign = (shift < 0) ? '-' : '+';
    const uint16_t units = (shift < 0) ? -shift : shift;
    sniprintf(buf, max_len, "%c%u.%u kHz", sign, units / 10U, units % 10U);
}

void _ui_reset_menu_anouncement_tracking()
 {
     *priorSelectedMenuName='\0';
     *priorSelectedMenuValue='\0';
 }

static bool DidSelectedMenuItemChange(char* menuName, char* menuValue)
{
    // menu name can't be empty.
    if ((menuName == NULL) || (*menuName == '\0'))
        return false;

    // If value is supplied it can't be empty but it does not have to be supplied.
    if ((menuValue != NULL) && (*menuValue == '\0'))
        return false;

    if (strcmp(menuName, priorSelectedMenuName) != 0)
    {
        strcpy(priorSelectedMenuName, menuName);
        if (menuValue != NULL)
            strcpy(priorSelectedMenuValue, menuValue);
        else
            *priorSelectedMenuValue = '\0'; // reset it since we've changed menu item.

        return true;
    }

    if ((menuValue != NULL) && (strcmp(menuValue, priorSelectedMenuValue) != 0))
    {
        // avoid chatter when value changes rapidly!
    uint32_t now=getTick();

        uint32_t interval=now - lastValueUpdate;
        lastValueUpdate = now;
        if (interval < 1000)
            return false;
        strcpy(priorSelectedMenuValue, menuValue);
        return true;
    }

    return false;
}
/*
Normally we determine if we should say the word menu if a menu entry has no
associated value that can be changed.
There are some menus however with no associated value which are not submenus,
e.g. the entries under Channels, contacts, Info,
which are navigable but not modifyable.
*/
static bool ScreenContainsReadOnlyEntries(int menuScreen)
{
    switch (menuScreen)
    {
    case MENU_CHANNEL:
    case MENU_CONTACTS:
    case MENU_INFO:
        return true;
    }
    return false;
}

static void announceMenuItemIfNeeded(char* name, char* value, bool editMode)
{
    if (state.settings.vpLevel < vpLow)
        return;

    if ((name == NULL) || (*name == '\0'))
        return;

    if (DidSelectedMenuItemChange(name, value) == false)
        return;

    // Stop any prompt in progress and/or clear the buffer.
    vp_flush();

    vp_announceText(name, vpqDefault);
// We determine if we should say the word Menu as follows:
// The name has no  associated value ,
// i.e. does not represent a modifyable name/value pair.
// We're not in edit mode.
// The screen is navigable but entries  are readonly.
    if (!value && !editMode && !ScreenContainsReadOnlyEntries(state.ui_screen))
        vp_queueStringTableEntry(&currentLanguage->menu);

    if (editMode)
        vp_queuePrompt(PROMPT_EDIT);
    if ((value != NULL) && (*value != '\0'))
        vp_announceText(value, vpqDefault);

    vp_play();
}

#define ELLIPSIS "..." ///< Ends an entry cut to fit.

/*
 * Print a menu entry cut to maxWidth pixels, in the menu font: entries of a
 * list keep one font, so they are cut rather than shrunk, and a cut entry
 * ends with an ellipsis.
 */
static void printMenuText(const point_t pos, const textAlign_t align,
                          const color_t color, const uint16_t maxWidth,
                          const char *text)
{
    char buf[2 * MAX_ENTRY_LEN];
    size_t len = gfx_fitText(layout.menu_font, text, maxWidth);
    const bool cut = text[len] != '\0';

    if (cut) {
        const uint16_t dots = gfx_getTextWidth(layout.menu_font, ELLIPSIS);
        len = (maxWidth > dots) ?
                  gfx_fitText(layout.menu_font, text, maxWidth - dots) :
                  0;
        // No space before the dots
        while ((len > 0) && (text[len - 1] == ' '))
            len--;
    }

    if (len > (sizeof(buf) - sizeof(ELLIPSIS)))
        len = sizeof(buf) - sizeof(ELLIPSIS);
    memcpy(buf, text, len);
    buf[len] = '\0';
    if (cut && (maxWidth > 0))
        strcat(buf, ELLIPSIS);
    gfx_print(pos, layout.menu_font, align, color, "%s", buf);
}

uint8_t _ui_menuRows(void)
{
    return ((CONFIG_SCREEN_HEIGHT - 1 - layout.line1_pos.y) / layout.menu_h)
         + 1;
}

#define MORE_MARK_HALF 2 ///< Half the width of the more-entries marks.
#define MORE_MARK_ROOM 4 ///< Pixels the marks take from the values.

/*
 * Whether a list drawn from entry first, rows long, has entries above or
 * below its rows: its marks then take MORE_MARK_ROOM pixels on the right.
 */
static uint16_t moreMarksRoom(const uint8_t first, const uint8_t rows,
                              int (*getEntry)(char *buf, uint8_t max_len,
                                              uint8_t index))
{
    char buf[MAX_ENTRY_LEN];
    const bool below = ((first + rows) <= UINT8_MAX)
                    && (getEntry(buf, sizeof(buf), first + rows) != -1);

    return ((first > 0) || below) ? MORE_MARK_ROOM : 0;
}

/*
 * A mark at the right end of a list row: a triangle pointing up or down,
 * telling that more entries are that way.
 */
static void drawMoreMark(const int16_t rowTop, const bool up,
                         const color_t color)
{
    const int16_t cx = CONFIG_SCREEN_WIDTH - 1 - MORE_MARK_HALF;
    const int16_t cy = rowTop + (layout.menu_h / 2) - 1;

    for (int16_t k = 0; k <= MORE_MARK_HALF; k++) {
        const int16_t y = up ? (cy - 1 + k) : (cy + 1 - k);
        gfx_drawLine((point_t){ cx - k, y }, (point_t){ cx + k, y }, color);
    }
}

/*
 * Marks on the first and last rows of a list drawn from entry first, shown
 * rows long, when it has entries above or below them.
 */
static void drawMoreMarks(const uint8_t first, const uint8_t shown,
                          const uint8_t selected,
                          int (*getEntry)(char *buf, uint8_t max_len,
                                          uint8_t index))
{
    char buf[MAX_ENTRY_LEN];
    const int16_t top = layout.line1_pos.y - layout.menu_h + 3;

    if (shown == 0)
        return;

    if (first > 0) {
        const bool sel = selected == first;
        drawMoreMark(top, true, theme_color(sel ? THEME_BACKGROUND :
                                                  THEME_TEXT));
    }

    const uint8_t last = first + shown - 1;
    if ((last < UINT8_MAX) && (getEntry(buf, sizeof(buf), last + 1) != -1)) {
        const bool sel = selected == last;
        drawMoreMark(top + ((shown - 1) * layout.menu_h), false,
                     theme_color(sel ? THEME_BACKGROUND : THEME_TEXT));
    }
}

/*
 * A menu list. Optional: a value printed on the right of each entry, and
 * entries drawn grey, as having nothing to do.
 */
static void drawMenuList(uint8_t selected,
                         int (*getCurrentEntry)(char *buf, uint8_t max_len,
                                                uint8_t index),
                         int (*getValue)(char *buf, uint8_t max_len,
                                         uint8_t index),
                         bool (*isGrey)(uint8_t index))
{
    point_t pos = layout.line1_pos;
    // Number of menu entries that fit in the screen height
    uint8_t entries_in_screen = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;
    uint8_t scroll = 0;
    char entry_buf[MAX_ENTRY_LEN] = "";
    char value_buf[MAX_ENTRY_LEN] = "";
    color_t text_color = theme_color(THEME_TEXT);
    // If selection is off the screen, scroll screen
    if(selected >= entries_in_screen)
        scroll = selected - entries_in_screen + 1;
    const uint16_t room = moreMarksRoom(scroll, entries_in_screen,
                                        getCurrentEntry);
    for(int item=0, result=0; (result == 0) && (pos.y < CONFIG_SCREEN_HEIGHT); item++)
    {
        // Call function pointer to get current menu entry string
        result = (*getCurrentEntry)(entry_buf, sizeof(entry_buf), item+scroll);
        if(result != -1)
        {
            const uint8_t index = item + scroll;
            const bool grey = (isGrey != NULL) && isGrey(index);
            value_buf[0] = '\0';
            if (getValue != NULL)
                getValue(value_buf, sizeof(value_buf), index);

            text_color = grey ? theme_color(THEME_DIM) : theme_color(THEME_TEXT);
            if(index == selected)
            {
                text_color = theme_color(THEME_BACKGROUND);
                // Draw rectangle under selected item, compensating for text height
                point_t rect_pos = {0, pos.y - layout.menu_h + 3};
                gfx_drawRect(rect_pos, CONFIG_SCREEN_WIDTH, layout.menu_h,
                             grey ? theme_color(THEME_DIM) : theme_color(THEME_HIGHLIGHT), true);
                announceMenuItemIfNeeded(entry_buf,
                                         (value_buf[0] != '\0') ? value_buf
                                                                : NULL,
                                         false);
            }
            const point_t valuePos = { pos.x + room, pos.y };
            printMenuText(pos, TEXT_ALIGN_LEFT, text_color,
                          _ui_lineWidth() - room, entry_buf);
            if (value_buf[0] != '\0')
                printMenuText(valuePos, TEXT_ALIGN_RIGHT, text_color,
                              _ui_lineWidth() - room, value_buf);
            pos.y += layout.menu_h;
        }
    }

    drawMoreMarks(scroll, (pos.y - layout.line1_pos.y) / layout.menu_h,
                  selected, getCurrentEntry);
}

void _ui_drawMenuList(uint8_t selected, int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index))
{
    drawMenuList(selected, getCurrentEntry, NULL, NULL);
}

void _ui_drawMenuListValue(ui_state_t* ui_state, uint8_t selected,
                           int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index),
                           int (*getCurrentValue)(char *buf, uint8_t max_len, uint8_t index))
{
    point_t pos = layout.line1_pos;
    // Number of menu entries that fit in the screen height
    uint8_t entries_in_screen = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;
    uint8_t scroll = 0;
    char entry_buf[MAX_ENTRY_LEN] = "";
    char value_buf[MAX_ENTRY_LEN] = "";
    color_t text_color = theme_color(THEME_TEXT);
    // If selection is off the screen, scroll screen
    if(selected >= entries_in_screen)
        scroll = selected - entries_in_screen + 1;
    const uint16_t room = moreMarksRoom(scroll, entries_in_screen,
                                        getCurrentEntry);
    for(int item=0, result=0; (result == 0) && (pos.y < CONFIG_SCREEN_HEIGHT); item++)
    {
        // Call function pointer to get current menu entry string
        result = (*getCurrentEntry)(entry_buf, sizeof(entry_buf), item+scroll);
        // Call function pointer to get current entry value string
        result = (*getCurrentValue)(value_buf, sizeof(value_buf), item+scroll);
        if(result != -1)
        {
            text_color = theme_color(THEME_TEXT);
            if(item + scroll == selected)
            {
                // Draw rectangle under selected item, compensating for text height
                // If we are in edit mode, draw a hollow rectangle
                text_color = theme_color(THEME_BACKGROUND);
                bool full_rect = true;
                if(ui_state->edit_mode)
                {
                    text_color = theme_color(THEME_TEXT);
                    full_rect = false;
                }
                point_t rect_pos = {0, pos.y - layout.menu_h + 3};
                gfx_drawRect(rect_pos, CONFIG_SCREEN_WIDTH, layout.menu_h, theme_color(THEME_HIGHLIGHT), full_rect);
                bool editModeChanged = priorEditMode != ui_state->edit_mode;
                priorEditMode = ui_state->edit_mode;
                // force the menu item to be spoken  when the edit mode changes.
                // E.g. when pressing Enter on Display Brightness etc.
                if (editModeChanged)
                    priorSelectedMenuName[0]='\0';
                if (!ui_state->edit_mode || editModeChanged)
                {// If in edit mode, only want to speak the char being entered,,
            //not repeat the entire display.
                    announceMenuItemIfNeeded(entry_buf, value_buf,
                                             ui_state->edit_mode);
                }
            }
            // The value whole, the name in what is left of the line
            uint16_t line = _ui_lineWidth() - room;
            uint16_t gap = 2 * gfx_getTextWidth(layout.menu_font, " ");
            uint16_t valueWidth = gfx_getTextWidth(layout.menu_font,
                                                   value_buf);
            if (valueWidth > line)
                valueWidth = line;
            uint16_t nameWidth = 0;
            if (valueWidth == 0)
                nameWidth = line;
            else if ((valueWidth + gap) < line)
                nameWidth = line - valueWidth - gap;

            printMenuText(pos, TEXT_ALIGN_LEFT, text_color, nameWidth,
                          entry_buf);
            const point_t valuePos = { pos.x + room, pos.y };
            printMenuText(valuePos, TEXT_ALIGN_RIGHT, text_color, line,
                          value_buf);
            pos.y += layout.menu_h;
        }
    }

    // Editing draws the selected entry hollow, in the text colour
    drawMoreMarks(scroll, (pos.y - layout.line1_pos.y) / layout.menu_h,
                  ui_state->edit_mode ? UINT8_MAX : selected,
                  getCurrentEntry);
}

int _ui_getMenuTopEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= menu_num) return -1;
    sniprintf(buf, max_len, "%s", menu_items[index]);
    return 0;
}

int _ui_getSettingsEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_num) return -1;
#if defined(CONFIG_SSTV) && !defined(CONFIG_SMS_HISTORY)
    if (index == S_SSTV) {
        sniprintf(buf, max_len, "SSTV: %s",
                  state.sstvScreenshot ? currentLanguage->msgScreen :
                                         currentLanguage->msgTestCard);
        return 0;
    }
#endif
    sniprintf(buf, max_len, "%s", settings_items[index]);
    return 0;
}

int _ui_getDisplayEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= display_num) return -1;
    sniprintf(buf, max_len, "%s", display_items[index]);
    return 0;
}

int _ui_getDisplayValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= display_num) return -1;
    uint8_t value = 0;
    switch(index)
    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case D_BRIGHTNESS:
            value = last_state.settings.brightness;
            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
        case D_CONTRAST:
            value = last_state.settings.contrast;
            break;
#endif
        case D_TIMER:
            sniprintf(buf, max_len, "%s",
                     display_timer_values[last_state.settings.display_timer]);
            return 0;
        case D_BATTERY:
            sniprintf(buf, max_len, "%s",
                     (last_state.settings.showBatteryIcon) ?
                     currentLanguage->on :
                     currentLanguage->off);
	    return 0;
        case D_SMETER:
            _ui_getTuningValue(buf, max_len, TUNE_SMETER_SCALE);
            return 0;
#ifdef UI_LARGE_HOME
        case D_HOME_SCREEN:
            _ui_getTuningValue(buf, max_len, TUNE_HOME_SCREEN);
            return 0;
#endif
        case D_BOOT_SCREEN:
            _ui_getTuningValue(buf, max_len, TUNE_BOOT_SCREEN);
            return 0;
#ifdef CONFIG_BOOT_PICTURE
        case D_BOOT_TIME:
            return _ui_settingsListValue(buf, max_len, SETTING_BOOT_TIME);
#endif
        case D_MENU_MEMORY:
            _ui_getTuningValue(buf, max_len, TUNE_MENU_MEMORY);
            return 0;
#ifdef CONFIG_FILE_BROWSER
        case D_TEXT_SCROLL:
            _ui_getTuningValue(buf, max_len, TUNE_TEXT_SCROLL);
            return 0;
#endif
        case D_BATTERY_TRIM:
            sniprintf(buf, max_len, "%+d mV",
                      last_state.settings.vbatTrim * BATTERY_TRIM_STEP_MV);
            return 0;
#ifdef CONFIG_PIX_FMT_RGB565
        case D_THEME:
            sniprintf(buf, max_len, "%s",
                      theme_name(last_state.settings.theme));
            return 0;
        default:
#ifdef CONFIG_THEME_AUTO
            if ((index >= D_NIGHT) && (index <= D_NIGHT_LAST)) {
                _ui_settingsListValue(buf, max_len,
                                      SETTING_NIGHT_MODE + index - D_NIGHT);
                return 0;
            }
#endif
            if (index >= D_THEME_COLOR) {
                const uint8_t pick =
                    last_state.settings.themeCustom[index - D_THEME_COLOR];
                sniprintf(buf, max_len, "%s", theme_paletteName(pick));
                return 0;
            }
            break;
#endif
    }
    sniprintf(buf, max_len, "%d", value);
    return 0;
}

#ifdef CONFIG_GPS
static const char *const gpsFormatNames[GPS_FORMATS] = {
    "DD",
    "DMS",
    "UTM",
    "MGRS",
};

#ifdef CONFIG_FLASH_FS
static const char *const gpxLogNames[GPX_LOG_MODES] = {
    "Off",
    "10 s",
    "30 s",
    "60 s",
};

static const char *const gpsSurveyNames[GPS_SURVEY_MODES] = {
    "Off",
    "2 s",
    "5 s",
    "15 s",
};
#endif

int _ui_getSettingsGPSEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_gps_num) return -1;
    sniprintf(buf, max_len, "%s", settings_gps_items[index]);
    return 0;
}

int _ui_getSettingsGPSValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_gps_num) return -1;
    switch(index)
    {
        case G_ENABLED:
            sniprintf(buf, max_len, "%s", (last_state.settings.gps_enabled) ?
                                                      currentLanguage->on  :
                                                      currentLanguage->off);
            break;
#ifdef CONFIG_RTC
        case G_SET_TIME:
            sniprintf(buf, max_len, "%s", (last_state.settings.gpsSetTime) ?
                                               currentLanguage->on :
                                               currentLanguage->off);
            break;
        case G_TIMEZONE:
        {
            int8_t tz_hr = (last_state.settings.utc_timezone / 2);
            int8_t tz_mn = (last_state.settings.utc_timezone % 2) * 5;
            char   sign  = ' ';

            if(last_state.settings.utc_timezone > 0)
            {
                sign = '+';
            }
            else if(last_state.settings.utc_timezone < 0)
            {
                sign   = '-';
                tz_hr *= (-1);
                tz_mn *= (-1);
            }

            sniprintf(buf, max_len, "%c%d.%d", sign, tz_hr, tz_mn);
        }
            break;
#endif
        case G_FORMAT:
            sniprintf(buf, max_len, "%s",
                      gpsFormatNames[last_state.settings.gpsFormat]);
            break;
        case G_TRIP_TO:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.gpsTripTo ? "To start" :
                                                      "From start");
            break;
#ifdef CONFIG_FLASH_FS
        case G_GPX_LOG:
            sniprintf(buf, max_len, "%s",
                      gpxLogNames[last_state.settings.gpxLog]);
            break;
        case G_SURVEY:
            sniprintf(buf, max_len, "%s",
                      gpsSurveyNames[last_state.settings.gpsSurvey]);
            break;
#endif
    }
    return 0;
}
#endif

/* The UI state of the radio settings drawn, for the list's getters. */
static const ui_state_t *radioUi;

int _ui_getRadioEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= _ui_radioCount(radioUi)) return -1;
    if(radioUi->radio_section == RADIO_SECTION_LIST)
    {
        sniprintf(buf, max_len, "%s", _ui_radioSectionName(index));
        return 0;
    }
    sniprintf(buf, max_len, "%s",
              settings_radio_items[_ui_radioItem(radioUi, index)]);
    return 0;
}

int _ui_getRadioValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= _ui_radioCount(radioUi))
        return -1;
    if(radioUi->radio_section == RADIO_SECTION_LIST)
    {
        buf[0] = '\0';
        return 0;
    }
    index = _ui_radioItem(radioUi, index);

    // Only returning the sign
    if(index == R_DIRECTION)
    {
        buf[0] = (last_state.channel.tx_frequency >= last_state.channel.rx_frequency) ? '+' : '-';
        buf[1] = '\0';

        return 0;
    }

    // Return an x.y string
    uint32_t value  = 0;
    switch(index)
    {
        case R_OFFSET:
        {
            uint32_t txFreq = last_state.channel.tx_frequency;
            uint32_t rxFreq = last_state.channel.rx_frequency;

            // Yes, we're basically reinventing the abs() here. The problem is
            // that abs() works on signed integers and using it would mean
            // casting values back and forth between signed and unsigned.
            if(txFreq > rxFreq)
                value = txFreq - rxFreq;
            else
                value = rxFreq - txFreq;
        }
            break;

        case R_STEP:
            value = freq_steps[last_state.step_index];
            break;
#ifdef CONFIG_FREQ_TRIM
        case R_FREQ_TRIM: {
            const int8_t trim = last_state.settings.freqTrim;
            const uint8_t size = (trim < 0) ? -trim : trim;
            sniprintf(buf, max_len, "%c%u.%u ppm", (trim < 0) ? '-' : '+',
                      size / 10U, size % 10U);
            return 0;
        }
#endif
#ifdef CONFIG_MASTER_TX_POWER
        case R_TX_POWER:
            sniprintf(buf, max_len, "%s",
                      tx_power_level_label(
                          last_state.settings.masterTxPowerLevel));
            return 0;
        case R_TX_POWER_CUSTOM:
            sniprintf(buf, max_len, "%u",
                      last_state.settings.masterTxPowerCustom);
            return 0;
        case R_TX_LOW_TRIM:
            sniprintf(buf, max_len, "%+d", last_state.settings.txLowTrim);
            return 0;
#endif
#if defined(CONFIG_OOK) || defined(CONFIG_CW)
        case R_PULSE_PA_HOLD:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.pulse_pa_hold ? "On" : "Off");
            return 0;
        case R_PULSE_PA_LEAD:
            sniprintf(buf, max_len, "%u ms",
                      last_state.settings.pulse_pa_lead_ms);
            return 0;
#endif
#ifdef CONFIG_DEVIATION_SETTINGS
        case R_M17_DEVIATION:
            sniprintf(buf, max_len, "%u Hz",
                      last_state.settings.m17_deviation_hz);
            return 0;
        case R_YSF_DEVIATION:
            sniprintf(buf, max_len, "%u Hz",
                      last_state.settings.ysf_deviation_hz);
            return 0;
        case R_DMR_DEVIATION:
            sniprintf(buf, max_len, "%u Hz",
                      last_state.settings.dmr_deviation_hz);
            return 0;
#endif
#ifdef CONFIG_CHIP_MODEM
#ifndef CONFIG_CHIP_MODEM_ONLY
        case R_CHIP_PATH:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.chip_path ? "Chip" : "MCU");
            return 0;
#endif
        case R_CHIP_RX_INV_VHF:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.chip_rx_inv_vhf ? "On" : "Off");
            return 0;
        case R_CHIP_RX_INV_UHF:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.chip_rx_inv_uhf ? "On" : "Off");
            return 0;
        case R_CHIP_TX_INVERT:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.chip_tx_invert ? "On" : "Off");
            return 0;
        case R_CHIP_RX_GAIN:
            sniprintf(buf, max_len, "x%u", last_state.settings.chip_rx_gain);
            return 0;
        case R_CHIP_IDLE:
            sniprintf(buf, max_len, "%s",
                      chipIdleNames[last_state.settings.chip_idle]);
            return 0;
        case R_CHIP_DIBITS:
            sniprintf(buf, max_len, "%s",
                      chipDibitNames[last_state.settings.chip_dibits]);
            return 0;
        case R_CHIP_TIMEOUT:
            sniprintf(buf, max_len, "%s",
                      chipTimeoutNames[last_state.settings.chip_timeout]);
            return 0;
#endif
#ifdef CONFIG_SCAN
        case R_SCAN_RESUME:
        case R_SCAN_HANG:
        case R_SCAN_DWELL:
        case R_SCAN_LOWER:
        case R_SCAN_UPPER:
        case R_SCAN_PTT:
        case R_SCAN_PRIORITY:
        case R_SCAN_PRIORITY_TIME:
        case R_SCAN_PRIORITY_ON_STOP:
        case R_SCAN_GUARD:
        case R_SCAN_LISTEN_FM:
        case R_SCAN_LISTEN_TONE:
        case R_SCAN_LISTEN_DMR:
        case R_SCAN_LISTEN_M17:
        case R_SCAN_LISTEN_YSF:
        case R_SCAN_DELETE:
        case R_SCAN_LIST:
            ui_scanSettingValue(buf, max_len, index - R_SCAN_RESUME,
                                &last_state.settings);
            return 0;
#endif
#ifdef CONFIG_DUAL_WATCH
        case R_DUAL_WATCH:
        case R_DUAL_MODE:
        case R_DUAL_QUIET:
        case R_DUAL_INTERVAL:
        case R_DUAL_HANG:
        case R_DUAL_GUARD:
        case R_DUAL_ALERT:
        case R_DUAL_PTT:
        case R_DUAL_LIST:
        case R_DUAL_ROUND:
            ui_dualSettingValue(buf, max_len, index - R_DUAL_WATCH,
                                &last_state.settings);
            return 0;
#endif
#ifdef CONFIG_FLASH_FS
        case R_LOG_FLUSH_RX: {
            static const char *const choices[LOG_FLUSH_RX_COUNT] = {
                "Off", "On", "At 50%", "At 75%", "At 90%",
            };
            sniprintf(buf, max_len, "%s",
                      choices[last_state.settings.log_flush_rx
                              % LOG_FLUSH_RX_COUNT]);
            return 0;
        }
        case R_LOG_PERIOD:
            sniprintf(buf, max_len, "%lu s",
                      (unsigned long)(log_periodMs(
                                          last_state.settings.log_period)
                                      / 1000));
            return 0;
        case R_LOG_LEVEL: {
            static const char *const levels[] = {
                "Error", "Warning", "Info", "Debug",
            };
            sniprintf(buf, max_len, "%s",
                      levels[last_state.settings.log_level]);
            return 0;
        }
        case R_LOG_RING:
            sniprintf(buf, max_len, "%u KB",
                      (unsigned)(log_ringSize(last_state.settings.log_ring)
                                 / 1024));
            return 0;
#endif
#ifdef CONFIG_YSF
        case R_YSF_PREAMBLE:
            _ui_getTuningValue(buf, max_len, TUNE_YSF_PREAMBLE);
            return 0;
#endif
#ifdef CONFIG_BANDPLAN
        case R_SHIFT_REGION:
            sniprintf(buf, max_len, "Region %u",
                      (unsigned)(last_state.settings.bandplan_region + 1));
            return 0;
        case R_SHIFT_AUTO:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.shift_auto ? "On" : "Off");
            return 0;
#endif
#ifdef CONFIG_TX_STATUS
        case R_TX_STATUS:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.tx_status ? "On" : "Off");
            return 0;
        case R_TX_TIMER: {
            const uint16_t s = txstatus_timerS(last_state.settings.tx_timer);

            if (s == 0)
                sniprintf(buf, max_len, "Off");
            else
                sniprintf(buf, max_len, "%u:%02u", (unsigned)(s / 60),
                          (unsigned)(s % 60));
            return 0;
        }
        case R_TX_TIMER_END:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.txTimerEnd ? "Ends TX"
                                                     : "Shown only");
            return 0;
        case R_TOT_ALERT: {
            const uint16_t s = txTimer_alertS(last_state.settings.totAlert);

            if (s == 0)
                sniprintf(buf, max_len, "Off");
            else
                sniprintf(buf, max_len, "%u s before", (unsigned)s);
            return 0;
        }
        case R_PTT_TOGGLE:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.pttToggle ? "On" : "Off");
            return 0;
#endif
#ifdef CONFIG_EVENT_LOG
        case R_EVENT_LOG:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.event_log ? "On" : "Off");
            return 0;
#endif
#ifdef CONFIG_USB_MTP
        case R_USB_FILES:
            buf[0] = '\0';
            return 0;
        case R_USB_FILES_END:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.usbFilesExit ? "PC Close" : "Back");
            return 0;
#endif
#ifdef CONFIG_FILE_TRANSFER
        case R_FILE_RX:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.fileRx ? "On (answers)" : "Off");
            return 0;
        case R_SHARE_SPARE:
            return _ui_settingsListValue(buf, max_len, SETTING_SHARE_SPARE);
        case R_FILE_RETRY:
            return _ui_settingsListValue(buf, max_len, SETTING_FILE_RETRY);
#endif
#ifdef CONFIG_TX_IN_MENUS
        case R_TX_IN_MENUS:
            return _ui_settingsListValue(buf, max_len, SETTING_TX_IN_MENUS);
        case R_TX_OWN:
            return _ui_settingsListValue(buf, max_len, SETTING_TX_OWN);
#endif
#ifdef CONFIG_MIC_COMP
        case R_MIC_COMP:
            return _ui_settingsListValue(buf, max_len, SETTING_MIC_COMP);
#endif
#ifdef CONFIG_SCREENSHOT
        case R_SCREENSHOT_KEY: {
            static const char *const names[SCREENSHOT_KEYS] = {
                [SCREENSHOT_KEY_OFF] = "Off",
                [SCREENSHOT_KEY_F1] = "Moni+F1",
            };
            sniprintf(buf, max_len, "%s",
                      names[last_state.settings.screenshotKey
                            % SCREENSHOT_KEYS]);
            return 0;
        }
#endif
    }

    uint32_t div    = 1;
    char     prefix = ' ';

    if(value >= 1000000)
    {
        prefix = 'M';
        div    = 1000000;
    }
    else if(value >= 1000)
    {
        prefix = 'k';
        div    = 1000;
    }

    // NOTE: casts are there only to squelch -Wformat warnings on the
    // sniprintf.
    char str[16];
    sniprintf(str, sizeof(str), "%u.%u", (unsigned int)(value / div),
                                        (unsigned int)(value % div));
    stripTrailingZeroes(str);
    sniprintf(buf, max_len, "%s%cHz", str, prefix);

    return 0;
}

#ifdef CONFIG_M17
int _ui_getM17EntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_m17_num) return -1;
    sniprintf(buf, max_len, "%s", settings_m17_items[index]);
    return 0;
}

int _ui_getM17ValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_m17_num)
        return -1;

    switch(index)
    {
        case M17_CALLSIGN:
            sniprintf(buf, max_len, "%s", last_state.settings.callsign);
            break;

        case M17_METATEXT:
            // limit display to 8 characters
            if (strlen(last_state.settings.M17_meta_text) > 7)
            {
                char tmp[8];
                memcpy(tmp, last_state.settings.M17_meta_text, 7);
                tmp[7] = 0;
                // append asterisk to indicate more characters than displayed
                sniprintf(buf, max_len, "%s*", tmp);
            }
            else
                sniprintf(buf, max_len, "%s", last_state.settings.M17_meta_text);
        break;

        case M17_CAN:
            sniprintf(buf, max_len, "%d", last_state.settings.m17_can);
            break;
        case M17_CAN_RX:
            sniprintf(buf, max_len, "%s", (last_state.settings.m17_can_rx) ?
                                                           currentLanguage->on :
                                                           currentLanguage->off);
            break;
#ifdef CONFIG_M17_DEST
        case M17_ITEM_DEST:
            sniprintf(buf, max_len, "%s", last_state.settings.m17_dest);
            break;
        case M17_ITEM_CMD_SEND:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.m17CmdSend == M17_CMD_SEND_NOW)
                          ? "Now"
                          : "PTT");
            break;
        case M17_ITEM_CMD_LENGTH: {
            static const uint16_t ms[] = { 240, 480, 1000 };
            sniprintf(buf, max_len, "%u ms",
                      ms[last_state.settings.m17CmdLength % ARRAY_SIZE(ms)]);
            break;
        }
#endif
#ifdef CONFIG_M17_BERT
        case M17_ITEM_BERT:
            buf[0] = '\0';
            break;
#endif
#ifdef CONFIG_M17_BUSY_WAIT
        case M17_ITEM_BUSY_WAIT: {
            static const uint8_t sec[] = { 0, 2, 5, 10 };
            const uint8_t s = sec[last_state.settings.m17BusyWait];
            if (s == 0)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                sniprintf(buf, max_len, "%u s", s);
            break;
        }
#endif
#ifdef CONFIG_M17_FAST
        case M17_ITEM_SPEED:
            return _ui_settingsListValue(buf, max_len, SETTING_M17_SPEED);

        case M17_ITEM_PREAMBLE:
            return _ui_settingsListValue(buf, max_len, SETTING_M17_PREAMBLE);
#endif
    }

    return 0;
}
#endif

#ifdef CONFIG_RTTY
static int _ui_getRTTYEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_rtty_num)
        return -1;

    sniprintf(buf, max_len, "%s", settings_rtty_items[index]);
    return 0;
}

static int _ui_getRTTYValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_rtty_num)
        return -1;

    switch (index) {
        case RTTY_SMS_MODE:
            sniprintf(buf, max_len, "%s", last_state.settings.rtty_sms_enabled
                                                ? currentLanguage->on
                                                : currentLanguage->off);
            break;
        case RTTY_SMS_SOURCE:
            sniprintf(buf, max_len, "%lu",
                      (unsigned long)last_state.settings.rtty_sms_source);
            break;
        case RTTY_SMS_DESTINATION:
            sniprintf(buf, max_len, "%lu",
                      (unsigned long)last_state.settings.rtty_sms_destination);
            break;
    }

    return 0;
}

void _ui_drawSettingsRTTY(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "RTTY Settings");

    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getRTTYEntryName, _ui_getRTTYValueName);
}
#endif

#ifdef CONFIG_SMS_HISTORY
static void _ui_drawMessageEditor(const ui_state_t *ui_state, const char *text)
{
    const int16_t max_x = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;
    const int16_t clip_top = layout.line2_pos.y;
    const int16_t bar_y = CONFIG_SCREEN_HEIGHT - layout.bottom_h - 3;
    const int16_t clip_bottom = bar_y - 2;
    point_t text_start = layout.line3_pos;
    point_t cursor = text_start;
    const int16_t line_height = gfx_measureText(layout.message_font, "",
                                                text_start.x, max_x, 0);
    const size_t length = strlen(text);
    size_t position = ui_state->input_position;
    const long long elapsed = getTick() - ui_state->last_keypress;
    const bool active = (ui_state->last_keypress != 0) &&
                        (elapsed < input_longPressMs());

    if ((ui_state->last_keypress != 0) && !active && (position < length))
        position++;
    if (position > length)
        position = length;

    uint16_t cursor_width = 0;
    for (size_t index = 0; index <= position; index++) {
        const char character = index < length ? text[index] : '_';
        if (character == '\n') {
            cursor.x = text_start.x;
            cursor.y += line_height;
            continue;
        }
        const char glyph[] = {character, '\0'};
        cursor_width = gfx_getTextWidth(layout.message_font, glyph);
        if (cursor.x + cursor_width > max_x) {
            cursor.x = text_start.x;
            cursor.y += line_height;
        }
        if (index != position)
            cursor.x += cursor_width;
    }

    const int16_t scroll = cursor.y + 1 > clip_bottom
                               ? cursor.y + 1 - clip_bottom : 0;
    text_start.y -= scroll;
    cursor.y += 1 - scroll;

    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.menu_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), "Message");
    gfx_printBufferClipped(text_start, layout.message_font, TEXT_ALIGN_LEFT,
                           theme_color(THEME_TEXT), text, max_x, clip_top, clip_bottom);
    if ((cursor.y >= clip_top) && (cursor.y <= clip_bottom) &&
        (cursor_width > 0)) {
        point_t end = {cursor.x + cursor_width - 1, cursor.y};
        gfx_drawLine(cursor, end, theme_color(THEME_TEXT));
    }

    const uint16_t bar_width = max_x - layout.horizontal_pad;
    point_t bar = {layout.horizontal_pad, bar_y};
    gfx_drawRect(bar, bar_width, 3, theme_color(THEME_TEXT), false);
    if (active && (bar_width > 2)) {
        const uint16_t remaining = (bar_width - 2) *
            (input_longPressMs() - elapsed) / input_longPressMs();
        if (remaining > 0) {
            point_t fill = {bar.x + 1, bar.y + 1};
            gfx_drawRect(fill, remaining, 1, theme_color(THEME_TEXT), true);
        }
    }
}
#endif

#ifdef CONFIG_POCSAG
static int _ui_getPOCSAGEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_pocsag_num)
        return -1;

    sniprintf(buf, max_len, "%s", settings_pocsag_items[index]);
    return 0;
}

static int _ui_getPOCSAGValueName(char *buf, uint8_t max_len, uint8_t index)
{
    switch (index) {
        case POCSAG_RIC:
            sniprintf(buf, max_len, "%lu",
                      (unsigned long)last_state.settings.pocsag_ric);
            break;
        case POCSAG_BAUD:
            sniprintf(buf, max_len, "%u",
                      last_state.settings.pocsag_baud == 0U
                          ? 1200U : last_state.settings.pocsag_baud);
            break;
        case POCSAG_OWN_RIC:
            sniprintf(buf, max_len, "%lu",
                      (unsigned long)last_state.settings.pocsag_own_ric);
            break;
#ifdef CONFIG_DATA_RX
#ifndef CONFIG_RX_TAP_I2S
        case POCSAG_PAGERS: {
            static const char *const names[] = { "Both", "POCSAG", "FLEX" };
            sniprintf(buf, max_len, "%s",
                      names[last_state.settings.pagerRx % PAGER_RX_NUM]);
            break;
        }
#endif
        case POCSAG_RIC_FILTER:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.pocsagRicFilter ==
                       POCSAG_RIC_FILTER_LISTED) ? "Listed" : "All");
            break;
        case POCSAG_RECEIVED:
            sniprintf(buf, max_len, "%u", (unsigned)pocsagRx_pageCount());
            break;
        case POCSAG_SAVE:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.pocsagSave ? "On" : "Off");
            break;
        case POCSAG_COMBINE:
            return _ui_settingsListValue(buf, max_len, SETTING_POCSAG_COPIES);
#endif
#ifdef CONFIG_TX_FREQ_SHIFT
        case POCSAG_TX_SHIFT:
            _ui_getTuningValue(buf, max_len, TUNE_POCSAG_TX_SHIFT);
            break;
#endif
        default:
            return -1;
    }

    return 0;
}

void _ui_drawSettingsPOCSAG(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "POCSAG Settings");

    if (ui_state->edit_pocsag_ric) {
        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font, TEXT_ALIGN_LEFT,
                      theme_color(THEME_TEXT), "Destination RIC");
        gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", ui_state->new_callsign);
    } else {
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                              _ui_getPOCSAGEntryName, _ui_getPOCSAGValueName);
    }
}

#ifdef CONFIG_DATA_RX
void _ui_drawPOCSAGLog(ui_state_t *ui_state)
{
    const size_t count = pocsagRx_pageCount();
    char name[POCSAG_RIC_NAME_SIZE];
    struct pocsagPage page;

    gfx_clearScreen();
    if (!pocsagRx_getPage(ui_state->menu_selected, &page)) {
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "POCSAG RX");
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "No pages");
        return;
    }

    const datetime_t local = utcToLocalTime(page.time,
                                            state.settings.utc_timezone);
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "POCSAG RX %u/%u",
              ui_state->menu_selected + 1U, (unsigned)count);
    pocsagRx_ricName(page.ric, name, sizeof(name));
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_TEXT), "%lu %s", (unsigned long)page.ric, name);
    gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_TEXT), "%s%u %02d:%02d %02d/%02d x%u",
              page.flex ? "FLEX " : "F", page.function, local.hour,
              local.minute, local.date, local.month, page.copies);
    gfx_printBuffer(layout.line3_pos, layout.line3_font, TEXT_ALIGN_LEFT,
                    theme_color(THEME_TEXT), page.text);
}
#endif
#endif

#ifdef CONFIG_CW
static int _ui_getCWEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_cw_num)
        return -1;

    sniprintf(buf, max_len, "%s", settings_cw_items[index]);
    return 0;
}

static int _ui_getCWValueName(char *buf, uint8_t max_len, uint8_t index)
{
    switch (index) {
        case CW_WPM:
            sniprintf(buf, max_len, "%u",
                      last_state.settings.cw_wpm == 0U
                          ? 20U : last_state.settings.cw_wpm);
            break;
        case CW_KEYING:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.cw_keying == CW_KEYING_AUDIO
                          ? "Audio" : "Carrier");
            break;
        default:
            return -1;
    }

    return 0;
}

void _ui_drawSettingsCW(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "CW Settings");

    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getCWEntryName, _ui_getCWValueName);
}
#endif

#ifdef CONFIG_SMS_HISTORY
#define SMS_PREVIEW_LEN 7U ///< Characters of the message the compose list shows.

static const ui_state_t *smsDisplayState;

static const char *_ui_onOff(const bool on)
{
    return on ? currentLanguage->on : currentLanguage->off;
}

// The Messages menu drawn: its rows are entries of the page shown
static const ui_state_t *smsMenuState;

static int _ui_getSmsMenuItem(char *buf, uint8_t max_len, uint8_t row)
{
    const char *name;

    switch (_ui_msgMenuItem(smsMenuState, row)) {
        case SMS_MENU_NEW:
            name = currentLanguage->msgNew;
            break;
        case SMS_MENU_INBOX:
            name = currentLanguage->msgInbox;
            break;
        case SMS_MENU_CONTACTS:
            name = currentLanguage->contacts;
            break;
#ifdef CONFIG_SSTV
        case SMS_MENU_PICTURE:
            name = currentLanguage->msgPicture;
            break;
#endif
        case SMS_MENU_CLEAR:
            name = currentLanguage->msgClearInbox;
            break;
#ifdef CONFIG_SSTV
        case SMS_MENU_SSTV:
            name = "Source"; // On the SSTV page
            break;
        case SMS_MENU_SSTV_TX_MODE:
            name = currentLanguage->sstvTxMode;
            break;
#endif
#ifdef CONFIG_SSTV_RX
        case SMS_MENU_SSTV_SPEAKER:
            name = currentLanguage->sstvSpeaker;
            break;
#endif
#ifdef CONFIG_SSTV_SAVE
        case SMS_MENU_SSTV_SAVE:
            name = currentLanguage->sstvSave;
            break;
        case SMS_MENU_SSTV_KEEP:
            name = currentLanguage->sstvKeep;
            break;
        case SMS_MENU_SSTV_PICTURES:
            name = currentLanguage->sstvPictures;
            break;
#endif
#ifdef CONFIG_M17
        case SMS_MENU_MESH_RELAY:
            name = currentLanguage->msgMeshRelay;
            break;
        case SMS_MENU_MESH_ACK:
            name = currentLanguage->msgMeshAck;
            break;
        case SMS_MENU_MESH_TTL:
            name = currentLanguage->msgMeshHops;
            break;
#endif
#if defined(CONFIG_DMR) && defined(CONFIG_GPS)
        case SMS_MENU_DMR_POSITION:
            name = currentLanguage->msgSendPosition;
            break;
#endif
        case SMS_MENU_PTT_TEXT:
            name = currentLanguage->msgTextPtt;
            break;
        case SMS_MENU_REPEAT:
            name = "Repeat"; // Not in the table: no voice prompt has it
            break;
        case SMS_MENU_NOTICE:
            name = "Notice";
            break;
        case SMS_MENU_SOUND:
            name = "Sound";
            break;
        case SMS_MENU_MODES:
            name = "Mode list"; // Likewise
            break;
        case SMS_MENU_ROWS:
            name = "Inbox rows"; // Likewise
            break;
#ifdef CONFIG_MSG_CRYPT
        case SMS_MENU_PRIVATE:
            name = "Private text";
            break;
#endif
#ifdef CONFIG_SSTV
        case SMS_MENU_SSTV_PAGE:
            name = "SSTV";
            break;
#endif
        case SMS_MENU_OPTIONS:
            name = currentLanguage->settings;
            break;
        default:
            return -1;
    }

    sniprintf(buf, max_len, "%s", name);
    return 0;
}

/*
 * The value of a setting of the Messages menu; empty for an action.
 */
static int _ui_getSmsMenuValue(char *buf, uint8_t max_len, uint8_t row)
{
    const uint8_t index = _ui_msgMenuItem(smsMenuState, row);

    buf[0] = '\0';

    switch (index) {
#ifdef CONFIG_SSTV
        case SMS_MENU_SSTV:
            sniprintf(buf, max_len, "%s",
                      state.sstvScreenshot ? currentLanguage->msgScreen :
                                             currentLanguage->msgTestCard);
            break;
        case SMS_MENU_SSTV_TX_MODE: {
            const enum sstv_mode mode = settings_sstvTxMode(&state.settings)
                                      % SSTV_MODES;
            // The other modes go by their short names
            const char *modes[SSTV_MODES] = {
                [SSTV_MODE_MARTIN_M1] = currentLanguage->sstvMartinM1,
                [SSTV_MODE_ROBOT_36] = currentLanguage->sstvRobot36,
                [SSTV_MODE_ROBOT_72] = currentLanguage->sstvRobot72,
                [SSTV_MODE_SCOTTIE_S1] = currentLanguage->sstvScottieS1,
                [SSTV_MODE_SCOTTIE_S2] = currentLanguage->sstvScottieS2,
                [SSTV_MODE_MARTIN_M2] = currentLanguage->sstvMartinM2,
            };
            const char *name = modes[mode];
            sniprintf(buf, max_len, "%s",
                      (name != NULL) ? name : sstv_mode_name(mode));
            break;
        }
#endif
#ifdef CONFIG_SSTV_RX
        case SMS_MENU_SSTV_SPEAKER:
            sniprintf(buf, max_len, "%s",
                      _ui_onOff(state.settings.sstv_rx_speaker));
            break;
#endif
#ifdef CONFIG_SSTV_SAVE
        case SMS_MENU_SSTV_SAVE: {
            const char *modes[SSTV_SAVE_MODES] = { currentLanguage->off,
                                                   currentLanguage->on,
                                                   currentLanguage->sstvFull };
            sniprintf(buf, max_len, "%s",
                      modes[state.settings.sstv_save % SSTV_SAVE_MODES]);
            break;
        }
        case SMS_MENU_SSTV_KEEP:
            sniprintf(buf, max_len, "%lu",
                      (unsigned long)sstvSave_keepCount(
                          state.settings.sstv_keep));
            break;
#endif
#ifdef CONFIG_M17
        case SMS_MENU_MESH_RELAY:
            sniprintf(buf, max_len, "%s", _ui_onOff(state.settings.meshRelay));
            break;
        case SMS_MENU_MESH_ACK:
            sniprintf(buf, max_len, "%s", _ui_onOff(state.settings.meshAck));
            break;
        case SMS_MENU_MESH_TTL:
            sniprintf(buf, max_len, "%u", (unsigned)state.settings.meshTtl);
            break;
#endif
#if defined(CONFIG_DMR) && defined(CONFIG_GPS)
        case SMS_MENU_DMR_POSITION:
            sniprintf(buf, max_len, "%s", currentLanguage->dmr);
            break;
#endif
        case SMS_MENU_PTT_TEXT:
            sniprintf(buf, max_len, "%s",
                      (state.settings.pttText == PTT_TEXT_SEND_LAST)
                          ? currentLanguage->msgPttSendLast
                          : currentLanguage->msgPttCompose);
            break;
        case SMS_MENU_REPEAT:
            _ui_settingsListValue(buf, max_len, SETTING_MSG_REPEAT);
            break;
        case SMS_MENU_NOTICE:
            _ui_settingsListValue(buf, max_len, SETTING_MSG_NOTICE);
            break;
        case SMS_MENU_SOUND:
            _ui_settingsListValue(buf, max_len, SETTING_MSG_SOUND);
            break;
        case SMS_MENU_MODES:
            _ui_settingsListValue(buf, max_len, SETTING_MSG_MODES);
            break;
        case SMS_MENU_ROWS:
            _ui_settingsListValue(buf, max_len, SETTING_MSG_ROWS);
            break;
#ifdef CONFIG_MSG_CRYPT
        case SMS_MENU_PRIVATE:
            sniprintf(buf, max_len, "%s", _ui_onOff(state.settings.msgEncrypt));
            break;
#endif
        default:
            break;
    }

    return (index < SMS_MENU_COUNT) ? 0 : -1;
}

void _ui_drawSmsMenu(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", _ui_msgMenuTitle(ui_state));
    smsMenuState = ui_state;
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getSmsMenuItem, _ui_getSmsMenuValue);
    _ui_msgDrawNotice(ui_state);
}

static int _ui_getSmsTransportItem(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= _ui_msgModesCount(smsMenuState))
        return -1;

    const uint8_t mode = _ui_msgModesItem(smsMenuState, index);
    sniprintf(buf, max_len, "%s",
              (mode == MSG_MODE_MORE) ? "More modes" :
                                        _ui_msgTransportName(mode));
    return 0;
}

void _ui_drawSmsTransport(ui_state_t *ui_state)
{
    const bool more = ui_state->msg_modes == MSG_MODES_MORE;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s",
              more ? "More modes" : currentLanguage->msgNew);
    smsMenuState = ui_state;
    _ui_drawMenuList(ui_state->menu_selected, _ui_getSmsTransportItem);
}

static bool _ui_smsKeyed(const uint8_t transport)
{
    return (transport == SMS_TRANSPORT_CW) || (transport == SMS_TRANSPORT_HELL)
        || (transport == SMS_TRANSPORT_DTMF)
        || (transport == SMS_TRANSPORT_SELCALL);
}

static int _ui_getSmsComposeItem(char *buf, uint8_t max_len, uint8_t index)
{
    const char *names[SMS_COMPOSE_COUNT] = {
        [SMS_COMPOSE_RECIPIENT] = currentLanguage->msgRecipient,
        [SMS_COMPOSE_MESSAGE] = currentLanguage->msgMessage,
        [SMS_COMPOSE_QUICK] = currentLanguage->msgQuickText,
        [SMS_COMPOSE_SEND] = currentLanguage->msgSendNow,
    };

    if (index >= SMS_COMPOSE_COUNT)
        return -1;
    sniprintf(buf, max_len, "%s", names[index]);
    return 0;
}

/*
 * The recipient as the compose list shows it: its contact's name if it has
 * one.
 */
static void _ui_smsRecipient(char *buf, const uint8_t max_len)
{
    const ui_state_t *ui = smsDisplayState;

    if (_ui_smsKeyed(ui->sms_transport)) {
        sniprintf(buf, max_len, "%s", currentLanguage->None);
        return;
    }
    // M17 sends to an empty callsign, and Mesh to its broadcast ID, to all
    const bool m17 = ui->sms_transport == SMS_TRANSPORT_M17;
    const bool mesh = ui->sms_transport == SMS_TRANSPORT_MESH;
    if ((m17 && (ui->new_sms_target[0] == '\0'))
        || (mesh && (strtoul(ui->new_sms_target, NULL, 10) == MESH_BROADCAST))) {
        sniprintf(buf, max_len, "%s", currentLanguage->broadcast);
        return;
    }
    if (ui->new_sms_target[0] == '\0') {
        sniprintf(buf, max_len, "%s", currentLanguage->msgNotSet);
        return;
    }

    struct sms_history_entry e = { 0 };
    char address[MSG_ADDRESS_SIZE];
    e.transport = ui->sms_transport;
    e.flags = SMS_HISTORY_SENT;
    strncpy(e.destination_call, ui->new_sms_target,
            sizeof(e.destination_call) - 1U);
    e.destination = (uint32_t)strtoul(ui->new_sms_target, NULL, 10);
    sniprintf(buf, max_len, "%s",
              _ui_msgPeerName((ui_state_t *)ui, &e, address));
}

/*
 * Whether the message will be encrypted: the name of the key.
 */
static void _ui_smsPrivacy(char *buf, const uint8_t max_len)
{
    buf[0] = '\0';
#ifdef CONFIG_MSG_CRYPT
    const ui_state_t *ui = smsDisplayState;

    if (state.settings.msgEncrypt == 0)
        return;
    const char *key = _ui_msgKeyName((ui_state_t *)ui, ui->sms_transport,
                                     ui->new_sms_target);
    sniprintf(buf, max_len, "%s",
              (key[0] != '\0') ? key : "In clear");
#else
    (void)max_len;
#endif
}

static int _ui_getSmsComposeValue(char *buf, uint8_t max_len, uint8_t index)
{
    switch (index) {
        case SMS_COMPOSE_RECIPIENT:
            _ui_smsRecipient(buf, max_len);
            break;
        case SMS_COMPOSE_MESSAGE: {
            // Its start, the value leaving the name its room
            const char *text = smsDisplayState->new_sms_text;
            if (text[0] == '\0')
                sniprintf(buf, max_len, "%s", currentLanguage->msgNotSet);
            else if (strlen(text) > SMS_PREVIEW_LEN)
                sniprintf(buf, max_len, "%.*s...", (int)SMS_PREVIEW_LEN, text);
            else
                sniprintf(buf, max_len, "%s", text);
            break;
        }
        case SMS_COMPOSE_SEND:
            _ui_smsPrivacy(buf, max_len);
            break;
        case SMS_COMPOSE_QUICK:
            buf[0] = '\0';
            break;
        default:
            return -1;
    }
    return 0;
}

void _ui_drawSmsCompose(ui_state_t *ui_state)
{
    gfx_clearScreen();
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s: %s",
                    _ui_msgTransportName(ui_state->sms_transport),
                    currentLanguage->msgMessage);
    if (ui_state->edit_sms_target) {
        const char *label = _ui_msgAddressLabel(ui_state->sms_transport);
        if (ui_state->sms_target_call)
            label = "Callsign";
        else if (ui_state->sms_transport == SMS_TRANSPORT_MESH)
            label = "ID, # callsign";
        _ui_msgDrawField(label, ui_state->new_sms_target, SMS_TARGET_MAX);
    } else if (ui_state->edit_sms_text) {
        _ui_drawMessageEditor(ui_state, ui_state->new_sms_text);
    } else {
        smsDisplayState = ui_state;
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                              _ui_getSmsComposeItem,
                              _ui_getSmsComposeValue);
    }
    _ui_msgDrawNotice(ui_state);
}

/*
 * What the encryption of a message came to, NULL for one in clear.
 */
static const char *_ui_smsCryptMark(const struct sms_history_entry *entry)
{
    if ((entry->flags & SMS_HISTORY_UNREADABLE) != 0U)
        return "Not readable";
    if ((entry->flags & SMS_HISTORY_REPLAYED) != 0U)
        return "Old copy";
    if ((entry->flags & SMS_HISTORY_ENCRYPTED) != 0U)
        return "Encrypted";
    return NULL;
}

/*
 * An inbox row: its other end, by name if it is a contact, and the start of
 * the text, after _ui_msgMark(); '*' marks one that was encrypted. One that
 * is not readable says so.
 */
static void _ui_smsInboxItem(ui_state_t *ui_state,
                             const struct sms_history_entry *entry, char *buf,
                             const size_t max_len)
{
    char address[MSG_ADDRESS_SIZE];

    const char *mark = _ui_smsCryptMark(entry);
    const bool failed = (entry->flags
                         & (SMS_HISTORY_UNREADABLE | SMS_HISTORY_REPLAYED))
                     != 0U;

    sniprintf(buf, max_len, "%s%s%s: %s", _ui_msgMark(entry),
              (mark != NULL) ? "*" : "",
              _ui_msgPeerName(ui_state, entry, address),
              failed ? mark : entry->text);
}

/*
 * A message in the inbox: on one line, or who and when and the text below.
 */
static void _ui_drawSmsInboxRow(ui_state_t *ui_state,
                                const struct sms_history_entry *entry,
                                point_t pos, const uint8_t lines,
                                const bool selected)
{
    char buf[MAX_ENTRY_LEN + SMS_HISTORY_TEXT_SIZE];
    color_t textColor = theme_color(THEME_TEXT);
    color_t color = (lines == 1U) ? textColor : theme_color(THEME_ACCENT);

    _ui_smsInboxItem(ui_state, entry, buf, sizeof(buf));
    if (selected) {
        point_t rect = { 0, pos.y - layout.menu_h + 3 };
        gfx_drawRect(rect, CONFIG_SCREEN_WIDTH, lines * layout.menu_h,
                     theme_color(THEME_HIGHLIGHT), true);
        color = theme_color(THEME_BACKGROUND);
        textColor = color;
        announceMenuItemIfNeeded(buf, NULL, false);
    }

    if (lines == 1U) {
        printMenuText(pos, TEXT_ALIGN_LEFT, color, _ui_lineWidth(), buf);
        return;
    }

    // The same row, broken after the name
    char *text = strstr(buf, ": ");
    if (text != NULL) {
        *text = '\0';
        text += 2;
    }

    char when[8];
    _ui_msgTimeShort(entry, when, sizeof(when));
    const uint16_t room = gfx_getTextWidth(layout.menu_font, when)
                        + gfx_getTextWidth(layout.menu_font, "  ");
    printMenuText(pos, TEXT_ALIGN_LEFT, color, _ui_lineWidth() - room, buf);
    printMenuText(pos, TEXT_ALIGN_RIGHT, color, _ui_lineWidth(), when);
    pos.y += layout.menu_h;
    printMenuText(pos, TEXT_ALIGN_LEFT, textColor, _ui_lineWidth(),
                  (text != NULL) ? text : "");
}

void _ui_drawSmsInbox(ui_state_t *ui_state)
{
    gfx_clearScreen();
    if (ui_state->sms_inbox_total == 0U) {
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", currentLanguage->msgInbox);
        gfx_print(layout.line3_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s",
                  currentLanguage->msgNoMessages);
        return;
    }

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s %u/%u",
                    currentLanguage->msgInbox,
                    ui_state->sms_inbox_selected + 1U,
                    ui_state->sms_inbox_total);

    // The rows loaded, as _ui_drawMenuList() draws them
    const uint8_t lines = _ui_msgInboxLines();
    point_t pos = layout.line1_pos;
    for (uint8_t i = 0; i < ui_state->sms_history_count; i++) {
        const bool selected =
            (ui_state->sms_inbox_first + i) == ui_state->sms_inbox_selected;

        _ui_drawSmsInboxRow(ui_state, &ui_state->sms_history[i], pos, lines,
                            selected);
        pos.y += lines * layout.menu_h;
    }
}

#ifdef CONFIG_SSTV_SAVE
static const ui_state_t *sstvListState;

/*
 * A saved picture as listed: its number without the leading zeros, then the
 * rest of the name without the extension, "_" shown as a space.
 */
static int _ui_getSstvPictureItem(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= sstvListState->sstv_file_count)
        return -1;

    const char *name = sstvListState->sstv_files[index].name;
    const char *rest = strchr(name, '_');
    const size_t len = strlen(rest) - strlen(".bmp");
    int n = sniprintf(buf, max_len, "%lu",
                      (unsigned long)sstvListState->sstv_files[index].number);
    for (size_t i = 0; (i < len) && ((size_t)n < (max_len - 1U)); i++)
        buf[n++] = (rest[i] == '_') ? ' ' : rest[i];
    buf[n] = '\0';

    return 0;
}

void _ui_drawSstvPictures(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", currentLanguage->sstvPictures);
    if (ui_state->sstv_file_count == 0) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", currentLanguage->sstvNoPictures);
        return;
    }

    sstvListState = ui_state;
    _ui_drawMenuList(ui_state->menu_selected, _ui_getSstvPictureItem);
}

void _ui_drawSstvSaved(ui_state_t *ui_state)
{
    struct fsFile *file;

    if (ui_state->sstv_view_drawn)
        return;

    ui_state->sstv_view_drawn = true;
    gfx_clearScreen();
    if (ui_state->menu_selected >= ui_state->sstv_file_count)
        return;

    // Off the UI stack: the file system path below is deep already
    uint16_t *pixels = malloc(SSTV_FILE_ROW_BYTES);
    if (pixels == NULL)
        return;

    const char *name = ui_state->sstv_files[ui_state->menu_selected].name;
    if (sstvFile_open(&file, name) == 0) {
        for (uint16_t y = 0; (y < SSTV_FILE_HEIGHT)
                             && (y < CONFIG_SCREEN_HEIGHT); y++) {
            if (sstvFile_readRow(file, y, pixels) < 0)
                break;
            _ui_drawSstvRow(y, pixels);
        }
        fs_close(file);
    } else {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", name);
    }

    free(pixels);
}
#endif

void _ui_drawSmsRead(ui_state_t *ui_state)
{
    if (ui_state->sms_history_selected >= ui_state->sms_history_count)
        return;

    const struct sms_history_entry *entry =
        &ui_state->sms_history[ui_state->sms_history_selected];
    const bool sent = (entry->flags & SMS_HISTORY_SENT) != 0U;
    char address[MSG_ADDRESS_SIZE];
    char when[20];

    gfx_clearScreen();
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s %u/%u",
                    _ui_msgTransportName(entry->transport),
                    ui_state->sms_inbox_selected + 1U,
                    ui_state->sms_inbox_total);

    // A received page carries no sender: the RIC it was paged on
    const char *who = (!sent && (entry->transport == SMS_TRANSPORT_POCSAG)) ?
                          currentLanguage->msgRic :
                      sent ? currentLanguage->msgTo :
                             currentLanguage->msgFrom;
    _ui_printFitted(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s: %s", who,
                    _ui_msgPeerName(ui_state, entry, address));

    // The text from below the sender line: its first line rises above line 2
    const uint16_t right = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;
    char text[SMS_HISTORY_TEXT_SIZE];
    gfx_wrapWords(layout.message_font, entry->text, text, sizeof(text),
                  right - layout.line2_pos.x);
    gfx_printBufferClipped(layout.line2_pos, layout.message_font,
                           TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), text,
                           right,
                           layout.line1_pos.y + 1,
                           CONFIG_SCREEN_HEIGHT - layout.bottom_h);

    _ui_msgTime(entry, when, sizeof(when));
    const char *delivery = _ui_msgDeliveryName(entry);
    const char *mark = _ui_smsCryptMark(entry);
    if (mark != NULL) {
        const uint8_t failed = SMS_HISTORY_UNREADABLE | SMS_HISTORY_REPLAYED;
        _ui_printFitted(layout.bottom_pos, layout.bottom_font,
                        TEXT_ALIGN_CENTER,
                        theme_color(((entry->flags & failed) != 0U) ?
                                        THEME_WARNING :
                                        THEME_ACCENT),
                        _ui_lineWidth(), "%s %s %s", mark, when, delivery);
        return;
    }
    if ((when[0] != '\0') || (delivery[0] != '\0'))
        _ui_printFitted(layout.bottom_pos, layout.bottom_font,
                        TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                        _ui_lineWidth(), "%s %s", when, delivery);
}
#endif

#ifdef CONFIG_OOK
static const struct ookPreset *ookEditPreset;
static const struct ookPresets *ookList;

// What code, argument and extra mean for each protocol, see ook_validate()
static const char *ookFieldNames[OOK_PROTOCOL_COUNT][3] = {
    [OOK_PROTOCOL_PT2262]      = {"Trits", "Trit Count", "Unused"},
    [OOK_PROTOCOL_EV1527]      = {"Address", "Key", "Unused"},
    [OOK_PROTOCOL_RCSWITCH]    = {"Code", "Bit Count", "rc Protocol"},
    [OOK_PROTOCOL_INTERTECHNO] = {"Address", "Unit", "On/Off"},
    [OOK_PROTOCOL_MANCHESTER]  = {"Code", "Bit Count", "Unused"},
};

#ifdef CONFIG_OOK_RX
static int ookRxEntry(char *buf, const uint8_t size, const size_t index)
{
    struct ookHeard heard;

    if (index == OOK_RX_ENTRY_ON)
        sniprintf(buf, size, "Receive");
    else if (index == OOK_RX_ENTRY_LEVEL)
        sniprintf(buf, size, "RX level");
    else if (ookRx_get(index - OOK_RX_ENTRY_NUM, &heard) == 0)
        ookMessage_describe(&heard.message, buf, size);
    else
        return -1;

    return 0;
}

static int ookRxValue(char *buf, const uint8_t size, const size_t index)
{
    struct ookHeard heard;

    if (index == OOK_RX_ENTRY_ON) {
        sniprintf(buf, size, "%s",
                  state.settings.ookRx ? currentLanguage->on
                                       : currentLanguage->off);
    } else if (index == OOK_RX_ENTRY_LEVEL) {
        sniprintf(buf, size, "%u", state.settings.ookRxLevel);
    } else if (ookRx_get(index - OOK_RX_ENTRY_NUM, &heard) == 0) {
        const uint32_t age = (uint32_t)getTick() - heard.tick;
        sniprintf(buf, size, "%lus x%u", (unsigned long)(age / 1000U),
                  heard.repeats);
    } else {
        return -1;
    }

    return 0;
}
#endif

// The presets of the file, New preset, then the receiver and what it heard
static int _ui_getOOKProfileEntry(char *buf, uint8_t max_len, uint8_t index)
{
#ifdef CONFIG_OOK_RX
    if (index > ookList->count)
        return ookRxEntry(buf, max_len, index - (ookList->count + 1U));
#endif
    if (index > ookList->count)
        return -1;

    sniprintf(buf, max_len, "%s",
              (index < ookList->count) ? ookList->preset[index].remote.name
                                       : "New preset");
    return 0;
}

static int _ui_getOOKProfileValue(char *buf, uint8_t max_len, uint8_t index)
{
#ifdef CONFIG_OOK_RX
    if (index > ookList->count)
        return ookRxValue(buf, max_len, index - (ookList->count + 1U));
#endif
    if (index > ookList->count)
        return -1;

    if (index == ookList->count) {
        buf[0] = '\0';
        return 0;
    }

    const struct ook_remote_profile *profile = &ookList->preset[index].remote;
    sniprintf(buf, max_len, "%s%s / %lu",
              (index == state.settings.ook_selected_profile) ? "*" : "",
              ookPresets_protocolName(profile->protocol),
              (unsigned long)profile->code);
    return 0;
}

static int _ui_getOOKEditEntry(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ook_profile_edit_num)
        return -1;

    const char *name = ook_profile_edit_items[index];
    const uint8_t protocol = ookEditPreset->remote.protocol;
    if ((index >= OOK_PROFILE_CODE) && (index <= OOK_PROFILE_EXTRA) &&
        (protocol < OOK_PROTOCOL_COUNT))
        name = ookFieldNames[protocol][index - OOK_PROFILE_CODE];

    sniprintf(buf, max_len, "%s", name);
    return 0;
}

static void _ui_ookFrequency(char *buf, const size_t size, const freq_t freq)
{
    if (freq == 0) {
        sniprintf(buf, size, "Channel");
        return;
    }

    sniprintf(buf, size, "%lu.%06lu", (unsigned long)(freq / 1000000),
              (unsigned long)(freq % 1000000));
    stripTrailingZeroes(buf);
}

static int _ui_getOOKEditValue(char *buf, uint8_t max_len, uint8_t index)
{
    const struct ook_remote_profile *profile = &ookEditPreset->remote;

    switch (index) {
        case OOK_PROFILE_NAME:
            sniprintf(buf, max_len, "%s", profile->name);
            break;
        case OOK_PROFILE_PROTOCOL:
            sniprintf(buf, max_len, "%s",
                      ookPresets_protocolName(profile->protocol));
            break;
        case OOK_PROFILE_CODE:
            if (profile->protocol == OOK_PROTOCOL_PT2262)
                ook_tritsToString(buf, max_len, profile->code,
                                  profile->argument);
            else
                sniprintf(buf, max_len, "%lu", (unsigned long)profile->code);
            break;
        case OOK_PROFILE_ARGUMENT:
            sniprintf(buf, max_len, "%u", profile->argument);
            break;
        case OOK_PROFILE_EXTRA:
            sniprintf(buf, max_len, "%u", profile->extra);
            break;
        case OOK_PROFILE_PULSE:
            sniprintf(buf, max_len, "%lu us", (unsigned long)profile->pulse_us);
            break;
        case OOK_PROFILE_REPEATS:
            sniprintf(buf, max_len, "%u", profile->repeats);
            break;
        case OOK_PROFILE_FREQ:
            _ui_ookFrequency(buf, max_len, ookEditPreset->frequency);
            break;
        case OOK_PROFILE_SAVE:
            sniprintf(buf, max_len, "Save");
            break;
        case OOK_PROFILE_DELETE:
            buf[0] = '\0';
            break;
        default:
            return -1;
    }

    return 0;
}

void _ui_drawSettingsOOK(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "OOK Remotes");
    ookList = &ui_state->ook_presets;

    if (state.ui_screen == SETTINGS_OOK_PROFILE) {
        ookEditPreset = &ui_state->edit_ook_preset;
        if (ui_state->edit_ook_name || ui_state->edit_ook_number_active) {
            const char *text = ui_state->edit_ook_name
                                   ? ui_state->new_channel_name
                                   : ui_state->new_ook_number;
            // An empty name shows the cursor, as an empty number does
            gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_TEXT), "%s",
                      (text[0] != '\0') ? text : "_");
        } else {
            _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                                  _ui_getOOKEditEntry,
                                  _ui_getOOKEditValue);
        }
    } else {
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                              _ui_getOOKProfileEntry, _ui_getOOKProfileValue);
    }
}
#endif

int _ui_getFMEntryName(char* buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_fm_num)
        return -1;

    sniprintf(buf, max_len, "%s", settings_fm_items[index]);
    return 0;
}

int _ui_getFMValueName(char* buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_fm_num)
        return -1;

    switch (index) {
        case CTCSS_Tone: {
            char tone[DCS_TONE_NAME_SIZE];
            dcs_toneName(last_state.channel.fm.txToneType,
                         last_state.channel.fm.txTone, tone);
            sniprintf(buf, max_len, "%s", tone);
            break;
        }

        case CTCSS_Enabled:
            sniprintf(buf, max_len, "%s",
                    _ui_getToneEnabledString(last_state.channel.fm.txToneEn,
                                             last_state.channel.fm.rxToneEn,
                                             false));
            break;

#ifdef CONFIG_TONE_SEARCH
        case FM_TONE_SEARCH: {
            uint16_t index;
            uint8_t type;
            uint8_t tone;
            const uint8_t searchState = rtx_toneSearchState(&index);
            char name[DCS_TONE_NAME_SIZE];

            toneSearch_probe(index, &type, &tone);
            dcs_toneName(type, tone, name);
            if (searchState == TONE_SEARCH_RUNNING)
                sniprintf(buf, max_len, "%s?", name);
            else if (searchState == TONE_SEARCH_FOUND)
                sniprintf(buf, max_len, "%s Enter", name);
            else
                sniprintf(buf, max_len, "Start");
            break;
        }

        case FM_TONE_SEARCH_KIND:
            _ui_getTuningValue(buf, max_len, TUNE_TONE_SEARCH_KIND);
            break;

        case FM_TONE_SEARCH_TX:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.toneSearchTx ? "RX and TX"
                                                       : "RX tone");
            break;
#endif

#ifdef CONFIG_TONE_TAIL
        case FM_TONE_TAIL:
            _ui_settingsListValue(buf, max_len, SETTING_TONE_TAIL);
            break;

        case FM_TONE_TAIL_TIME:
            sniprintf(buf, max_len, "%u ms",
                      (unsigned)last_state.settings.toneTailMs);
            break;

        case FM_TONE_TAIL_DCS:
            _ui_getTuningValue(buf, max_len, TUNE_TONE_TAIL_DCS);
            break;
#endif

#ifdef CONFIG_ROGER_BEEP
        case FM_ROGER_BEEP:
            _ui_getTuningValue(buf, max_len, TUNE_ROGER_BEEP);
            break;
#endif

        case FM_SQL_HYSTERESIS:
            _ui_getTuningValue(buf, max_len, TUNE_SQL_HYSTERESIS);
            break;

#ifdef CONFIG_NOISE_SQUELCH
        case FM_SQL_MODE:
            _ui_getTuningValue(buf, max_len, TUNE_SQL_MODE);
            break;

        case FM_NOISE_SQL:
            _ui_getTuningValue(buf, max_len, TUNE_NOISE_SQL);
            break;
#endif

#ifdef CONFIG_USB_SOUND
        case FM_USB_SOUND:
            _ui_getTuningValue(buf, max_len, TUNE_USB_SOUND);
            break;

        case FM_USB_TX:
            _ui_getTuningValue(buf, max_len, TUNE_USB_TX);
            break;

        case FM_USB_VOX:
            _ui_getTuningValue(buf, max_len, TUNE_USB_VOX);
            break;

        case FM_USB_SPK:
            _ui_getTuningValue(buf, max_len, TUNE_USB_SPK);
            break;

        case FM_USB_48K:
            _ui_getTuningValue(buf, max_len, TUNE_USB_48K);
            break;
#endif

#ifdef CONFIG_MIC_VOX
        case FM_VOX_LEVEL:
            _ui_getTuningValue(buf, max_len, TUNE_VOX_LEVEL);
            break;

        case FM_VOX_HANG:
            _ui_getTuningValue(buf, max_len, TUNE_VOX_HANG);
            break;
#endif

#ifdef CONFIG_FM_ADMIT
        case FM_BUSY:
            _ui_getTuningValue(buf, max_len, TUNE_FM_ADMIT);
            break;
#endif

#ifdef CONFIG_DTMF_KEYS
        case FM_DTMF_KEYS:
            _ui_getTuningValue(buf, max_len, TUNE_DTMF_KEYS);
            break;
#endif

#ifdef CONFIG_RSSI_CAL
        case FM_SQL_AUTO:
            if (_ui_sqlAutoListening())
                sniprintf(buf, max_len, "Listening");
            else
                sniprintf(buf, max_len, "%d dBm", last_state.settings.sqlDbm);
            break;

        case FM_SQL_AUTO_MARGIN:
            _ui_getTuningValue(buf, max_len, TUNE_SQL_AUTO_MARGIN);
            break;

        case FM_SQL_STEP:
            _ui_getTuningValue(buf, max_len, TUNE_SQL_STEP);
            break;
#endif

#ifdef CONFIG_FM_MIC_GAIN
        case FM_MIC_GAIN:
            _ui_getTuningValue(buf, max_len, TUNE_FM_MIC_GAIN);
            break;
#endif
    }

    return 0;
}

int _ui_getAccessibilityEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_accessibility_num) return -1;
    sniprintf(buf, max_len, "%s", settings_accessibility_items[index]);
    return 0;
}

/*
 * Name of an action of enum keyAction, as settings_help.c lists them.
 */
static const char *keyActionName(const uint8_t action)
{
    static const char *const names[KEY_ACTIONS] = {
        [KEY_ACTION_DEFAULT] = "Default",
        [KEY_ACTION_NONE] = "None",
        [KEY_ACTION_SCAN] = "Scan",
        [KEY_ACTION_AB] = "A/B",
        [KEY_ACTION_DUAL] = "Dual watch",
        [KEY_ACTION_SCOPE] = "Scope",
        [KEY_ACTION_RECORDER] = "Recorder",
        [KEY_ACTION_POWER] = "TX power",
        [KEY_ACTION_MODE] = "Mode",
        [KEY_ACTION_BANDWIDTH] = "Bandwidth",
        [KEY_ACTION_LOCK] = "Key lock",
        [KEY_ACTION_MACRO] = "Macro menu",
        [KEY_ACTION_VOICE] = "Voice",
        [KEY_ACTION_DMR_ALERT] = "Call alert",
        [KEY_ACTION_DMR_CHECK] = "Radio check",
        [KEY_ACTION_DMR_EMERGENCY] = "Emergency",
        [KEY_ACTION_SUMMARY] = "Summary",
        [KEY_ACTION_SQL_UP] = "Sql up",
        [KEY_ACTION_SQL_DOWN] = "Sql down",
        [KEY_ACTION_STEP] = "Next step",
        [KEY_ACTION_APRS_SOS] = "APRS emergency",
        [KEY_ACTION_DMR_MONITOR] = "DMR listen all",
    };

    return names[action % KEY_ACTIONS];
}

int _ui_getAccessibilityValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_accessibility_num) return -1;
    uint8_t value = 0;
    switch(index)
    {
        case A_LEVEL:
        {
            value = last_state.settings.vpLevel;
            switch (value)
            {
                case vpNone:
                    sniprintf(buf, max_len, "%s", currentLanguage->off);
                    break;
                case vpBeep:
                    sniprintf(buf, max_len, "%s", currentLanguage->beep);
                    break;
                default:
                                    sniprintf(buf, max_len, "%d", (value-vpBeep));
                    break;
            }
            break;
        }
        case A_PHONETIC:
            sniprintf(buf, max_len, "%s", last_state.settings.vpPhoneticSpell ? currentLanguage->on : currentLanguage->off);
            break;
        case A_MACRO_LATCH:
            sniprintf(buf, max_len, "%s", last_state.settings.macroMenuLatch ? currentLanguage->on : currentLanguage->off);
            break;
        case A_LONG_PRESS:
            _ui_getTuningValue(buf, max_len, TUNE_LONG_PRESS);
            break;
        case A_KEY_F1:
            sniprintf(buf, max_len, "%s",
                      keyActionName(settings_keyAction(&last_state.settings, false)));
            break;
        case A_KEY_F1_LONG:
            sniprintf(buf, max_len, "%s",
                      keyActionName(settings_keyAction(&last_state.settings, true)));
            break;
#ifdef CONFIG_BATTERY_WARN
        case A_BATTERY_WARN:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.batteryWarn ? currentLanguage->on
                                                      : currentLanguage->off);
            break;
#endif
#ifdef CONFIG_CHANNEL_TOOLS
        case A_CHANNEL_DIGITS:
            return _ui_settingsListValue(buf, max_len, SETTING_CHANNEL_DIGITS);
#endif
#ifdef CONFIG_VOLUME_GAIN
        case A_VOLUME_FINE:
        case A_VOLUME_RANGE:
        case A_VOLUME_LOW:
            return _ui_settingsListValue(buf, max_len,
                                         (index - A_VOLUME_FINE)
                                             + SETTING_VOLUME_FINE);
#endif
        case A_VOLUME_LOCK:
            if (last_state.settings.volumeLock == 0)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                sniprintf(buf, max_len, "%u%%",
                          (unsigned)((last_state.settings.volumeLock * 100U
                                      + 127U) / 255U));
            break;
    }
    return 0;
}

int _ui_getBackupRestoreEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= backup_restore_num) return -1;
    sniprintf(buf, max_len, "%s", backup_restore_items[index]);
    return 0;
}

int _ui_getInfoEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= info_num) return -1;
    sniprintf(buf, max_len, "%s", info_items[index]);
    return 0;
}

int _ui_getInfoValueName(char *buf, uint8_t max_len, uint8_t index)
{
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(index >= info_num) return -1;
    switch(index)
    {
        case 0: // Git Version
            sniprintf(buf, max_len, "%s", GIT_VERSION);
            break;
        case 1: // Build date
            sniprintf(buf, max_len, "%s", __DATE__);
            break;
        case 2: // Battery voltage
        {
            // Compute integer part and mantissa of voltage value, adding 50mV
            // to mantissa for rounding to nearest integer
            uint16_t volt  = (last_state.v_bat + 50) / 1000;
            uint16_t mvolt = ((last_state.v_bat - volt * 1000) + 50) / 100;
            sniprintf(buf, max_len, "%d.%dV", volt, mvolt);
        }
            break;
        case 3: // Battery charge
            sniprintf(buf, max_len, "%d%%", last_state.charge);
            break;
        case 4: // RSSI
            sniprintf(buf, max_len, "%"PRIi32"dBm", last_state.rssi);
            break;
        case 5: // Heap usage
            sniprintf(buf, max_len, "%dB", getHeapSize() - getCurrentFreeHeap());
            break;
        case 6: // Band
            sniprintf(buf, max_len, "%s %s", hwinfo->vhf_band ? currentLanguage->VHF : "", hwinfo->uhf_band ? currentLanguage->UHF : "");
            break;
        case 7: // VHF
            sniprintf(buf, max_len, "%d - %d", hwinfo->vhf_minFreq, hwinfo->vhf_maxFreq);
            break;
        case 8: // UHF
            sniprintf(buf, max_len, "%d - %d", hwinfo->uhf_minFreq, hwinfo->uhf_maxFreq);
            break;
        case 9: // LCD Type
            sniprintf(buf, max_len, "%d", hwinfo->hw_version);
            break;
        #ifdef PLATFORM_TTWRPLUS
        case 10: // Radio model
            strncpy(buf, sa8x8_getModel(), max_len);
            break;
        case 11: // Radio firmware version
        {
            // Get FW version string, skip the first nine chars ("sa8x8-fw/")
            uint8_t major, minor, patch, release;
            const char *fwVer = sa8x8_getFwVersion();

            sscanf(fwVer, "sa8x8-fw/v%hhu.%hhu.%hhu.r%hhu", &major, &minor, &patch, &release);
            sniprintf(buf, max_len,"v%hhu.%hhu.%hhu.r%hhu", major, minor, patch, release);
        }
            break;
        #endif
    }
    return 0;
}

#ifdef CONFIG_CPS_EDIT
/*
 * A list row of a codeplug record: an empty slot before the last used one
 * is shown as a dash, so the records after it stay in the list.
 */
static int emptySlot(const int result, char *buf, const uint8_t max_len,
                     const uint16_t pos, const uint16_t end)
{
    if (pos >= end)
        return -1;
    if ((result < 0) || (buf[0] == '\0'))
        sniprintf(buf, max_len, "-");

    return 0;
}
#endif

int _ui_getBankName(char *buf, uint8_t max_len, uint8_t index)
{
    int result = 0;
    // First bank "All channels" is not read from flash
    if(index == 0)
    {
        strncpy(buf, currentLanguage->allChannels, max_len);
    }
    else
    {
        bankHdr_t bank;
        result = cps_readBankHeader(&bank, index - 1);
        if(result != -1)
            sniprintf(buf, max_len, "%s", bank.name);
#ifdef CONFIG_CPS_EDIT
        result = emptySlot(result, buf, max_len, index - 1,
                           _ui_cpsListEnd(CPS_KIND_ZONE));
#endif
    }
    return result;
}

int _ui_getChannelName(char *buf, uint8_t max_len, uint8_t index)
{
    channel_t channel;
    int result = cps_readChannel(&channel, index);
#ifdef CONFIG_SCAN
    if(result != -1)
        sniprintf(buf, max_len, "%s%s", ui_scanChannelMark(index),
                  channel.name);
#else
    if(result != -1)
        sniprintf(buf, max_len, "%s", channel.name);
#endif
#ifdef CONFIG_CPS_EDIT
    result = emptySlot(result, buf, max_len, index,
                       _ui_cpsListEnd(CPS_KIND_CHANNEL));
#endif
    return result;
}

int _ui_getContactName(char *buf, uint8_t max_len, uint8_t index)
{
    contact_t contact;
    int result = cps_readContact(&contact, index);
    if(result != -1)
        sniprintf(buf, max_len, "%s", contact.name);
#ifdef CONFIG_CPS_EDIT
    result = emptySlot(result, buf, max_len, index,
                       _ui_cpsListEnd(CPS_KIND_CONTACT));
#endif
    return result;
}

void _ui_drawMenuTop(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Menu" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->menu);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getMenuTopEntryName);
}

void _ui_drawMenuBank(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Bank" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->banks);
    // Print bank entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getBankName);
}

/*
 * What an empty list shows in place of its rows: that it is empty, and how
 * to add to it where the radio can.
 */
static void drawEmptyList(const char *what)
{
    char text[2 * MAX_ENTRY_LEN + 4];
    char wrapped[sizeof(text)];
    const uint16_t right = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;

#ifdef CONFIG_CPS_EDIT
    sniprintf(text, sizeof(text), "%s\n%s", what,
              currentLanguage->listPressOneToAdd);
#else
    sniprintf(text, sizeof(text), "%s", what);
#endif
    gfx_wrapWords(layout.menu_font, text, wrapped, sizeof(wrapped),
                  right - layout.horizontal_pad);
    gfx_printBufferClipped(layout.line2_pos, layout.menu_font,
                           TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), wrapped,
                           right, 0, CONFIG_SCREEN_HEIGHT - 1);
}

void _ui_drawMenuChannel(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Channel" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->channels);
    // Print channel entries
    char first[MAX_ENTRY_LEN];
    if (_ui_getChannelName(first, sizeof(first), 0) == -1)
        drawEmptyList(currentLanguage->listNoChannels);
    else
        _ui_drawMenuList(ui_state->menu_selected, _ui_getChannelName);
}

void _ui_drawMenuContacts(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Contacts" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->contacts);
    // Print contact entries
    char first[MAX_ENTRY_LEN];
    if (_ui_getContactName(first, sizeof(first), 0) == -1)
        drawEmptyList(currentLanguage->listNoContacts);
    else
        _ui_drawMenuList(ui_state->menu_selected, _ui_getContactName);
}

#ifdef CONFIG_GPS
#define TRIP_KM_FROM_M 10000 ///< Trip distances from 10 km shown in km.
#define WAYPOINT_COURSE_KMH 3 ///< Slower, the course is not known.
#define WAYPOINT_LINE_CHARS 20 ///< Characters of the bottom line.

/*
 * Latitude on the first line and longitude on the second, as decimal
 * degrees or degrees, minutes and seconds.
 */
static void _ui_drawGPSAngles(const uint8_t format, const int32_t lat,
                              const int32_t lon)
{
    const point_t pos[2] = { layout.line1_pos, layout.line2_pos };
    const int32_t value[2] = { lat, lon };
    const char *const hemisphere[2][2] = {
        { "N     ", "S     " },
        { "E     ", "W     " },
    };

    for (size_t i = 0; i < ARRAY_SIZE(pos); i++) {
        const bool negative = value[i] < 0;

        gfx_print(pos[i], layout.top_font, TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
                  hemisphere[i][negative]);

        if (format == GPS_FORMAT_DMS) {
            struct dmsCoord dms;

            gps_toDms(value[i], &dms);
            gfx_print(pos[i], layout.top_font, TEXT_ALIGN_RIGHT, theme_color(THEME_TEXT),
                      "%u %02u'%02u.%u\"", dms.degrees, dms.minutes,
                      dms.tenths / 10, dms.tenths % 10);
        } else {
            const uint32_t size = negative ? -(uint32_t)value[i] :
                                             (uint32_t)value[i];

            gfx_print(pos[i], layout.top_font, TEXT_ALIGN_RIGHT, theme_color(THEME_TEXT),
                      "%lu.%06lu", (unsigned long)(size / 1000000),
                      (unsigned long)(size % 1000000));
        }
    }
}

/*
 * Position of the GPS screen in the format of the settings. UTM and MGRS
 * end at 84N and 80S; the polar caps (UPS) are shown in degrees.
 */
static void _ui_drawGPSPosition(const uint8_t format, const int32_t lat,
                                const int32_t lon)
{
    struct utmCoord utm;
    char square[3];

    if ((format == GPS_FORMAT_DD) || (format == GPS_FORMAT_DMS) ||
        (gps_toUtm(lat, lon, &utm) != 0)) {
        _ui_drawGPSAngles(format, lat, lon);
        return;
    }

    if (format == GPS_FORMAT_UTM) {
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  theme_color(THEME_TEXT), "%u%c %06luE", utm.zone, utm.band,
                  (unsigned long)utm.easting);
        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  theme_color(THEME_TEXT), "%07luN", (unsigned long)utm.northing);
        return;
    }

    gps_mgrsSquare(&utm, square);
    gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
              theme_color(THEME_TEXT), "%u%c %s", utm.zone, utm.band, square);
    gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_RIGHT,
              theme_color(THEME_TEXT), "%05lu %05lu",
              (unsigned long)(utm.easting % 100000),
              (unsigned long)(utm.northing % 100000));
}

#ifdef CONFIG_WAYPOINTS
/*
 * Line of the waypoint led to: name, as much as fits, distance and bearing
 * or, on the move, how far to turn left or right.
 */
static void _ui_drawGPSWaypoint(const ui_state_t *ui_state)
{
    const gps_t *gps = &last_state.gps_data;
    const uint16_t deg = gps_bearing(gps->latitude, gps->longitude,
                                     ui_state->tripLat, ui_state->tripLon);
    char distance[12];
    char way[6];

    _ui_waypointsDistance(distance, sizeof(distance),
                          gps_distance(gps->latitude, gps->longitude,
                                       ui_state->tripLat, ui_state->tripLon));
    if (gps->speed >= WAYPOINT_COURSE_KMH) {
        const int right = (deg + 720 - gps->tmg_true) % 360;
        sniprintf(way, sizeof(way), "%c%d", (right <= 180) ? 'R' : 'L',
                  (right <= 180) ? right : (360 - right));
    } else {
        sniprintf(way, sizeof(way), "%03u", deg);
    }

    const int name = WAYPOINT_LINE_CHARS - strlen(distance) - strlen(way) - 2;
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%.*s %s %s", name,
              ui_state->tripName, distance, way);
}
#endif

/*
 * Trip line: distance and bearing between the trip start and the position.
 */
static void _ui_drawGPSTrip(const ui_state_t *ui_state)
{
    const int32_t lat = last_state.gps_data.latitude;
    const int32_t lon = last_state.gps_data.longitude;
    const uint32_t m = gps_distance(ui_state->tripLat, ui_state->tripLon,
                                    lat, lon);
    uint16_t deg;

    if (last_state.settings.gpsTripTo)
        deg = gps_bearing(lat, lon, ui_state->tripLat, ui_state->tripLon);
    else
        deg = gps_bearing(ui_state->tripLat, ui_state->tripLon, lat, lon);

    if (m < TRIP_KM_FROM_M)
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "T %lum  %03u", (unsigned long)m, deg);
    else
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "T %lu.%lukm  %03u",
                  (unsigned long)(m / 1000),
                  (unsigned long)((m % 1000) / 100), deg);
}

void _ui_drawMenuGPS(ui_state_t *ui_state)
{
    char *fix_buf, *type_buf;
    gfx_clearScreen();
    // Print "GPS" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->gps);
    point_t fix_pos = {layout.line2_pos.x, CONFIG_SCREEN_HEIGHT * 2 / 5};
#ifdef CONFIG_FIELD_TOOLS
    _ui_fieldDrawFixed();
#endif
    // Print GPS status, if no fix, hide details
    if(!last_state.gpsDetected)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), currentLanguage->noGps);
    else if(!last_state.settings.gps_enabled)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), currentLanguage->gpsOff);
    else if (last_state.gps_data.fix_quality == FIX_QUALITY_NO_FIX)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), currentLanguage->noFix);
    else if (last_state.gps_data.fix_quality == FIX_QUALITY_ESTIMATED)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), currentLanguage->fixLost);
    else
    {
        switch(last_state.gps_data.fix_quality)
        {
            case FIX_QUALITY_GPS:
                fix_buf = "GPS";
                break;
            case FIX_QUALITY_DGPS:
                fix_buf = "DGPS";
                break;
            case FIX_QUALITY_PPS:
                fix_buf = "PPS";
                break;
            case FIX_QUALITY_RTK:
            case FIX_QUALITY_RTK_FLOAT:
                fix_buf = "RTK";
                break;
            default:
                fix_buf = (char*)currentLanguage->error;
                break;
        }

        switch(last_state.gps_data.fix_type)
        {
            case FIX_TYPE_NOT_AVAIL:
                type_buf = "";
                break;
            case FIX_TYPE_2D:
                type_buf = "2D";
                break;
            case FIX_TYPE_3D:
                type_buf = "3D";
                break;
            default:
                type_buf = (char*)currentLanguage->error;
                break;
        }
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), fix_buf);
        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  theme_color(THEME_TEXT), type_buf);
        _ui_drawGPSPosition(last_state.settings.gpsFormat,
                            last_state.gps_data.latitude,
                            last_state.gps_data.longitude);

#ifdef CONFIG_WAYPOINTS
        if (ui_state->tripNote[0] != '\0')
            gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_ACCENT), "%s", ui_state->tripNote);
        else if (ui_state->tripSet && (ui_state->tripName[0] != '\0'))
            _ui_drawGPSWaypoint(ui_state);
        else
#endif
        if (ui_state->tripSet)
            _ui_drawGPSTrip(ui_state);
        else
            gfx_print(layout.bottom_pos, layout.bottom_font,
                      TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), "S %dkm/h  A %dm",
                      last_state.gps_data.speed,
                      last_state.gps_data.altitude);
    }
    // Draw compass
    point_t compass_pos = {layout.horizontal_pad * 2, CONFIG_SCREEN_HEIGHT / 2};
    gfx_drawGPScompass(compass_pos,
                       CONFIG_SCREEN_WIDTH / 9 + 2,
                       last_state.gps_data.tmg_true,
                       last_state.gps_data.fix_quality != 0 &&
                       last_state.gps_data.fix_quality != 6);
    // Draw satellites bar graph
    point_t bar_pos = {layout.line3_large_pos.x + CONFIG_SCREEN_WIDTH * 1 / 3, CONFIG_SCREEN_HEIGHT / 2};
    gfx_drawGPSgraph(bar_pos,
                     (CONFIG_SCREEN_WIDTH * 2 / 3) - layout.horizontal_pad,
                     CONFIG_SCREEN_HEIGHT / 3,
                     last_state.gps_data.satellites,
                     last_state.gps_data.active_sats);
}
#endif

/*
 * Settings: Save Settings is grey, with "Done", while everything is stored.
 */
static bool settingsGrey(uint8_t index)
{
    return (index == S_SAVE) && _ui_settingsSaved();
}

static int settingsValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index == S_SAVE)
        sniprintf(buf, max_len, "%s", _ui_settingsSaved() ? "Done" : "Save");
    return 0;
}

void _ui_drawMenuSettings(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->settings);
    // Print menu entries
    drawMenuList(ui_state->menu_selected, _ui_getSettingsEntryName,
                 settingsValue, settingsGrey);
}

void _ui_drawMenuBackupRestore(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Backup & Restore" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->backupAndRestore);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getBackupRestoreEntryName);
}

void _ui_drawMenuBackup(ui_state_t* ui_state)
{
    (void) ui_state;

    gfx_clearScreen();
    // Print "Flash Backup" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->flashBackup);
    // Print backup message
    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->connectToRTXTool);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->toBackupFlashAnd);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->pressPTTToStart);

   if (!platform_getPttStatus())
        return;

    state.devStatus     = DATATRANSFER;
    state.backup_eflash = true;
}

void _ui_drawMenuRestore(ui_state_t* ui_state)
{
    (void) ui_state;

    gfx_clearScreen();
    // Print "Flash Restore" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->flashRestore);
    // Print backup message
    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->connectToRTXTool);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->toRestoreFlashAnd);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->pressPTTToStart);

    if (!platform_getPttStatus())
        return;

    state.devStatus      = DATATRANSFER;
    state.restore_eflash = true;
}

void _ui_drawMenuInfo(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Info" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->info);
    // Print menu entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getInfoEntryName,
                           _ui_getInfoValueName);
}

void _ui_drawMenuAbout(ui_state_t* ui_state)
{
    gfx_clearScreen();

    point_t logo_pos;
    if(CONFIG_SCREEN_HEIGHT >= 100)
    {
        logo_pos.x = 0;
        logo_pos.y = CONFIG_SCREEN_HEIGHT / 5;
        gfx_print(logo_pos, FONT_SIZE_12PT, TEXT_ALIGN_CENTER, theme_color(THEME_ACCENT),
                  "O P N\nR T X");
    }
    else
    {
        logo_pos.x = layout.horizontal_pad;
        logo_pos.y = layout.line3_large_h;
        gfx_print(logo_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_ACCENT), currentLanguage->openRTX);
    }

    point_t pos = {CONFIG_SCREEN_WIDTH / 7, CONFIG_SCREEN_HEIGHT - (layout.menu_h * 3) - 5};
    uint8_t entries_in_screen = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;
    uint8_t max_scroll = author_num - entries_in_screen;

    if(ui_state->menu_selected >= max_scroll)
        ui_state->menu_selected = max_scroll;

    for(uint8_t item = 0; item < entries_in_screen; item++)
    {
        uint8_t elem = ui_state->menu_selected + item;
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), authors[elem]);
        pos.y += layout.menu_h;
    }
}

void _ui_drawSettingsDisplay(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Display" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->display);
    // Print display settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getDisplayEntryName,
                           _ui_getDisplayValueName);
}

#ifdef CONFIG_GPS
void _ui_drawSettingsGPS(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "GPS Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->gpsSettings);
    // Print display settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getSettingsGPSEntryName,
                          _ui_getSettingsGPSValueName);
}
#endif

#ifdef CONFIG_RTC
void _ui_drawSettingsTimeDate()
{
    gfx_clearScreen();
    datetime_t local_time = utcToLocalTime(last_state.time,
                                           last_state.settings.utc_timezone);
    // Print "Time&Date" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->timeAndDate);
    // Print current time and date
    gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%02d/%02d/%02d",
              local_time.date, local_time.month, local_time.year);
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%02d:%02d:%02d",
              local_time.hour, local_time.minute, local_time.second);
}

void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state)
{
    (void) last_state;

    gfx_clearScreen();
    // Print "Time&Date" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->timeAndDate);
    if(ui_state->input_position <= 0)
    {
        strcpy(ui_state->new_date_buf, "__/__/__");
        strcpy(ui_state->new_time_buf, "__:__:00");
    }
    else
    {
        char input_char = ui_state->input_number + '0';
        // Insert date digit
        if(ui_state->input_position <= 6)
        {
            uint8_t pos = ui_state->input_position -1;
            // Skip "/"
            if(ui_state->input_position > 2) pos += 1;
            if(ui_state->input_position > 4) pos += 1;
            ui_state->new_date_buf[pos] = input_char;
        }
        // Insert time digit
        else
        {
            uint8_t pos = ui_state->input_position -7;
            // Skip ":"
            if(ui_state->input_position > 8) pos += 1;
            ui_state->new_time_buf[pos] = input_char;
        }
    }
    gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), ui_state->new_date_buf);
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), ui_state->new_time_buf);
}
#endif

#ifdef CONFIG_M17
void _ui_drawSettingsM17(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "M17 Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->m17settings);
    if((ui_state->edit_mode) && (ui_state->menu_selected == M17_CALLSIGN))
    {
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                    layout.horizontal_pad, layout.menu_font,
                    TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), currentLanguage->callsign);
        gfx_drawRect(rect_origin, rect_width, rect_height, theme_color(THEME_TEXT), false);
        // Print M17 callsign being typed
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), ui_state->new_callsign);
    }
    else
    if((ui_state->edit_meta_text) && (ui_state->menu_selected == M17_METATEXT))
    {
        const uint8_t BOX_PAD = 2;
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
            (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                    layout.horizontal_pad, layout.menu_font,
                    TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), currentLanguage->metaText);
        gfx_drawRect(rect_origin, rect_width, rect_height, theme_color(THEME_TEXT), false);

        // Print the M17 meta text being typed inside the box, shifted up so
        // that the character being edited stays visible once the text grows
        // past the bottom of the box. Left alignment is required: the scroll
        // offset is computed from the same wrap decisions gfx_measureText()
        // makes, and those only match the rendered layout for left-aligned
        // text.
        uint8_t font_h    = gfx_getFontHeight(layout.message_font);
        int16_t text_x    = rect_origin.x + BOX_PAD;
        uint16_t max_x    = rect_origin.x + rect_width - BOX_PAD;
        int16_t clip_top  = rect_origin.y + 1;
        int16_t clip_bot  = rect_origin.y + rect_height - 1;
        int16_t scroll    = gfx_scrollOffsetForCursor(layout.message_font,
                                ui_state->new_meta_text,
                                ui_state->input_position, text_x, max_x,
                                clip_bot - clip_top);
        point_t text_start = {text_x, clip_top + font_h - scroll};

        gfx_printBufferClipped(text_start, layout.message_font, TEXT_ALIGN_LEFT,
                               theme_color(THEME_TEXT), ui_state->new_meta_text, max_x,
                               clip_top, clip_bot);
    }
    else
    {
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getM17EntryName,
                              _ui_getM17ValueName);
    }
}
#endif

#ifdef CONFIG_DMR
static const char *dmrTgFilterNames[] = { "None", "TG+RXG", "TG only" };

static int _ui_getDMREntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_dmr_num)
        return -1;

    sniprintf(buf, max_len, "%s", settings_dmr_items[index]);
    return 0;
}

static int _ui_getDMRValueName(char *buf, uint8_t max_len, uint8_t index)
{
    switch(index)
    {
        case DMR_ID:
            if(last_state.settings.dmr_id == 0)
                sniprintf(buf, max_len, "-");
            else
                sniprintf(buf, max_len, "%lu",
                          (unsigned long) last_state.settings.dmr_id);
            break;

        case DMR_TG_FILTER:
            sniprintf(buf, max_len, "%s",
                      dmrTgFilterNames[last_state.settings.dmr_tgFilter % 3]);
            break;

        case DMR_CC_FILTER:
            sniprintf(buf, max_len, "%s", last_state.settings.dmr_ccAny ?
                                          currentLanguage->on :
                                          currentLanguage->off);
            break;

        case DMR_MIC:
            _ui_getTuningValue(buf, max_len, TUNE_DMR_MIC_GAIN);
            break;

#ifdef CONFIG_TX_FREQ_SHIFT
        case DMR_TX_SHIFT:
            _ui_getTuningValue(buf, max_len, TUNE_DMR_TX_SHIFT);
            break;
#endif

        default:
            return -1;
    }

    return 0;
}

void _ui_drawSettingsDMR(ui_state_t* ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "DMR Settings");

    if((ui_state->edit_mode) && (ui_state->menu_selected == DMR_ID))
    {
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), "DMR ID");
        gfx_drawRect(rect_origin, rect_width, rect_height, theme_color(THEME_TEXT), false);
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), ui_state->new_callsign);
        return;
    }

    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getDMREntryName, _ui_getDMRValueName);
}
#endif

void _ui_drawSettingsFM(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "FM Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
              currentLanguage->fm);
    // Print FM settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getFMEntryName,
                          _ui_getFMValueName);
}

void _ui_drawSettingsAccessibility(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Accessibility" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->accessibility);
    // Print accessibility settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getAccessibilityEntryName,
                           _ui_getAccessibilityValueName);
}

void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state)
{
    (void) ui_state;

    static int drawcnt = 0;
    static long long lastDraw = 0;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->resetToDefaults);

    // Make text flash yellow once every 1s
    color_t textcolor = drawcnt % 2 == 0 ? theme_color(THEME_TEXT) : theme_color(THEME_ACCENT);
    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, textcolor, currentLanguage->toReset);
    gfx_printLine(2, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, textcolor, currentLanguage->pressEnterTwice);

    if((getTick() - lastDraw) > 1000)
    {
        drawcnt++;
        lastDraw = getTick();
    }

    drawcnt++;
}

#ifdef CONFIG_BOOTLOADER_ENTRY
void _ui_drawSettingsBootloader(const ui_state_t *ui_state)
{
    const char *prompt = ui_state->edit_mode ? currentLanguage->pressEnterAgain
                                             : currentLanguage->pressEnterTwice;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->bootloader);
    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), currentLanguage->bootloaderNote);
    gfx_printLine(2, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_ACCENT), prompt);
}
#endif

#ifdef CONFIG_USB_MTP
/*
 * What the radio does with the files, NULL when nothing.
 */
static const char *usbSyncText(void)
{
    switch (usbSync_phase()) {
        case USB_SYNC_WAITING:
            return currentLanguage->usbSyncWaiting;
        case USB_SYNC_EXPORT:
            return currentLanguage->usbSyncWriting;
        case USB_SYNC_APPLY:
            return currentLanguage->usbSyncReading;
        default:
            return NULL;
    }
}

void _ui_drawUsbSyncNotice(void)
{
    const char *text = usbSyncText();

    if ((text != NULL) && (state.ui_screen != SETTINGS_USB_FILES))
        _ui_drawNoticeBox(text);
}

void _ui_drawSettingsUsbFiles(void)
{
    const char *text = usbSyncText();

    if (text == NULL)
        text = usbFiles_active() ? currentLanguage->usbFilesConnect
                                 : currentLanguage->usbFilesNoFs;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), currentLanguage->usbFiles);
    gfx_printLine(1, 2, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), text);
}
#endif

#ifdef CONFIG_USB_NET
uint16_t _ui_usbNetSetting(const uint8_t item)
{
    static const uint16_t ids[USB_NET_ITEM_COUNT] = {
        [USB_NET_ITEM_ADDRESS] = SETTING_COUNT,
        [USB_NET_ITEM_TX] = SETTING_USB_NET_TX,
#ifdef CONFIG_NET_SERVICES
        [USB_NET_ITEM_ADDRESSES] = SETTING_NET_ADDRESS,
        [USB_NET_ITEM_OWN_IP] = SETTING_NET_IP,
        [USB_NET_ITEM_SERVICES] = SETTING_NET_SERVICES,
        [USB_NET_ITEM_CHANGE] = SETTING_NET_CHANGE,
        [USB_NET_ITEM_PASSWORD] = SETTING_NET_PASSWORD,
        [USB_NET_ITEM_READ_PASSWORD] = SETTING_NET_READ_PASSWORD,
        [USB_NET_ITEM_PAGES] = SETTING_COUNT,
        [USB_NET_ITEM_AIR] = SETTING_COUNT,
        [USB_NET_ITEM_DNS] = SETTING_NET_DNS,
        [USB_NET_ITEM_SHELL] = SETTING_NET_SHELL,
        [USB_NET_ITEM_CHAT] = SETTING_NET_CHAT,
        [USB_NET_ITEM_WRITE] = SETTING_NET_WRITE,
        [USB_NET_ITEM_EDIT] = SETTING_NET_EDIT,
        [USB_NET_ITEM_LIST] = SETTING_COUNT,
#endif
    };

    return (item < USB_NET_ITEM_COUNT) ? ids[item] : SETTING_COUNT;
}

#ifdef CONFIG_NET_SERVICES
bool _ui_usbNetIsPassword(const uint8_t item)
{
    return (item == USB_NET_ITEM_PASSWORD)
        || (item == USB_NET_ITEM_READ_PASSWORD);
}
#endif

static int usbNetName(char *buf, uint8_t max_len, uint8_t index)
{
    static const char *const names[USB_NET_ITEM_COUNT] = {
        [USB_NET_ITEM_ADDRESS] = "PC",
        [USB_NET_ITEM_TX] = "USB net TX",
#ifdef CONFIG_NET_SERVICES
        [USB_NET_ITEM_ADDRESSES] = "Addresses",
        [USB_NET_ITEM_OWN_IP] = "Own IP",
        [USB_NET_ITEM_SERVICES] = "Services",
        [USB_NET_ITEM_CHANGE] = "Page may change",
        [USB_NET_ITEM_PASSWORD] = "Password",
        [USB_NET_ITEM_READ_PASSWORD] = "Read password",
        [USB_NET_ITEM_PAGES] = "Web pages",
        [USB_NET_ITEM_AIR] = "By radio",
        [USB_NET_ITEM_DNS] = "Name search",
        [USB_NET_ITEM_SHELL] = "Command line",
        [USB_NET_ITEM_CHAT] = "Group messages",
        [USB_NET_ITEM_WRITE] = "Writing",
        [USB_NET_ITEM_EDIT] = "Edit files",
        [USB_NET_ITEM_LIST] = "All addresses",
#endif
    };

    if (index >= USB_NET_ITEM_COUNT)
        return -1;

    sniprintf(buf, max_len, "%s", names[index]);
    return 0;
}

static void usbNetAddress(char *buf, const uint8_t max_len)
{
    const uint32_t ip = netAddress_pc();

    if (usbNet_active() == false)
        sniprintf(buf, max_len, "Not started");
    else if (last_state.settings.dmr_id == 0)
        sniprintf(buf, max_len, "No DMR ID");
    else
        sniprintf(buf, max_len, "%u.%u.%u.%u", (unsigned int)(ip >> 24),
                  (unsigned int)((ip >> 16) & 0xFF),
                  (unsigned int)((ip >> 8) & 0xFF), (unsigned int)(ip & 0xFF));
}

#ifdef CONFIG_NET_SERVICES
/*
 * What is typed; else only whether there is a password.
 */
static void usbNetPassword(char *buf, const uint8_t max_len, const uint8_t item)
{
    const uint8_t *password = settings_getData(&last_state.settings,
                                               _ui_usbNetSetting(item));

    if (radioUi->edit_mode && (radioUi->menu_selected == item))
        sniprintf(buf, max_len, "%s", radioUi->new_sms_text);
    else
        sniprintf(buf, max_len, "%s",
                  (password[0] != '\0') ? "******" : "Off");
}

/*
 * An address: what is typed, else the setting.
 */
static void usbNetTyped(char *buf, const uint8_t max_len, const uint8_t item,
                        const char *value)
{
    const bool typing = radioUi->edit_mode && (radioUi->menu_selected == item);

    sniprintf(buf, max_len, "%s", typing ? radioUi->new_sms_text : value);
}
#endif

static int usbNetValue(char *buf, uint8_t max_len, uint8_t index)
{
    switch (index) {
        case USB_NET_ITEM_ADDRESS:
            usbNetAddress(buf, max_len);
            return 0;
#ifdef CONFIG_NET_SERVICES
        case USB_NET_ITEM_PASSWORD:
        case USB_NET_ITEM_READ_PASSWORD:
            usbNetPassword(buf, max_len, index);
            return 0;
        case USB_NET_ITEM_OWN_IP:
            usbNetTyped(buf, max_len, index, last_state.settings.netIp);
            return 0;
        case USB_NET_ITEM_DNS:
            usbNetTyped(buf, max_len, index, last_state.settings.netDns);
            return 0;
        case USB_NET_ITEM_PAGES:
        case USB_NET_ITEM_AIR:
        case USB_NET_ITEM_LIST:
            buf[0] = '\0';
            return 0;
#endif
        default:
            return _ui_settingsListValue(buf, max_len,
                                         _ui_usbNetSetting(index));
    }
}

void _ui_drawUsbNet(ui_state_t *ui_state)
{
    const char *title = currentLanguage->usbNet;

    radioUi = ui_state;
#ifdef CONFIG_NET_SERVICES
    if (ui_state->edit_mode)
        title = _ui_usbNetIsPassword(ui_state->menu_selected) ?
                    "6 to 20 letters" :
                    "* is .   # is /";
#endif

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", title);
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, usbNetName,
                          usbNetValue);
}

#ifdef CONFIG_NET_SERVICES
/*
 * The name of a setting: the end of its menu path.
 */
static int netSettingName(char *buf, const uint8_t max_len, const uint16_t id)
{
    settings_helpLabel(id, buf, max_len);
    return 0;
}

static int netPageName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= NET_PAGE_NUM)
        return -1;

    return netSettingName(buf, max_len, SETTING_NET_PAGE(index));
}

uint16_t _ui_netAirSetting(const uint8_t item)
{
    static const uint16_t ids[NET_AIR_ITEMS] = {
        SETTING_NET_AIR,
        SETTING_NET_AIR_USB,
        SETTING_NET_AIR_ID,
        SETTING_NET_AIR_CHANGE,
        SETTING_NET_AIR_WRITE,
        SETTING_NET_AIR_HOSTLINK,
        SETTING_NET_AIR_ERRORS,
        SETTING_NET_AIR_KNOWN,
        SETTING_NET_AIR_TIME,
        SETTING_NET_AIR_SHARE,
    };

    return (item < NET_AIR_ITEMS) ? ids[item] : SETTING_COUNT;
}

static int netAirName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= NET_AIR_ITEMS)
        return -1;

    return netSettingName(buf, max_len, _ui_netAirSetting(index));
}

static int netAirValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= NET_AIR_ITEMS)
        return -1;

    const uint16_t id = _ui_netAirSetting(index);
    if (id != SETTING_NET_AIR_ID)
        return _ui_settingsListValue(buf, max_len, id);

    if (radioUi->edit_mode)
        sniprintf(buf, max_len, "%s_", radioUi->new_sms_text);
    else if (last_state.settings.netAirId == 0)
        sniprintf(buf, max_len, "Off");
    else
        sniprintf(buf, max_len, "%lu",
                  (unsigned long)last_state.settings.netAirId);
    return 0;
}

void _ui_drawNetAir(ui_state_t *ui_state)
{
    const bool on = (last_state.settings.netAir != 0);

    radioUi = ui_state;
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(on ? THEME_WARNING : THEME_TEXT), "%s",
              on ? "TX by itself" : "By radio");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, netAirName,
                          netAirValue);
}

/*
 * Whether a page is on but closed, for want of a password: said here, as
 * otherwise only the web page tells.
 */
static bool netPageLocked(const uint8_t index)
{
    return httpPages_isPrivate(index)
        && (last_state.settings.netPassword[0] == '\0')
        && settings_netPage(&last_state.settings, index);
}

static int netPageValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= NET_PAGE_NUM)
        return -1;

    if (netPageLocked(index) == false)
        return _ui_settingsListValue(buf, max_len, SETTING_NET_PAGE(index));

    sniprintf(buf, max_len, "Locked");
    return 0;
}

void _ui_drawNetPages(ui_state_t *ui_state)
{
    bool locked = false;

    for (uint8_t i = 0; i < NET_PAGE_NUM; i++)
        locked = locked || netPageLocked(i);

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(locked ? THEME_WARNING : THEME_TEXT), "%s",
              locked ? "Set a password" : "Web pages");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, netPageName,
                          netPageValue);
}
#endif
#endif

void _ui_drawSettingsRadio(ui_state_t* ui_state)
{
    gfx_clearScreen();
    radioUi = ui_state;

    // "Radio Settings" on top, or the section entered
    if (ui_state->radio_section == RADIO_SECTION_LIST)
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), currentLanguage->radioSettings);
    else
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s",
                  _ui_radioSectionName(ui_state->radio_section));

    // Handle the special case where a frequency is being input
    if ((ui_state->radio_section != RADIO_SECTION_LIST)
        && (_ui_radioItem(ui_state, ui_state->menu_selected) == R_OFFSET)
        && (ui_state->edit_mode))
    {
        char buf[17] = { 0 };
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_drawRect(rect_origin, rect_width, rect_height, theme_color(THEME_TEXT), false);

        // Print frequency with the most sensible unit
        char     prefix = ' ';
        uint32_t div    = 1;
        if(ui_state->new_offset >= 1000000)
        {
            prefix = 'M';
            div    = 1000000;
        }
        else if(ui_state->new_offset >= 1000)
        {
            prefix = 'k';
            div    = 1000;
        }

        // NOTE: casts are there only to squelch -Wformat warnings on the
        // sniprintf.
        sniprintf(buf, sizeof(buf), "%u.%u", (unsigned int)(ui_state->new_offset / div),
                                            (unsigned int)(ui_state->new_offset % div));
        stripTrailingZeroes(buf);

        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, theme_color(THEME_TEXT), "%s%cHz", buf, prefix);
    }
    else
    {
        // Print radio settings entries
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getRadioEntryName,
                               _ui_getRadioValueName);
    }
}

void _ui_drawMacroTop(const ui_state_t *ui_state)
{
#ifdef CONFIG_RSSI_CAL
    // The squelch being set takes the place of the title
    if (_ui_drawSquelch(ui_state, layout.top_pos, layout.top_font) == false)
#else
    (void)ui_state;
#endif
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                theme_color(THEME_TEXT), currentLanguage->macroMenu);
    if (macro_latched)
    {
        gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                       theme_color(THEME_TEXT), SYMBOL_ALPHA_M_BOX_OUTLINE);
    }
    if(last_state.settings.gps_enabled)
    {
        if(last_state.gps_data.fix_quality > 0)
        {
            gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_RIGHT,
                           theme_color(THEME_TEXT), SYMBOL_CROSSHAIRS_GPS);
        }
        else
        {
            gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_RIGHT,
                           theme_color(THEME_TEXT), SYMBOL_CROSSHAIRS);
        }
    }
}

/*
 * Macro menu: three rows of three entries, one per key 1-9, each its key
 * then its value. A row is measured before it is drawn, so that its entries
 * never run over each other: the left one starts at the left edge, the right
 * one ends at the right edge, the middle one is centred between them.
 */
#define MACRO_COLUMNS 3
#define MACRO_VALUE_LEN 16

/*
 * Smallest gap between two entries of a row.
 */
static uint16_t macroGap(void)
{
    return 2 * gfx_getTextWidth(layout.top_font, " ");
}

struct macroEntry {
    char key[2];                  ///< Key, as text.
    char value[MACRO_VALUE_LEN];  ///< What it does; empty if nothing.
    uint16_t width;               ///< Key, gap and value, in pixels.
    bool showKey;
};

/*
 * Width of an entry, its value in font.
 */
static uint16_t macroEntryWidth(const struct macroEntry *e,
                                const fontSize_t font)
{
    if (e->showKey == false)
        return 0;

    uint16_t width = gfx_getTextWidth(layout.top_font, e->key);
    if (e->value[0] != '\0')
        width += gfx_getTextWidth(layout.top_font, " ")
               + gfx_getTextWidth(font, e->value);

    return width;
}

/*
 * Total width of a row, with the gaps between its entries.
 */
static uint16_t macroRowWidth(struct macroEntry *row, const fontSize_t font)
{
    uint16_t width = 2 * macroGap();

    for (size_t i = 0; i < MACRO_COLUMNS; i++) {
        row[i].width = macroEntryWidth(&row[i], font);
        width += row[i].width;
    }

    return width;
}

/*
 * Values in the font that fits the row: the menu font, then one size
 * smaller, then the longest value cut short until the row fits.
 */
static fontSize_t macroRowFit(struct macroEntry *row)
{
    const uint16_t avail = CONFIG_SCREEN_WIDTH - (2 * layout.horizontal_pad);
    fontSize_t font = layout.top_font;

    if ((macroRowWidth(row, font) > avail) && (font > FONT_SIZE_5PT))
        font = (fontSize_t)(font - 1);

    while (macroRowWidth(row, font) > avail) {
        size_t widest = 0;
        for (size_t i = 1; i < MACRO_COLUMNS; i++) {
            if (row[i].width > row[widest].width)
                widest = i;
        }

        size_t len = strlen(row[widest].value);
        if (len == 0)
            break;
        row[widest].value[len - 1] = '\0';
    }

    return font;
}

static void drawMacroEntry(const struct macroEntry *e, point_t pos,
                           const fontSize_t font)
{
    if (e->showKey == false)
        return;

    gfx_print(pos, layout.top_font, TEXT_ALIGN_LEFT, theme_color(THEME_ACCENT), e->key);
    if (e->value[0] == '\0')
        return;

    pos.x += gfx_getTextWidth(layout.top_font, e->key)
           + gfx_getTextWidth(layout.top_font, " ");
    gfx_print(pos, font, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), "%s", e->value);
}

/*
 * One row of the macro menu.
 *
 * @param ui_state: UI state, for the key selected without a keyboard.
 * @param y: baseline of the row.
 * @param first: index of the first key of the row, 0, 3 or 6.
 * @param values: what each key does, NULL if it does nothing in this mode.
 */
static void drawMacroRow(const ui_state_t *ui_state, const uint16_t y,
                         const uint8_t first,
                         const char *values[MACRO_COLUMNS])
{
    struct macroEntry row[MACRO_COLUMNS];

    for (uint8_t i = 0; i < MACRO_COLUMNS; i++) {
        struct macroEntry *e = &row[i];
        uint8_t index = first + i;

        e->key[0] = (char)('1' + index);
        e->key[1] = '\0';
        e->value[0] = '\0';
        if (values[i] != NULL)
            strncat(e->value, values[i], sizeof(e->value) - 1);
#if defined(CONFIG_UI_NO_KEYBOARD)
        // Only the key under the knob
        e->showKey = (ui_state->macro_menu_selected == index);
#else
        e->showKey = (values[i] != NULL);
        (void)ui_state;
#endif
    }

    fontSize_t font = macroRowFit(row);
    uint16_t gap = macroGap();
    uint16_t left = layout.horizontal_pad;
    uint16_t right = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;

    // Middle entry centred, but never over its neighbours
    uint16_t middle = (CONFIG_SCREEN_WIDTH - row[1].width) / 2;
    uint16_t middleMin = left + row[0].width + gap;
    uint16_t middleMax = right - row[2].width - gap - row[1].width;
    if (middle < middleMin)
        middle = middleMin;
    if (middle > middleMax)
        middle = middleMax;

    drawMacroEntry(&row[0], (point_t){ left, y }, font);
    drawMacroEntry(&row[1], (point_t){ middle, y }, font);
    drawMacroEntry(&row[2], (point_t){ (uint16_t)(right - row[2].width), y },
                   font);
}

const char *_ui_modeName(const uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return "FM";
        case OPMODE_DMR:
            return "DMR";
        case OPMODE_DMR2:
            return "DMR2";
        case OPMODE_YSF:
            return "YSF";
        case OPMODE_M17:
            return "M17";
        case OPMODE_RTTY:
            return "RTTY";
        case OPMODE_POCSAG:
            return "POCSAG";
        case OPMODE_OOK:
            return "OOK";
        case OPMODE_APRS:
            return "APRS";
        case OPMODE_CW:
            return "CW";
        case OPMODE_SSTV:
            return "SSTV";
        case OPMODE_NXDN:
            return "NXDN";
        case OPMODE_DSTAR:
            return "D-STAR";
        case OPMODE_P25:
            return "P25";
        case OPMODE_SONDE:
            return "SONDE";
        default:
            return "";
    }
}

/*
 * First row, keys 1 to 3: CTCSS in FM, timeslot and colour code in DMR.
 */
static void drawMacroRow1(const ui_state_t *ui_state, const uint16_t y)
{
    char tone[MACRO_VALUE_LEN];
    const char *values[MACRO_COLUMNS] = { NULL, NULL, NULL };

    if (last_state.channel.mode == OPMODE_FM) {
        char name[DCS_TONE_NAME_SIZE];
        dcs_toneName(last_state.channel.fm.txToneType,
                     last_state.channel.fm.txTone, name);
        sniprintf(tone, sizeof(tone), "%s %s",
                  _ui_getToneEnabledString(last_state.channel.fm.txToneEn,
                                           last_state.channel.fm.rxToneEn,
                                           true),
                  name);
        values[0] = tone;
        values[1] = "T-";
        values[2] = "T+";
    }
#ifdef CONFIG_DMR
    char ts[MACRO_VALUE_LEN];
    char cc[MACRO_VALUE_LEN];
    if (rtx_isDmrMode(last_state.channel.mode)) {
        sniprintf(ts, sizeof(ts), "TS%u", dmrCall_slot(&last_state.channel));
        sniprintf(cc, sizeof(cc), "CC%u+", last_state.channel.dmr.txColorCode);
        values[0] = ts;
        values[1] = "CC-";
        values[2] = cc;
    }
#endif

    drawMacroRow(ui_state, y, 0, values);
}

/*
 * Second row, keys 4 to 6: FM bandwidth, operating mode, TX power.
 */
static void drawMacroRow2(const ui_state_t *ui_state, const uint16_t y)
{
    char power[MACRO_VALUE_LEN];
    const char *values[MACRO_COLUMNS] = { NULL, NULL, power };

    if (last_state.channel.mode == OPMODE_FM)
        values[0] = (last_state.channel.bandwidth == BW_12_5) ? "BW12.5"
                                                              : "BW25";
    values[1] = _ui_modeName(last_state.channel.mode);

#ifdef CONFIG_MASTER_TX_POWER
    sniprintf(power, sizeof(power), "%s",
              tx_power_level_label(last_state.settings.masterTxPowerLevel));
#else
    const uint32_t mw = last_state.channel.power;
    if (((mw % 1000U) / 100U) == 0U)
        sniprintf(power, sizeof(power), "%uW", (unsigned int)(mw / 1000U));
    else
        sniprintf(power, sizeof(power), "%u.%uW", (unsigned int)(mw / 1000U),
                  (unsigned int)((mw % 1000U) / 100U));
#endif

    drawMacroRow(ui_state, y, 3, values);
}

/*
 * Third row, keys 7 to 9: brightness down and up, or squelch down and up
 * without brightness control; keypad lock.
 */
static void drawMacroRow3(const ui_state_t *ui_state, const uint16_t y)
{
    const char *values[MACRO_COLUMNS] = { NULL, NULL, NULL };

    values[2] = ui_state->input_locked ? "Unlk" : "Lck";
#ifdef CONFIG_SCREEN_BRIGHTNESS
    char brightness[MACRO_VALUE_LEN];
    sniprintf(brightness, sizeof(brightness), "B- %d",
              state.settings.brightness);
    values[0] = brightness;
    values[1] = "B+";
#else
    values[0] = "Sql-";
    values[1] = "Sql+";
#endif

    drawMacroRow(ui_state, y, 6, values);
}

bool _ui_drawMacroMenu(ui_state_t *ui_state)
{
    // Second row halfway between the first and the third
    uint16_t row2 = layout.line1_pos.y
                  + ((layout.line3_large_pos.y - layout.line1_pos.y) / 2);

    _ui_drawMacroTop(ui_state);
    drawMacroRow1(ui_state, layout.line1_pos.y);
    drawMacroRow2(ui_state, row2);
    drawMacroRow3(ui_state, layout.line3_large_pos.y);

    // Draw S-meter bar
    _ui_drawMainBottom();
    return true;
}

/*
 * A menu: the part of the menu paths of its settings in
 * core/settings_help.c, and the names of its entries. The help of entries
 * that are no settings is in ui_menu_help.c.
 */
struct menuHelp {
    const char *menu;
    int (*entryName)(char *buf, uint8_t max_len, uint8_t index);
    uint8_t screen;
};

static const struct menuHelp menuHelps[] = {
    { "", _ui_getMenuTopEntryName, MENU_TOP },
    { "Settings", _ui_getSettingsEntryName, MENU_SETTINGS },
    { "", _ui_getInfoEntryName, MENU_INFO },
    { "", _ui_getBackupRestoreEntryName, MENU_BACKUP_RESTORE },
    { "Display", _ui_getDisplayEntryName, SETTINGS_DISPLAY },
#ifdef CONFIG_GPS
    { "GPS", _ui_getSettingsGPSEntryName, SETTINGS_GPS },
#endif
    { "Radio", _ui_getRadioEntryName, SETTINGS_RADIO },
#ifdef CONFIG_M17
    { "M17", _ui_getM17EntryName, SETTINGS_M17 },
#endif
#ifdef CONFIG_RTTY
    { "RTTY", _ui_getRTTYEntryName, SETTINGS_RTTY },
#endif
#ifdef CONFIG_POCSAG
    { "POCSAG", _ui_getPOCSAGEntryName, SETTINGS_POCSAG },
#endif
#ifdef CONFIG_CW
    { "CW", _ui_getCWEntryName, SETTINGS_CW },
#endif
#ifdef CONFIG_DMR
    { "DMR", _ui_getDMREntryName, SETTINGS_DMR },
#endif
    { "FM", _ui_getFMEntryName, SETTINGS_FM },
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
    { "Scope & Fox", _ui_scopeSettingsName, SETTINGS_SCOPE },
#endif
#ifdef CONFIG_SMS_HISTORY
    { "Messages", _ui_getSmsMenuItem, SMS_MENU },
    { "Messages", _ui_getSmsComposeItem, SMS_COMPOSE },
#endif
#ifdef CONFIG_OOK
    { "OOK Remotes", _ui_getOOKProfileEntry, SETTINGS_OOK },
    { "OOK Remotes", _ui_getOOKEditEntry, SETTINGS_OOK_PROFILE },
#endif
    { "Accessibility", _ui_getAccessibilityEntryName, SETTINGS_ACCESSIBILITY },
#ifdef CONFIG_SETTINGS_FILE
    // Screens of _ui_drawSettingsList()
#ifdef CONFIG_DMR
    { "DMR Extras", _ui_settingsListEntryName, SETTINGS_DMR_EXTRAS },
#endif
#ifdef CONFIG_VOICE_RECORDER
    { "Recorder", _ui_settingsListEntryName, SETTINGS_RECORDER },
#endif
#ifdef CONFIG_YSF
    { "System Fusion", _ui_settingsListEntryName, SETTINGS_YSF },
#endif
#ifdef CONFIG_NXDN
    { "NXDN", _ui_settingsListEntryName, SETTINGS_NXDN },
#endif
#ifdef CONFIG_DSTAR
    { "D-STAR", _ui_settingsListEntryName, SETTINGS_DSTAR },
#endif
#ifdef CONFIG_RX_ALL
    { "All modes", _ui_settingsListEntryName, SETTINGS_RX_ALL },
#endif
#ifdef CONFIG_SELCALL
    { "Selcall", _ui_settingsListEntryName, SETTINGS_SELCALL },
#endif
#ifdef CONFIG_PIN_LOCK
    { "Security", _ui_settingsListEntryName, SETTINGS_SECURITY },
#endif
#ifdef CONFIG_APRS
    { "APRS", _ui_aprsSettingName, SETTINGS_APRS },
#ifdef CONFIG_APRS_AUTO
    { "Beacons", _ui_aprsBeaconName, SETTINGS_APRS_BEACON },
#endif
#endif
#endif
#if defined(CONFIG_USB_NET) && defined(CONFIG_NET_SERVICES)
    { "USB Network", usbNetName, SETTINGS_USB_NET },
    { "Web pages", netPageName, SETTINGS_NET_PAGES },
    { "By radio", netAirName, SETTINGS_NET_AIR },
#endif
};

int _ui_menuEntryHelp(const ui_state_t *ui, const uint8_t screen)
{
    char label[MAX_ENTRY_LEN];

    for (size_t i = 0; i < ARRAY_SIZE(menuHelps); i++) {
        const struct menuHelp *entry = &menuHelps[i];
        if (entry->screen != screen)
            continue;

        // The sections of Settings > Radio are parts of the paths
        const char *menu = entry->menu;
        bool settingFirst = false;
        if (screen == SETTINGS_RADIO) {
            radioUi = ui;
            if (ui->radio_section != RADIO_SECTION_LIST)
                menu = _ui_radioSectionName(ui->radio_section);
            // Sections and entries share names
            settingFirst = ui->radio_section != RADIO_SECTION_LIST;
        }

        if (entry->entryName(label, sizeof(label), ui->menu_selected) < 0)
            return -ENOENT;

        const char *text = _ui_menuHelpText(screen, label);
#ifdef CONFIG_SETTINGS_FILE
        if (settingFirst && (settings_helpFind(menu, label) >= 0))
            text = NULL;
#else
        (void)settingFirst;
#endif
        if (text != NULL)
            return _ui_helpShowText(label, text);

        return _ui_helpShowSetting(menu, label);
    }

#ifdef CONFIG_TOOLS
    if (screen == TOOLS)
        return _ui_toolsHelp();
#endif
#ifdef CONFIG_GAMES
    if (screen == GAMES)
        return _ui_gamesHelp();
#endif

    return -ENOENT;
}
