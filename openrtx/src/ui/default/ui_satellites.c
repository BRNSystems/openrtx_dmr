/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SATELLITES

#include "core/cps.h"
#include "core/graphics.h"
#include "core/sat_list.h"
#include "core/sat_pass.h"
#include "core/sat_track.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#ifdef CONFIG_SSTV_RX
#include "rtx/sstv_rx.h"
#endif
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Satellites, docs/specs/satellites.md: the next passes
 * of the satellites whose elements are on the volume, a map of the sky for
 * each, and following one with the Doppler shift corrected.
 */

#define PASSES_MAX 24U      ///< Passes listed, the earliest.
#define SEARCH_S 86400U     ///< How far ahead passes are looked for.
#define SEARCH_BUDGET_MS 10 ///< Time taken by it at each pass of the UI.
#define ELEVATION_UNIT 5U   ///< Degrees in a unit of the setting.
#define OLD_DAYS 14U        ///< Elements older than this are pointed out.
#define SECONDS_PER_DAY 86400U
#define DEG_RAD 0.01745329f
#define SHIFT_UNIT_HZ 100 ///< The top bar shows tenths of a kHz.

/*
 * The ISS, its voice and picture downlink: ARISS,
 * https://www.ariss.org/contact-the-iss.html
 */
#define ISS_NUMBER 25544U
#define ISS_DOWNLINK_HZ 145800000

#define SKY_X 46       ///< Centre of the map of the sky.
#define SKY_Y 66
#define SKY_RADIUS 40  ///< The horizon.
#define SKY_POINTS 24U ///< Of the way of the satellite.
#define SKY_FONT FONT_SIZE_6PT
#define TEXT_X 98
#define TEXT_Y 28
#define TEXT_LINE 11
#define TEXT_SIZE 24
#define TIME_SIZE 8 ///< "12:34".

/**
 * The tool, on the heap while it is open.
 */
struct satTool {
    struct satList list;
    struct satPass pass[PASSES_MAX];
    struct satellite sat; ///< Being searched, or shown.
    struct satSearch search;
    struct satObserver here;
    point_t way[SKY_POINTS]; ///< On the map, of the pass shown.
    const char *message;     ///< Instead of the list, NULL for none.
    const char *note;        ///< Below the map until the next key.
    uint8_t count;           ///< Passes found.
    uint8_t next;            ///< Satellite searched next.
    uint8_t selected;
    bool searching;          ///< Of sat, passes are being looked for.
    bool detail;             ///< One pass is shown.
    bool fixed;              ///< Seen from the fixed position.
};

static struct satTool *st;

static void nextSatellite(const uint32_t now)
{
    st->searching = false;
    while ((st->next < st->list.count) && !st->searching) {
        const struct tle *tle = &st->list.sat[st->next];
        if (satPass_prepare(&st->sat, tle) == 0) {
            satSearch_begin(&st->search, &st->sat, &st->here, now,
                            now + SEARCH_S);
            st->searching = true;
        }
        st->next++;
    }
}

static const char *prepare(void)
{
    const uint32_t now = _ui_fieldClock(&state.time);
    struct position pos;
    const int ret = satList_load(&st->list);

    if ((ret == -ENOENT) || ((ret == 0) && (st->list.count == 0)))
        return "No files in " SAT_DIR;
    if (ret < 0)
        return "Read failed";
    if (now == 0)
        return "Set the clock";
    if (position_get(&pos, &state.gps_data, &state.settings) == POSITION_NONE)
        return "No position";

    st->fixed = pos.source == POSITION_FIXED;
    satPass_observer(&st->here, pos.latitude, pos.longitude, pos.altitude);
    nextSatellite(now);
    return NULL;
}

static int enter(void)
{
    st = calloc(1, sizeof(*st));
    if (st == NULL)
        return -ENOMEM;

    st->message = prepare();
    return 0;
}

static void leave(void)
{
    free(st);
    st = NULL;
}

/*
 * Put a pass at its place in the order of the time; the latest drops out.
 */
static void insert(const struct satPass *pass)
{
    size_t pos = st->count;

    while ((pos > 0) && (st->pass[pos - 1U].start > pass->start))
        pos--;
    if (pos >= PASSES_MAX)
        return;

    if (st->count < PASSES_MAX)
        st->count++;
    memmove(&st->pass[pos + 1U], &st->pass[pos],
            (st->count - pos - 1U) * sizeof(st->pass[0]));
    st->pass[pos] = *pass;
    if ((st->selected >= pos) && (st->selected > 0)
        && ((st->selected + 1U) < st->count))
        st->selected++;
}

static bool searchTick(const uint32_t now)
{
    const uint32_t lowest = state.settings.satMinElevation * ELEVATION_UNIT;
    const long long start = getTick();

    while (st->searching && ((getTick() - start) < SEARCH_BUDGET_MS)) {
        struct satPass pass;
        const uint8_t result = satSearch_step(&st->search, &pass);

        if (result == SAT_SEARCH_END) {
            nextSatellite(now);
        } else if ((result == SAT_SEARCH_PASS) && (pass.elevation >= lowest)
                   && (pass.end > now)) {
            pass.satellite = st->next - 1U;
            insert(&pass);
        }
    }

    return true;
}

static bool tick(void)
{
    if (st->message != NULL)
        return false;

    const uint32_t now = _ui_fieldClock(&state.time);
    if (st->searching)
        return searchTick(now);

    // A pass that is over leaves the list
    if (!st->detail && (st->count > 0) && (st->pass[0].end < now)) {
        st->count--;
        memmove(&st->pass[0], &st->pass[1], st->count * sizeof(st->pass[0]));
        if (st->selected > 0)
            st->selected--;
        return true;
    }

    return false;
}

static point_t skyPoint(const struct satLook *look)
{
    const float out = SKY_RADIUS * (90.0f - fmaxf(look->elevation, 0.0f))
                    / 90.0f;
    const float azimuth = look->azimuth * DEG_RAD;

    return (point_t){
        (int16_t)lroundf(SKY_X + (out * sinf(azimuth))),
        (int16_t)lroundf(SKY_Y - (out * cosf(azimuth))),
    };
}

static void showPass(void)
{
    const struct satPass *pass = &st->pass[st->selected];
    const uint32_t length = pass->end - pass->start;
    struct satLook look = { 0 };

    satPass_prepare(&st->sat, &st->list.sat[pass->satellite]);
    for (uint32_t i = 0; i < SKY_POINTS; i++) {
        satPass_look(&st->sat, &st->here,
                     pass->start + (length * i / (SKY_POINTS - 1U)), &look);
        st->way[i] = skyPoint(&look);
    }
    st->detail = true;
}

/*
 * True if the satellite of the pass shown is the one followed.
 */
static bool followed(void)
{
    const struct satPass *pass = &st->pass[st->selected];
    struct satTrackStatus status;

    return satTrack_getStatus(&status) && (status.end == pass->end)
        && (strcmp(status.name, st->list.sat[pass->satellite].name) == 0);
}

static void follow(bool *home)
{
    const struct satPass *pass = &st->pass[st->selected];

    if (followed()) {
        satTrack_stop();
        *home = true;
    } else if (satTrack_start(&st->list.sat[pass->satellite], &st->here,
                              pass->end)
               < 0) {
        st->note = "Out of memory";
    } else {
        *home = true;
    }
}

static bool isIss(void)
{
    return st->list.sat[st->pass[st->selected].satellite].number == ISS_NUMBER;
}

/*
 * '#' and '*' on a pass of the ISS: its downlink in the VFO, for pictures or
 * for voice, receiving only, and follow it.
 */
static void tuneIss(const bool pictures, bool *home)
{
    channel_t ch = cps_getDefaultChannel();
    bool sync;

    ch.mode = OPMODE_FM;
#ifdef CONFIG_SSTV
    if (pictures)
        ch.mode = OPMODE_SSTV;
#else
    (void)pictures;
#endif
    ch.bandwidth = BW_25;
    ch.rx_only = 1;
    ch.rx_frequency = ISS_DOWNLINK_HZ;
    ch.tx_frequency = ISS_DOWNLINK_HZ;
    ch.fm.rxToneEn = 0;
    ch.fm.txToneEn = 0;
    if (!_ui_tuneVfo(&ch, &sync)) {
        st->note = "Not in our bands";
        return;
    }

    // home: the caller configures the radio
    if (followed())
        *home = true;
    else
        follow(home);
}

static bool key(const kbd_msg_t msg, bool *home)
{
    st->note = NULL;
    if (msg.keys & KEY_ESC) {
        const bool stay = st->detail;
        st->detail = false;
        return stay;
    }

    if (st->count == 0)
        return true;

    const uint8_t selected = _ui_fieldMove(st->selected, st->count, msg);
    const bool moved = selected != st->selected;
    st->selected = selected;

    // The model of one satellite is kept: that of the search first
    if (st->searching)
        return true;
    if (st->detail && isIss() && (msg.keys & (KEY_HASH | KEY_STAR)))
        tuneIss((msg.keys & KEY_HASH) != 0, home);
    else if (st->detail && (msg.keys & KEY_ENTER))
        follow(home);
    else if ((st->detail && moved) || (msg.keys & KEY_ENTER))
        showPass();

    return true;
}

/*
 * Smallest change of the frequency now.
 */
static int32_t dopplerStep(void)
{
#ifdef CONFIG_SSTV_RX
    struct sstvRxStatus sstv;

    sstvRx_getStatus(&sstv);
    if ((state.channel.mode == OPMODE_SSTV) && sstv.receiving)
        return satTrack_pictureStep(state.settings.satPicture);
#endif

    return SAT_DOPPLER_STEP_HZ;
}

void _ui_satellitesFollow(bool *sync_rtx)
{
    struct satObserver observer;
    struct position pos;

    // The frequency does not move during a transmission
    if (!satTrack_running() || rtx_isTransmitting() || platform_getPttStatus())
        return;

    const bool known = position_get(&pos, &state.gps_data, &state.settings)
                    != POSITION_NONE;
    if (known)
        satPass_observer(&observer, pos.latitude, pos.longitude, pos.altitude);

    const channel_t *ch = &state.channel;
    const uint32_t highest = (ch->rx_frequency > ch->tx_frequency) ?
                                 ch->rx_frequency :
                                 ch->tx_frequency;
    if (satTrack_update(_ui_fieldClock(&state.time), known ? &observer : NULL,
                        highest, state.settings.satDoppler, dopplerStep()))
        *sync_rtx = true;
}

/*
 * Drawing
 */

static long shiftOf(const struct satLook *look)
{
    return satPass_doppler(last_state.channel.rx_frequency, look->rate);
}

bool _ui_satellitesDrawTop(void)
{
    struct satTrackStatus status;

    if (!satTrack_getStatus(&status))
        return false;

    // The shift is shown while the frequency is corrected by it
    const long elevation = lroundf(status.look.elevation);
    const long shift = shiftOf(&status.look) / SHIFT_UNIT_HZ;
    if ((last_state.settings.satDoppler == SAT_DOPPLER_OFF)
        || (status.look.elevation < 0.0f))
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_ACCENT), "SAT %ld", elevation);
    else
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_WARNING), "%ld %c%ld.%ldk", elevation,
                  (shift < 0) ? '-' : '+', labs(shift) / 10, labs(shift) % 10);
    return true;
}

static void passRow(const size_t index, char *left, char *right,
                    const size_t size)
{
    const struct satPass *pass = &st->pass[index];
    char time[TIME_SIZE];

    _ui_fieldTime(time, sizeof(time), pass->start);
    snprintf(left, size, "%s", st->list.sat[pass->satellite].name);
    snprintf(right, size, "%s %2u", time, pass->elevation);
}

static void drawList(void)
{
    char title[TEXT_SIZE];

    snprintf(title, sizeof(title), "Passes%s", st->fixed ? ", fixed" : "");
    if (st->searching)
        snprintf(title, sizeof(title), "Passes %u/%u", st->next,
                 (unsigned int)st->list.count);
    if (st->count == 0)
        _ui_fieldMessage(title, st->searching ? "Wait" : "None in 24 hours");
    else
        _ui_fieldList(title, st->count, st->selected, passRow);
}

static void drawSky(void)
{
    static const struct {
        int8_t x;
        int8_t y;
        char name[2];
    } sides[] = {
        { 0, -1, "N" },
        { 1, 0, "E" },
        { 0, 1, "S" },
        { -1, 0, "W" },
    };
    const color_t dim = theme_color(THEME_DIM);
    const point_t centre = { SKY_X, SKY_Y };

    gfx_drawCircle(centre, SKY_RADIUS, dim);
    gfx_drawCircle(centre, SKY_RADIUS / 2, dim);
    gfx_setPixel(centre, dim);
    for (size_t i = 0; i < ARRAY_SIZE(sides); i++) {
        const point_t pos = {
            (int16_t)(SKY_X - 3 + (sides[i].x * (SKY_RADIUS - 7))),
            (int16_t)(SKY_Y + 4 + (sides[i].y * (SKY_RADIUS - 7))),
        };
        gfx_print(pos, SKY_FONT, TEXT_ALIGN_LEFT, dim, "%s", sides[i].name);
    }
    for (size_t i = 1; i < SKY_POINTS; i++)
        gfx_drawLine(st->way[i - 1U], st->way[i], theme_color(THEME_TEXT));
}

static point_t drawText(point_t pos, const char *text)
{
    gfx_print(pos, SKY_FONT, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), "%s",
              text);
    pos.y += TEXT_LINE;
    return pos;
}

static void drawNow(point_t pos, const uint32_t now)
{
    const struct satPass *pass = &st->pass[st->selected];
    struct satLook look;
    char text[TEXT_SIZE];

    if (satPass_look(&st->sat, &st->here, now, &look) < 0)
        return;

    if ((now >= pass->start) && (now <= pass->end)) {
        const point_t sat = skyPoint(&look);
        const point_t corner = { (int16_t)(sat.x - 2), (int16_t)(sat.y - 2) };
        gfx_drawRect(corner, 5, 5, theme_color(THEME_ACCENT), true);
        snprintf(text, sizeof(text), "Now %ld/%03ld", lroundf(look.elevation),
                 lroundf(look.azimuth) % 360);
    } else if (now < pass->start) {
        const unsigned long wait = pass->start - now;
        snprintf(text, sizeof(text), "In %lu:%02lu:%02lu", wait / 3600U,
                 (wait / 60U) % 60U, wait % 60U);
    } else {
        snprintf(text, sizeof(text), "Over");
    }
    pos = drawText(pos, text);

    snprintf(text, sizeof(text), "%ld km", lroundf(look.range));
    pos = drawText(pos, text);
    snprintf(text, sizeof(text), "%+ld Hz", shiftOf(&look));
    drawText(pos, text);
}

static void drawDetail(void)
{
    const struct satPass *pass = &st->pass[st->selected];
    const struct tle *tle = &st->list.sat[pass->satellite];
    const uint32_t now = _ui_fieldClock(&last_state.time);
    point_t pos = { TEXT_X, TEXT_Y };
    char time[TIME_SIZE];
    char text[TEXT_SIZE];

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", tle->name);
    drawSky();

    _ui_fieldTime(time, sizeof(time), pass->start);
    snprintf(text, sizeof(text), "%s %03u", time, pass->startAz);
    pos = drawText(pos, text);
    _ui_fieldTime(time, sizeof(time), pass->peak);
    snprintf(text, sizeof(text), "%s ^%u", time, pass->elevation);
    pos = drawText(pos, text);
    _ui_fieldTime(time, sizeof(time), pass->end);
    snprintf(text, sizeof(text), "%s %03u", time, pass->endAz);
    pos = drawText(pos, text);
    pos.y += TEXT_LINE / 2;
    drawNow(pos, now);

    const char *hint = followed() ? "Ent stops following" : "Ent follows it";
    if (isIss())
        hint = followed() ? "Ent stop  # SSTV  * FM" :
                            "Ent follow  # SSTV  * FM";
    if (((double)now / SECONDS_PER_DAY) > (tle->epoch + OLD_DAYS))
        hint = "Elements are old";
    if (st->note != NULL)
        hint = st->note;
    _ui_printFitted(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", hint);
}

static void draw(void)
{
    if (st->message != NULL)
        _ui_fieldMessage("Satellites", st->message);
    else if (st->detail)
        drawDetail();
    else
        drawList();
}

const struct fieldTool ui_satellitesTool = {
    .name = "Satellites",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_SATELLITES
