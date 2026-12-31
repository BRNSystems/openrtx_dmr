/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/fs.h"
#include "core/http_rows.h"
#include "core/net_board.h"
#include "core/net_services.h"
#include "core/state.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"

#include <stdlib.h>

#define DECIMAL 10
#define SECRET_MAX 100U
#define GUESS_SIZE 6
#define VISITS_FILE NET_BOARD_DIR "/visits.bin"
#define VISITS_MS 1800000 ///< A visit waits so long to be written.

/**
 * The number everybody guesses.
 */
struct numberGame {
    uint32_t request; ///< The guess looked at last: when it was asked.
    uint32_t guess;   ///< It, 0 for none.
    uint16_t tries;
    uint8_t secret;   ///< 0 before the first game.
    bool found;
};

static struct numberGame game;

static uint32_t visits;
static uint32_t visitsSaved; ///< When there was none to write last, ms.
static bool visitsRead;
static bool visitsChanged;

/*
 * Look at a guess, but not twice at the same.
 */
static void guess(const struct httpPage *page)
{
    char text[GUESS_SIZE];

    if ((httpRow_query(page, "g", text, sizeof(text)) <= 0)
        || ((page->since == game.request) && (game.guess != 0)))
        return;

    if ((game.secret == 0) || game.found) {
        game.secret = 1 + (netServices_random() % SECRET_MAX);
        game.tries = 0;
        game.found = false;
    }
    game.request = page->since;
    game.guess = strtoul(text, NULL, DECIMAL);
    game.tries++;
    game.found = (game.guess == game.secret);
}

bool httpAbout_gameRow(struct httpPage *page, const uint32_t index,
                       struct httpText *t)
{
    if (index == 1) {
        if (page->air == false)
            http_put(t, "<h2>Noughts and crosses</h2><div id=\"o\"></div>");
        return false;
    }

    guess(page);
    http_printf(t,
                "<h2>A number from 1 to %u</h2><p>All visitors guess the "
                "same one.",
                SECRET_MAX);
    if (game.found)
        http_printf(t, "<p>%lu is right, after %u tries. Now a new one:",
                    (unsigned long)game.guess, game.tries);
    else if (game.guess != 0)
        http_printf(t, "<p>%lu is too %s. Tries: %u", (unsigned long)game.guess,
                    (game.guess < game.secret) ? "small" : "large", game.tries);
    http_put(t, "<form><input name=\"g\" size=\"4\" inputmode=\"numeric\" "
                "maxlength=\"3\"> <button>Guess</button></form>");
    return true;
}

/*
 * Number of visits
 */

static void readVisits(void)
{
    struct fsFile *file;

    if (visitsRead || (fs_isMounted() == false))
        return;

    visitsRead = true;
    if (fs_open(&file, VISITS_FILE, FS_O_READ) < 0)
        return;
    uint32_t stored = 0;
    if (fs_read(file, &stored, sizeof(stored)) == sizeof(stored))
        visits += stored;
    fs_close(file);
}

static void writeVisits(void)
{
    struct fsFile *file;

    fs_mkdir(NET_BOARD_DIR);
    if (fs_open(&file, VISITS_FILE, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) < 0)
        return;
    fs_write(file, &visits, sizeof(visits));
    fs_close(file);
}

void httpPages_visit(void)
{
    if (httpPages_allowed(NET_PAGE_ABOUT) == false)
        return;

    readVisits();
    visits++;
    visitsChanged = true;
}

void httpAbout_run(const uint32_t now)
{
    if (visitsChanged == false)
        visitsSaved = now;
    else if (((now - visitsSaved) >= VISITS_MS)
             && (rtx_isTransmitting() == false))
        httpAbout_close();
}

void httpAbout_close(void)
{
    if (visitsChanged && fs_isMounted())
        writeVisits();
    visitsChanged = false;
}

bool httpAbout_row(struct httpPage *page, const uint32_t index,
                   struct httpText *t)
{
    const hwInfo_t *hw = platform_getHwInfo();

    (void)index;
    (void)page;
    readVisits();
    http_put(t, "<p>");
    httpRow_field(t, hw->name, sizeof(hw->name));
    http_put(t, " with OpenRTX " GIT_VERSION "<br>Callsign ");
    httpRow_field(t, state.settings.callsign, sizeof(state.settings.callsign));
    if (hw->vhf_band)
        http_printf(t, "<br>%u to %u MHz", hw->vhf_minFreq, hw->vhf_maxFreq);
    if (hw->uhf_band)
        http_printf(t, "<br>%u to %u MHz", hw->uhf_minFreq, hw->uhf_maxFreq);
    http_printf(t,
                "<p>The first page was opened %lu times.<p>OpenRTX is free "
                "software for radios: openrtx.org",
                (unsigned long)visits);
    return false;
}
