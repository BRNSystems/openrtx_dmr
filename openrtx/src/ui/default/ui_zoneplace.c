/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_ZONE_PLACES

#include "core/cps_edit.h"
#include "core/graphics.h"
#include "core/log.h"
#include "core/position.h"
#include "core/state.h"
#include "core/zone_place.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include "ui/ui_scan.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Zones by position, docs/specs/zone-places.md: going to them, and Tools >
 * More tools > Zone places.
 */

#define LOOK_MS 10000  ///< Between looks at the position.
#define QUIET_MS 5000  ///< Without a key or a signal before a switch.
#define SHOWN_MS 3000  ///< The name of the zone after a switch.
#define SAVE_MS 2000   ///< After the last key in the tool.
#define ZONES_MAX 250U ///< Listed.
#define NOTICE_SIZE 64U
#define KM 1000U

/**
 * What the radio is in, on the heap while the setting is on.
 */
struct zoneGuide {
    long long lookAt;          ///< Tick of the last look at the position.
    long long busyAt;          ///< Tick of the last key, signal or TX.
    long long shownAt;         ///< Tick of the last switch.
    char area[ZONE_NAME_SIZE]; ///< Zone the radio is in, "" for none.
    bool looked;               ///< lookAt is valid.
    bool pending;              ///< Not offered yet.
    bool asking;               ///< The question is on the screen.
    bool shown;                ///< The name is.
};

/**
 * The tool, on the heap while it is open.
 */
struct zoneTool {
    struct zonePlaceList list;
    uint16_t zone[ZONES_MAX]; ///< Positions in the codeplug.
    long long lastKey;        ///< Tick, ms.
    const char *note;         ///< In place of the title until the next key.
    uint8_t count;
    uint8_t selected;
    bool dirty; ///< Not in the file yet.
};

static struct zoneGuide *guide;
static struct zoneTool *tool;

static bool zoneName(char *name, const uint16_t pos)
{
    bankHdr_t zone;

    if (cps_readBankHeader(&zone, pos) < 0)
        return false;

    snprintf(name, ZONE_NAME_SIZE, "%.*s", CPS_STR_SIZE, zone.name);
    return true;
}

/*
 * The position of a zone in the codeplug, or -ENOENT.
 */
static int findZone(const char *wanted)
{
    char name[ZONE_NAME_SIZE];

    _ui_cpsListOpen(CPS_KIND_ZONE);
    const uint16_t end = _ui_cpsListEnd(CPS_KIND_ZONE);
    for (uint16_t pos = 0; pos < end; pos++) {
        if (zoneName(name, pos) && (strcmp(name, wanted) == 0))
            return pos;
    }

    return -ENOENT;
}

static bool isInUse(const char *zone)
{
    char name[ZONE_NAME_SIZE];

    return state.bank_enabled && zoneName(name, state.bank)
        && (strcmp(name, zone) == 0);
}

/*
 * Whether the radio came into another area.
 */
static void look(void)
{
    struct position here;
    char found[ZONE_NAME_SIZE];

    if (position_get(&here, &state.gps_data, &state.settings) == POSITION_NONE)
        return;

    const int ret = zonePlace_look(here.latitude, here.longitude, guide->area,
                                   found);
    if (ret < 0)
        return;
    if (ret == 0)
        found[0] = '\0';
    if (strcmp(found, guide->area) == 0)
        return;

    strcpy(guide->area, found);
    guide->asking = false;
    guide->pending = (ret > 0) && !isInUse(found);
    log_write(LOG_LEVEL_INFO, "zone", "in the area of %s",
              (ret > 0) ? found : "none");
}

static void goToZone(bool *sync_rtx)
{
    const int pos = findZone(guide->area);

    if (pos < 0) {
        log_write(LOG_LEVEL_WARN, "zone", "no zone %s", guide->area);
        return;
    }

    _ui_goToZone((uint16_t)pos, sync_rtx);
    guide->shown = true;
    guide->shownAt = getTick();
}

/*
 * Ask, or switch, in a quiet moment.
 */
static void offer(const bool editing, bool *sync_rtx)
{
    if (editing || ((getTick() - guide->busyAt) < QUIET_MS)
        || state.scheduleAway || ui_scanRunning() || !_ui_fieldRadioFree())
        return;

    if (state.settings.zoneAuto == ZONE_AUTO_ASK) {
        guide->pending = false;
        guide->asking = (findZone(guide->area) >= 0);
    } else if (state.ui_screen == MAIN_MEM) {
        guide->pending = false;
        goToZone(sync_rtx);
    }
}

bool _ui_zonePlaceTick(const bool editing, bool *sync_rtx)
{
    const long long now = getTick();

    if (state.settings.zoneAuto == ZONE_AUTO_OFF) {
        const bool wasUp = (guide != NULL) && (guide->asking || guide->shown);
        free(guide);
        guide = NULL;
        return wasUp;
    }

    if (guide == NULL) {
        guide = calloc(1, sizeof(*guide));
        if (guide == NULL)
            return false;
        guide->busyAt = now;
    }

    const bool wasAsking = guide->asking;
    const bool wasShown = guide->shown;
    if (rtx_isTransmitting() || platform_getPttStatus() || rtx_rxSquelchOpen()
        || rtx_rxActivity())
        guide->busyAt = now;

    // The flash waits for the end of a transmission
    if ((!guide->looked || ((now - guide->lookAt) >= LOOK_MS))
        && !rtx_isTransmitting()) {
        guide->looked = true;
        guide->lookAt = now;
        look();
    }

    if (guide->shown && ((now - guide->shownAt) >= SHOWN_MS))
        guide->shown = false;
    if (guide->pending)
        offer(editing, sync_rtx);

    return (guide->asking != wasAsking) || (guide->shown != wasShown);
}

bool _ui_zonePlaceKey(const kbd_msg_t msg, const bool locked, bool *sync_rtx)
{
    if ((guide == NULL) || (msg.keys == 0))
        return false;

    guide->busyAt = getTick();
    if (!guide->asking || (msg.keys & KEY_MONI))
        return false;

    guide->asking = false;
    if (locked
        || ((state.ui_screen != MAIN_VFO) && (state.ui_screen != MAIN_MEM)))
        return false;

    if (msg.keys & KEY_ENTER)
        goToZone(sync_rtx);
    return (msg.keys & (KEY_ENTER | KEY_ESC)) != 0;
}

void _ui_drawZonePlaceNotice(void)
{
    char text[NOTICE_SIZE];

    if ((guide == NULL) || (!guide->asking && !guide->shown))
        return;

    if (guide->asking)
        snprintf(text, sizeof(text), "Zone %s? Enter goes there", guide->area);
    else
        snprintf(text, sizeof(text), "Zone %s", guide->area);
    _ui_drawNoticeBox(text);
}

/*
 * The tool
 */

static int enter(void)
{
    char name[ZONE_NAME_SIZE];

    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    if (zonePlace_load(&tool->list) < 0)
        tool->note = "Read failed";
    else if (tool->list.skipped > 0)
        tool->note = "Bad line in the file";

    _ui_cpsListOpen(CPS_KIND_ZONE);
    const uint16_t end = _ui_cpsListEnd(CPS_KIND_ZONE);
    for (uint16_t pos = 0; (pos < end) && (tool->count < ZONES_MAX); pos++) {
        if (!zoneName(name, pos))
            continue;
        if (state.bank_enabled && (state.bank == pos))
            tool->selected = tool->count;
        tool->zone[tool->count++] = pos;
    }
    return 0;
}

static bool save(void)
{
    tool->dirty = false;
    if (zonePlace_save(&tool->list) == 0)
        return true;

    tool->note = "Write failed";
    return false;
}

static void leave(void)
{
    if ((tool != NULL) && tool->dirty)
        save();
    free(tool);
    tool = NULL;
}

static bool tick(void)
{
    if (!tool->dirty || ((getTick() - tool->lastKey) < SAVE_MS)
        || rtx_isTransmitting())
        return false;

    return !save();
}

/*
 * The zone gets the place where the radio is.
 */
static void setHere(const char *name)
{
    struct zonePlace *old = zonePlace_find(&tool->list, name);
    struct zonePlace place;
    struct position here;

    if (position_get(&here, &state.gps_data, &state.settings)
        == POSITION_NONE) {
        tool->note = "No position";
        return;
    }

    place.latitude = here.latitude;
    place.longitude = here.longitude;
    place.radius = (old != NULL) ? old->radius : ZONE_RADIUS_DEFAULT;
    strcpy(place.zone, name);
    if (zonePlace_set(&tool->list, &place) < 0) {
        tool->note = "List is full";
        return;
    }

    tool->note = "Its place is here";
    tool->dirty = true;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    char name[ZONE_NAME_SIZE];

    (void)home;
    if (msg.keys == 0)
        return true;
    if (msg.keys & KEY_ESC)
        return false;

    tool->note = NULL;
    tool->lastKey = getTick();
    if (msg.long_press || (tool->count == 0)
        || !zoneName(name, tool->zone[tool->selected]))
        return true;

    struct zonePlace *place = zonePlace_find(&tool->list, name);
    if (msg.keys & KEY_ENTER) {
        setHere(name);
    } else if (place == NULL) {
        tool->selected = _ui_fieldMove(tool->selected, tool->count, msg);
    } else if (msg.keys & (KEY_STAR | KEY_HASH)) {
        place->radius = zonePlace_nextRadius(place->radius,
                                             (msg.keys & KEY_HASH) != 0);
        tool->dirty = true;
    } else if (msg.keys & KEY_9) {
        zonePlace_remove(&tool->list, name);
        tool->dirty = true;
    } else {
        tool->selected = _ui_fieldMove(tool->selected, tool->count, msg);
    }

    return true;
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    struct position here;
    char name[ZONE_NAME_SIZE];

    if (!zoneName(name, tool->zone[index]))
        return;

    snprintf(left, size, "%s", name);
    const struct zonePlace *place = zonePlace_find(&tool->list, name);
    if (place == NULL)
        return;

    const bool inside =
        (position_get(&here, &last_state.gps_data, &last_state.settings)
         != POSITION_NONE)
        && zonePlace_contains(place, here.latitude, here.longitude, false);
    const char *mark = inside ? "in " : "";
    const unsigned long whole = place->radius / KM;
    const unsigned long tenths = (place->radius % KM) / (KM / 10U);
    if (tenths != 0)
        snprintf(right, size, "%s%lu.%lu km", mark, whole, tenths);
    else
        snprintf(right, size, "%s%lu km", mark, whole);
}

static void draw(void)
{
    const char *title = (tool->note != NULL) ? tool->note :
                                               ui_zonePlaceTool.name;

    if (tool->count == 0)
        _ui_fieldMessage(title, "No zones");
    else
        _ui_fieldList(title, tool->count, tool->selected, row);
}

const struct fieldTool ui_zonePlaceTool = {
    .name = "Zone places",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_ZONE_PLACES
