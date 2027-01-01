/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include <stdio.h>
#include "core/foxhunt.h"
#include "core/graphics.h"
#include "core/scope.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "ui/ui_default.h"

#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)

#define HZ_PER_KHZ 1000U

/*
 * Settings > Scope & Fox: every variant of the band scope and the fox hunt,
 * one line each. Enter edits a line, up and down then change its value.
 */
static const char *items[] = {
#ifdef CONFIG_BAND_SCOPE
    "Scope step", "Scope bins", "Waterfall",  "Band edge", "Settle",
    "1st RSSI",   "Peak fall",  "Bar top",    "Peaks",
    "Auto listen",
#endif
#ifdef CONFIG_FOX_HUNT
    "Fox beep",   "Fox pitch",  "Fox volume", "Fox top",   "Fox period",
#endif
#ifdef CONFIG_FOX_EAR
    "Fox direction",
#endif
#ifdef CONFIG_FOX_HISTORY
    "Fox history", "Fox log",
#endif
};

const uint8_t settings_scope_num = ARRAY_SIZE(items);

/*
 * Number of values of an item.
 */
static uint8_t valueCount(const uint8_t item)
{
    switch (item) {
#ifdef CONFIG_BAND_SCOPE
        case SC_STEP:
            return scope_stepCount();
        case SC_BINS:
            return scope_binCountCount();
        case SC_SETTLE:
            return scope_settleCount();
        case SC_DECAY:
            return scope_decayCount();
        case SC_RANGE:
            return scope_rangeCount();
        case SC_CAPTURE:
            return SCOPE_CAPTURE_MAX + 1;
#endif
#ifdef CONFIG_FOX_HUNT
        case SC_FOX_PITCH:
            return foxhunt_pitchRangeCount();
        case SC_FOX_VOLUME:
            return foxhunt_volumeCount();
        case SC_FOX_TOP:
            return foxhunt_topCount();
        case SC_FOX_PERIOD:
            return foxhunt_periodCount();
#endif
#ifdef CONFIG_FOX_HISTORY
        case SC_FOX_HISTORY:
            return FOX_HISTORY_SPANS;
#endif
        default:
            return 2; // On and off
    }
}

/*
 * Value index of an item, in the settings given.
 */
static uint8_t valueOf(const settings_t *s, const uint8_t item)
{
    switch (item) {
#ifdef CONFIG_BAND_SCOPE
        case SC_STEP:
            return s->scopeStep;
        case SC_BINS:
            return s->scopeBins;
        case SC_WATERFALL:
            return s->scopeWaterfall;
        case SC_WRAP:
            return s->scopeWrap;
        case SC_SETTLE:
            return s->scopeSettle;
        case SC_KEEP_FIRST:
            return s->scopeKeepFirst;
        case SC_DECAY:
            return s->scopeDecay;
        case SC_RANGE:
            return s->scopeRange;
        case SC_PEAKS_OFF:
            return s->scopePeaksOff;
        case SC_CAPTURE:
            return s->scopeCapture;
#endif
#ifdef CONFIG_FOX_HUNT
        case SC_FOX_BEEP:
            return s->foxBeep;
        case SC_FOX_PITCH:
            return s->foxPitch;
        case SC_FOX_VOLUME:
            return s->foxVolume;
        case SC_FOX_TOP:
            return s->foxTop;
        case SC_FOX_PERIOD:
            return s->foxPeriod;
#endif
#ifdef CONFIG_FOX_EAR
        case SC_FOX_EAR:
            return s->foxEar;
#endif
#ifdef CONFIG_FOX_HISTORY
        case SC_FOX_HISTORY:
            return s->foxHistory;
        case SC_FOX_LOG:
            return s->foxLog;
#endif
        default:
            return 0;
    }
}

static void setValue(settings_t *s, const uint8_t item, const uint8_t value)
{
    switch (item) {
#ifdef CONFIG_BAND_SCOPE
        case SC_STEP:
            s->scopeStep = value;
            break;
        case SC_BINS:
            s->scopeBins = value;
            break;
        case SC_WATERFALL:
            s->scopeWaterfall = value;
            break;
        case SC_WRAP:
            s->scopeWrap = value;
            break;
        case SC_SETTLE:
            s->scopeSettle = value;
            break;
        case SC_KEEP_FIRST:
            s->scopeKeepFirst = value;
            break;
        case SC_DECAY:
            s->scopeDecay = value;
            break;
        case SC_RANGE:
            s->scopeRange = value;
            break;
        case SC_PEAKS_OFF:
            s->scopePeaksOff = value;
            break;
        case SC_CAPTURE:
            s->scopeCapture = value;
            break;
#endif
#ifdef CONFIG_FOX_HUNT
        case SC_FOX_BEEP:
            s->foxBeep = value;
            break;
        case SC_FOX_PITCH:
            s->foxPitch = value;
            break;
        case SC_FOX_VOLUME:
            s->foxVolume = value;
            break;
        case SC_FOX_TOP:
            s->foxTop = value;
            break;
        case SC_FOX_PERIOD:
            s->foxPeriod = value;
            break;
#endif
#ifdef CONFIG_FOX_EAR
        case SC_FOX_EAR:
            s->foxEar = value;
            break;
#endif
#ifdef CONFIG_FOX_HISTORY
        case SC_FOX_HISTORY:
            s->foxHistory = value;
            break;
        case SC_FOX_LOG:
            s->foxLog = value;
            break;
#endif
        default:
            break;
    }
}

void _ui_scopeSettingsChange(const uint8_t item, const bool up)
{
    const uint8_t count = valueCount(item);
    uint8_t value = valueOf(&state.settings, item);

    // An erased field may hold an index past the table
    if (value >= count)
        value = 0;
    else if (up)
        value = (value + 1) % count;
    else
        value = (value + count - 1) % count;

    setValue(&state.settings, item, value);
}

int _ui_scopeSettingsName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_scope_num)
        return -1;

    sniprintf(buf, max_len, "%s", items[index]);
    return 0;
}

static void printOnOff(char *buf, const uint8_t max_len, const uint8_t value,
                       const char *off, const char *on)
{
    sniprintf(buf, max_len, "%s", (value != 0) ? on : off);
}

#ifdef CONFIG_BAND_SCOPE
static void printScope(char *buf, const uint8_t max_len, const uint8_t item,
                       const uint8_t value)
{
    switch (item) {
        case SC_STEP: {
            const uint32_t hz = scope_stepHz(value);
            sniprintf(buf, max_len, "%lu.%02lu",
                      (unsigned long)(hz / HZ_PER_KHZ),
                      (unsigned long)((hz % HZ_PER_KHZ) / 10));
            break;
        }
        case SC_BINS:
            sniprintf(buf, max_len, "%u", scope_binCount(value));
            break;
        case SC_WATERFALL:
            printOnOff(buf, max_len, value, "Off", "On");
            break;
        case SC_WRAP:
            printOnOff(buf, max_len, value, "Stop", "Wrap");
            break;
        case SC_CAPTURE:
            if (value == 0)
                sniprintf(buf, max_len, "Off");
            else
                sniprintf(buf, max_len, "%u dB", scope_captureDb(value));
            break;
        case SC_SETTLE:
            sniprintf(buf, max_len, "%uus", scope_settleUs(value));
            break;
        case SC_KEEP_FIRST:
            printOnOff(buf, max_len, value, "Drop", "Keep");
            break;
        case SC_PEAKS_OFF:
            printOnOff(buf, max_len, value, "Shown", "Off");
            break;
        case SC_DECAY:
            if (scope_decayDb(value) == 0)
                sniprintf(buf, max_len, "Hold");
            else
                sniprintf(buf, max_len, "%udB", scope_decayDb(value));
            break;
        default:
            sniprintf(buf, max_len, "%d", scope_topDbm(value));
            break;
    }
}
#endif

#ifdef CONFIG_FOX_HUNT
static void printFox(char *buf, const uint8_t max_len, const uint8_t item,
                     const uint8_t value)
{
    uint16_t low;
    uint16_t high;

    switch (item) {
#ifdef CONFIG_FOX_EAR
        case SC_FOX_EAR:
#endif
        case SC_FOX_BEEP:
            printOnOff(buf, max_len, value, "Off", "On");
            break;
        case SC_FOX_PITCH:
            foxhunt_pitchRange(value, &low, &high);
            sniprintf(buf, max_len, "%u-%u", low, high);
            break;
        case SC_FOX_VOLUME:
            if (foxhunt_volume(value) == FOXHUNT_VOLUME_FOLLOW)
                sniprintf(buf, max_len, "Speaker");
            else
                sniprintf(buf, max_len, "%u%%", foxhunt_volume(value));
            break;
        case SC_FOX_TOP:
            sniprintf(buf, max_len, "%d", (int)foxhunt_topDbm(value));
            break;
        default:
            sniprintf(buf, max_len, "%ums", foxhunt_periodMs(value));
            break;
    }
}
#endif

static int itemValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_scope_num)
        return -1;

    const uint8_t value = valueOf(&last_state.settings, index);

#ifdef CONFIG_FOX_HISTORY
    if (index >= SC_FOX_HISTORY)
        return _ui_settingsListValue(buf, max_len,
                                     SETTING_FOX_HISTORY + index
                                         - SC_FOX_HISTORY);
#endif
#ifdef CONFIG_FOX_HUNT
    if (index >= SC_FOX_BEEP) {
        printFox(buf, max_len, index, value);
        return 0;
    }
#endif
#ifdef CONFIG_BAND_SCOPE
    printScope(buf, max_len, index, value);
#endif
    return 0;
}

void _ui_drawSettingsScope(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Scope & Fox");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_scopeSettingsName,
                          itemValue);
}

#endif // CONFIG_BAND_SCOPE || CONFIG_FOX_HUNT
