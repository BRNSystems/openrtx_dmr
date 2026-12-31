/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_EMCOM

#include "core/eventlog.h"
#include "core/fs.h"
#include "core/graphics.h"
#include "core/roll_call.h"
#include "core/state.h"
#include "core/text_edit.h"
#include "core/userdb.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Net control, docs/specs/emcom.md.
 */

#define SAVE_DELAY_MS 2000    ///< After the last key.
#define HEARD_SAVE_MS 300000  ///< Between writes for times heard alone.
#define LOG_AT_ONCE 4U        ///< Records of the event log read in one go.
#define LOG_DEPTH 64U         ///< Records looked at on opening.
#define SHOWN_MINUTES_MAX 99U ///< Hours from here on.
#define KEY_HASH_INDEX 11  ///< input_getPressedChar() of '#'.
#define TITLE_SIZE 32U

/// Symbols of each key, by input_getPressedChar(): the digits, then '*'.
static const char *const letters[] = {
    "0",    "1",     "ABC2", "DEF3",  "GHI4", "JKL5",
    "MNO6", "PQRS7", "TUV8", "WXYZ9", "/-",
};

enum rollView {
    VIEW_LIST = 0,
    VIEW_TYPE,  ///< A station is typed.
    VIEW_HEARD, ///< One is picked.
    VIEW_NEW,   ///< Asking what to do with the old net.
};

/**
 * The tool, on the heap while it is open.
 */
struct rollTool {
    struct rollCall roll;
    struct eventRecord heard[EVENTLOG_HEARD_MAX];
    size_t heardCount;
    struct textEdit edit;
    long long lastKey;         ///< Tick, ms.
    long long lastSave;        ///< Tick, ms.
    uint32_t appended;         ///< Records of the event log seen.
    const char *note;          ///< In place of the title until the next key.
    char typed[ROLL_STATION_SIZE];
    char path[ROLL_PATH_SIZE]; ///< Of the net kept last, for the note.
    uint8_t selected;
    uint8_t heardSelected;
    uint8_t view; ///< enum rollView.
    bool digits;  ///< The keys type digits only.
    bool dirty;   ///< Not in the file yet.
    bool heardDirty; ///< Only times heard are not in the file yet.
};

static struct rollTool *tool;

/*
 * The callsign of a DMR ID in the user list, or false.
 */
static bool idCallsign(char *buf, const size_t size, const char *station)
{
#ifdef CONFIG_USER_DB
    struct userdbEntry user;
    char *end;
    const unsigned long id = strtoul(station, &end, 10);

    if ((*end == '\0') && (userdb_lookup((uint32_t)id, &user) == 0)) {
        snprintf(buf, size, "%s", user.callsign);
        return true;
    }
#endif
    return false;
}

/*
 * The source of an over was heard: under its callsign and its DMR ID.
 */
static void takeOver(const struct eventRecord *rec)
{
    const uint32_t time = eventlog_seconds(rec->time);
    char station[ROLL_STATION_SIZE];
    char callsign[ROLL_STATION_SIZE];

    if ((rec->kind == EVENT_TX) || (rec->src[0] == '\0'))
        return;

    snprintf(station, sizeof(station), "%.*s", EVENTLOG_PARTY_LEN, rec->src);
    if (roll_heard(&tool->roll, station, time))
        tool->heardDirty = true;
    if (idCallsign(callsign, sizeof(callsign), station)
        && roll_heard(&tool->roll, callsign, time))
        tool->heardDirty = true;
}

/*
 * Look at the newest records of the event log.
 */
static void followLog(const uint32_t records)
{
    struct eventRecord recs[LOG_AT_ONCE];
    size_t count = LOG_AT_ONCE;

    for (size_t from = 0; (from < records) && (count == LOG_AT_ONCE);
         from += LOG_AT_ONCE) {
        count = eventlog_read(from, recs, LOG_AT_ONCE);
        for (size_t i = 0; i < count; i++)
            takeOver(&recs[i]);
    }
}

static int enter(void)
{
    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    if (roll_load(&tool->roll) < 0)
        tool->note = "Read failed";
    else if (tool->roll.skipped > 0)
        tool->note = "Bad line in the file";
    tool->lastSave = getTick();
    tool->appended = eventlog_appended();
    if (tool->roll.count > 0)
        followLog(LOG_DEPTH);
    return 0;
}

static bool save(void)
{
    if (!tool->dirty && !tool->heardDirty)
        return true;

    const bool saved = (roll_save(&tool->roll) == 0);
    if (!saved)
        tool->note = "Write failed";
    // Not again at each pass: the next change tries it again
    tool->dirty = false;
    tool->heardDirty = false;
    tool->lastSave = getTick();
    return saved;
}

static void leave(void)
{
    if (tool == NULL)
        return;

    save();
    free(tool);
    tool = NULL;
}

static bool tick(void)
{
    const uint32_t appended = eventlog_appended();
    const uint32_t behind = appended - tool->appended;
    const long long now = getTick();
    bool redraw = false;

    if (behind != 0) {
        tool->appended = appended;
        followLog((behind < LOG_DEPTH) ? behind : LOG_DEPTH);
        redraw = true;
    }

    const bool due = tool->dirty
                  || (tool->heardDirty
                      && ((now - tool->lastSave) > HEARD_SAVE_MS));
    if (!due || ((now - tool->lastKey) < SAVE_DELAY_MS) || rtx_isTransmitting())
        return redraw;

    return !save() || redraw;
}

static void checkIn(const char *station)
{
    size_t index;
    const int ret = roll_checkIn(&tool->roll, station,
                                 _ui_fieldClock(&state.time), &index);

    if (ret == -ENOSPC) {
        tool->note = "List is full";
    } else if (ret < 0) {
        tool->note = "Not a station";
    } else {
        tool->selected = (uint8_t)index;
        tool->dirty = true;
        if (ret > 0)
            tool->note = "In the list already";
    }
    tool->view = VIEW_LIST;
}

static void typeKey(const kbd_msg_t msg)
{
    struct textEdit *edit = &tool->edit;

    if (msg.keys & KEY_ESC) {
        if ((edit->len == 0) || msg.long_press)
            tool->view = VIEW_LIST;
        else
            textedit_backspace(edit);
        return;
    }
    if (msg.long_press)
        return;

    if (msg.keys & KEY_ENTER) {
        checkIn(tool->typed);
    } else if (msg.keys & (KEY_DOWN | KEY_RIGHT)) {
        // The next letter is on the same key
        textedit_commit(edit);
    } else if (input_isCharPressed(msg)) {
        const uint8_t pressed = input_getPressedChar(msg);
        if (pressed == KEY_HASH_INDEX) {
            textedit_commit(edit);
            tool->digits = !tool->digits;
        } else if (tool->digits && (pressed <= 9U)) {
            textedit_commit(edit);
            textedit_insert(edit, (char)('0' + pressed));
        } else if (pressed < KEY_HASH_INDEX) {
            textedit_tap(edit, pressed, letters[pressed], getTick(),
                         input_longPressMs());
        }
    }
}

/*
 * The source of a record: NUL padded, not terminated when it fills the field.
 */
static void copySource(char *buf, const size_t size, const size_t index)
{
    snprintf(buf, size, "%.*s", EVENTLOG_PARTY_LEN, tool->heard[index].src);
}

static void heardKey(const kbd_msg_t msg)
{
    char station[ROLL_STATION_SIZE];

    if (msg.keys & KEY_ESC) {
        tool->view = VIEW_LIST;
    } else if (msg.keys & KEY_ENTER) {
        copySource(station, sizeof(station), tool->heardSelected);
        checkIn(station);
    } else {
        tool->heardSelected = _ui_fieldMove(tool->heardSelected,
                                            tool->heardCount, msg);
    }
}

static void newKey(const kbd_msg_t msg)
{
    if ((msg.keys & (KEY_ENTER | KEY_9 | KEY_ESC)) == 0)
        return;

    tool->view = VIEW_LIST;
    if (msg.keys & KEY_ESC)
        return;

    if (msg.keys & KEY_9) {
        const int ret = fs_remove(ROLL_FILE);
        if ((ret < 0) && (ret != -ENOENT)) {
            tool->note = "Delete failed";
            return;
        }
        memset(&tool->roll, 0, sizeof(tool->roll));
        tool->dirty = false;
        tool->heardDirty = false;
    } else {
        // What is not in a file is not cleared
        if (!save())
            return;
        if (roll_close(&tool->roll, tool->path) < 0) {
            tool->note = "Not kept";
            return;
        }
        tool->note = tool->path + sizeof(ROLL_DIR);
    }
    tool->selected = 0;
}

static void openHeard(void)
{
    tool->heardCount = eventlog_lastHeard(tool->heard, EVENTLOG_HEARD_MAX);
    tool->heardSelected = 0;
    if (tool->heardCount == 0)
        tool->note = "Nobody heard yet";
    else
        tool->view = VIEW_HEARD;
}

static uint32_t quietLimit(void)
{
    return roll_quietLimit(state.settings.rollQuiet);
}

/*
 * The selected station said something.
 */
static void markHeard(void)
{
    struct rollEntry *entry = &tool->roll.entry[tool->selected];
    const uint32_t now = _ui_fieldClock(&state.time);

    if (now != 0)
        entry->heard = now;
    tool->dirty = true;
}

static void nextQuiet(void)
{
    const int index = roll_nextQuiet(&tool->roll, tool->selected + 1U,
                                     _ui_fieldClock(&state.time), quietLimit());

    if (index < 0)
        tool->note = "Nobody is quiet";
    else
        tool->selected = (uint8_t)index;
}

/*
 * The keys that need a station in the list.
 */
static void entryKey(const kbd_msg_t msg)
{
    struct rollCall *roll = &tool->roll;

    tool->selected = _ui_fieldMove(tool->selected, roll->count, msg);
    if (msg.keys & KEY_ENTER) {
        struct rollEntry *entry = &roll->entry[tool->selected];
        entry->state = (uint8_t)((entry->state + 1U) % ROLL_STATES);
        markHeard();
    } else if (msg.keys & KEY_1) {
        markHeard();
        tool->note = "Heard now";
    } else if (msg.keys & KEY_3) {
        nextQuiet();
    } else if (msg.keys & KEY_9) {
        roll_remove(roll, tool->selected);
        if ((tool->selected >= roll->count) && (tool->selected > 0))
            tool->selected--;
        tool->dirty = true;
    } else if (msg.keys & KEY_0) {
        tool->view = VIEW_NEW;
    }
}

static bool listKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC)
        return false;
    if (msg.long_press)
        return true;

    if (msg.keys & KEY_STAR) {
        tool->typed[0] = '\0';
        textedit_init(&tool->edit, tool->typed, 0, ROLL_STATION_SIZE - 1U);
        tool->view = VIEW_TYPE;
    } else if (msg.keys & KEY_HASH) {
        openHeard();
    } else if (tool->roll.count > 0) {
        entryKey(msg);
    }

    return true;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys == 0)
        return true;

    tool->note = NULL;
    tool->lastKey = getTick();
    switch (tool->view) {
        case VIEW_TYPE:
            typeKey(msg);
            break;
        case VIEW_HEARD:
            heardKey(msg);
            break;
        case VIEW_NEW:
            newKey(msg);
            break;
        default:
            return listKey(msg);
    }

    return true;
}

static void heardRow(const size_t index, char *left, char *right,
                     const size_t size)
{
    (void)right;
    copySource(left, size, index);
}

/*
 * A callsign instead of a DMR ID the user list holds.
 */
static void printStation(char *buf, const size_t size, const char *station)
{
    if (!idCallsign(buf, size, station))
        snprintf(buf, size, "%s", station);
}

/// By enum rollState: the names of the file are too long beside a callsign.
static const char *const shortStates[ROLL_STATES] = {
    "in",
    "tfc",
    "prio",
    "left",
};

static void row(const size_t index, char *left, char *right, const size_t size)
{
    const struct rollEntry *entry = &tool->roll.entry[index];
    const uint32_t limit = quietLimit();
    const uint32_t quiet = roll_quietMinutes(entry,
                                             _ui_fieldClock(&last_state.time));
    char time[8] = "--:--";
    char name[ROLL_STATION_SIZE];

    printStation(name, sizeof(name), entry->station);
    if (entry->time != 0)
        _ui_fieldTime(time, sizeof(time), entry->time);
    snprintf(left, size, "%u %s", (unsigned int)(index + 1U), name);
    if ((limit == 0) || (quiet < limit))
        snprintf(right, size, "%s %s", shortStates[entry->state], time);
    else if (quiet <= SHOWN_MINUTES_MAX)
        snprintf(right, size, "%s q %lum", shortStates[entry->state],
                 (unsigned long)quiet);
    else
        snprintf(right, size, "%s q %luh", shortStates[entry->state],
                 (unsigned long)(quiet / 60U));
}

static void drawList(void)
{
    const struct rollCall *roll = &tool->roll;
    const unsigned int waiting = roll_count(roll, ROLL_TRAFFIC)
                               + roll_count(roll, ROLL_PRIORITY);
    const unsigned int present = roll->count - roll_count(roll, ROLL_LEFT);
    const unsigned int quiet =
        roll_countQuiet(roll, _ui_fieldClock(&last_state.time), quietLimit());
    char title[TITLE_SIZE];

    if (tool->note != NULL)
        snprintf(title, sizeof(title), "%s", tool->note);
    else if (quiet > 0)
        snprintf(title, sizeof(title), "%u in, %u tfc, %u quiet", present,
                 waiting, quiet);
    else
        snprintf(title, sizeof(title), "%u in, %u tfc", present, waiting);

    if (roll->count > 0) {
        _ui_fieldList(title, roll->count, tool->selected, row);
        return;
    }

    _ui_fieldTitle((tool->note != NULL) ? title : ui_rollTool.name);
    _ui_fieldText("* type a station\n# pick one heard\nEnter: its state\n"
                  "1 heard, 3 quiet one");
}

static void drawType(void)
{
    _ui_fieldTitle(tool->digits ? "Station: 123" : "Station: ABC");
    gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_ACCENT), "%s_", tool->typed);
    _ui_fieldHint(tool->digits ? "Ent done, # letters" : "Ent done, # digits");
}

static void draw(void)
{
    switch (tool->view) {
        case VIEW_TYPE:
            drawType();
            break;
        case VIEW_HEARD:
            _ui_fieldList("Last heard", tool->heardCount, tool->heardSelected,
                          heardRow);
            break;
        case VIEW_NEW:
            _ui_fieldTitle("New net?");
            _ui_fieldText("Enter keeps this one\nin a file\n"
                          "9 deletes this one\nEsc goes on with it");
            break;
        default:
            drawList();
            break;
    }
}

const struct fieldTool ui_rollTool = {
    .name = "Net control",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_EMCOM
