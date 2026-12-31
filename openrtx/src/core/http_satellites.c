/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/datetime.h"
#include "core/http_rows.h"
#include "core/memory_profiling.h"
#include "core/position.h"
#include "core/sat_list.h"
#include "core/sat_pass.h"
#include "core/state.h"
#include "interfaces/delays.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define SEARCH_S (24 * 3600) ///< How far ahead is looked.
#define BUDGET_MS 4          ///< For a step of the search.
#define KEPT_MS 120000       ///< The passes are kept so long after a visit,
#define AGE_MS 600000        ///< and looked for again when they are so old.
#define HEAP_MIN 8192U       ///< Left free for the rest of the radio.
#define ELEVATION_UNIT 5U    ///< Of the setting, degrees.

/**
 * The next pass of each satellite, on the heap while somebody looks.
 */
struct satFinder {
    struct satList list;
    struct satellite sat; ///< Being searched.
    struct satSearch search;
    struct satObserver here;
    struct satPass pass[SAT_LIST_MAX]; ///< In the order of the time.
    const char *message;               ///< Instead of passes, NULL for none.
    uint32_t started;                  ///< Tick, ms.
    uint32_t visited;                  ///< When somebody looked last.
    uint8_t count;                     ///< Passes found.
    uint8_t next;                      ///< Satellite searched next.
    bool searching;                    ///< For a pass of sat.
};

static struct satFinder *finder;

static uint32_t utcNow(void)
{
    const datetime_t time = state.time;

    return (time.year == 0) ? 0 : datetime_toSeconds(&time);
}

/*
 * Go on to the next satellite with usable elements.
 */
static void nextSatellite(const uint32_t utc)
{
    finder->searching = false;
    while ((finder->next < finder->list.count) && !finder->searching) {
        if (satPass_prepare(&finder->sat, &finder->list.sat[finder->next])
            == 0) {
            satSearch_begin(&finder->search, &finder->sat, &finder->here, utc,
                            utc + SEARCH_S);
            finder->searching = true;
        }
        finder->next++;
    }
}

/*
 * @return why there can be no passes, or NULL.
 */
static const char *prepare(void)
{
    const uint32_t utc = utcNow();
    struct position pos;
    const int ret = satList_load(&finder->list);

    if ((ret == -ENOENT) || ((ret == 0) && (finder->list.count == 0)))
        return "No files in " SAT_DIR;
    if (ret < 0)
        return "Reading the files of " SAT_DIR " failed";
    if (utc == 0)
        return "The clock is not set";
    if (position_get(&pos, &state.gps_data, &state.settings) == POSITION_NONE)
        return "The radio does not know where it is";

    satPass_observer(&finder->here, pos.latitude, pos.longitude, pos.altitude);
    nextSatellite(utc);
    return NULL;
}

/*
 * Get ready for somebody who looks.
 *
 * @return false without memory.
 */
static bool getFinder(const uint32_t now)
{
    if ((finder != NULL) && (finder->searching == false)
        && ((finder->message != NULL) || ((now - finder->started) >= AGE_MS)))
        httpSatellites_close();

    if (finder == NULL) {
        if ((getHeapSize() != 0)
            && (getCurrentFreeHeap() < (HEAP_MIN + sizeof(*finder))))
            return false;
        finder = (struct satFinder *)calloc(1, sizeof(*finder));
        if (finder == NULL)
            return false;
        finder->started = now;
        finder->message = prepare();
    }
    finder->visited = now;
    return true;
}

void httpSatellites_close(void)
{
    free(finder);
    finder = NULL;
}

/*
 * Put a pass at its place in the order of the time.
 */
static void insert(const struct satPass *pass)
{
    size_t pos = finder->count++;

    while ((pos > 0) && (finder->pass[pos - 1].start > pass->start)) {
        finder->pass[pos] = finder->pass[pos - 1];
        pos--;
    }
    finder->pass[pos] = *pass;
}

void httpSatellites_run(const uint32_t now)
{
    if (finder == NULL)
        return;
    if ((now - finder->visited) >= KEPT_MS) {
        httpSatellites_close();
        return;
    }

    const uint32_t utc = utcNow();
    const uint32_t lowest = state.settings.satMinElevation * ELEVATION_UNIT;
    const long long start = getTick();
    while (finder->searching && ((getTick() - start) < BUDGET_MS)) {
        struct satPass pass;
        const uint8_t result = satSearch_step(&finder->search, &pass);

        if ((result == SAT_SEARCH_PASS) && (pass.elevation >= lowest)
            && (pass.end > utc)) {
            pass.satellite = finder->next - 1;
            insert(&pass);
            nextSatellite(utc);
        } else if (result == SAT_SEARCH_END) {
            nextSatellite(utc);
        }
    }
}

static void putTime(struct httpText *t, const uint32_t seconds)
{
    const datetime_t time = datetime_fromSeconds(seconds);

    http_printf(t, "<td>%02d:%02d:%02d", time.hour, time.minute, time.second);
}

bool httpSatellites_row(struct httpPage *page, const uint32_t index,
                        struct httpText *t)
{
    if ((index == 0) && (getFinder(page->now) == false)) {
        http_put(t, "<tr><td>No memory for this now");
        return false;
    }
    if (finder == NULL)
        return false;

    if (index == 0) {
        if (finder->message != NULL)
            http_printf(t, "<tr><td>%s", finder->message);
        else
            http_put(t, "<tr><td>UTC<td>Rises<td>Highest<td>Sets<td>Degrees"
                        "<td>From, to");
        return finder->message == NULL;
    }

    if (index > finder->count) {
        if (finder->searching)
            http_printf(t, "<tr><td>Looking, %u of %u", finder->next,
                        (unsigned int)finder->list.count);
        return false;
    }

    const struct satPass *pass = &finder->pass[index - 1];
    http_put(t, "<tr><td>");
    httpRow_field(t, finder->list.sat[pass->satellite].name, TLE_NAME_SIZE);
    putTime(t, pass->start);
    putTime(t, pass->peak);
    putTime(t, pass->end);
    http_printf(t, "<td>%u<td>%u&#176;, %u&#176;", pass->elevation,
                pass->startAz, pass->endAz);
    return true;
}
