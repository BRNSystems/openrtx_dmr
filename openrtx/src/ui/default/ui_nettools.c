/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_NET_TOOLS

#include "core/dmr_net.h"
#include "core/graphics.h"
#include "core/input.h"
#include "core/channel_text.h"
#include "core/gps.h"
#include "core/net_overview.h"
#include "core/remote_status.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "protocols/data/dmr_icmp.h"
#include "ui/ui_default.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STATION_CHARS 15  ///< 12.255.255.255 fits.
#define VALUE_CHARS 20
#define KEY_STAR_INDEX 10 ///< input_getPressedChar() of '*'.
#define HEARD_FONT FONT_SIZE_6PT
#define HEARD_LINE 12
#define PROTO_ICMP 1
#define PROTO_TCP 6
#define PROTO_UDP 17

enum pingRow { ROW_STATION = 0, ROW_COUNT, ROW_SIZE, ROW_START, PING_ROWS };

static const uint16_t counts[] = { 1, 4, 10, 100 };
static const uint16_t sizes[] = { 0, 32, 100, DMR_ICMP_DATA_MAX };

enum remoteRow {
    REMOTE_ROW_STATION = 0,
    REMOTE_ROW_SHOW,
    REMOTE_ROW_START,
    REMOTE_ROW_ANSWER,
    REMOTE_ROWS,
};

/**
 * What was chosen, on the heap while a network tool is open.
 */
struct netTools {
    const char *note; ///< Why the pings did not start.
    uint8_t row;      ///< enum pingRow.
    uint8_t count;    ///< Index in counts.
    uint8_t size;     ///< Index in sizes.
    bool all;         ///< Remote status: also what needs the password.
    char station[STATION_CHARS + 1];
};

static struct netTools *nt;

int _ui_netToolsEnter(void)
{
    const int ret = dmrNet_open();

    if (ret != 0)
        return ret;
    free(nt);
    nt = calloc(1, sizeof(*nt));
    if (nt == NULL) {
        dmrNet_close();
        return -ENOMEM;
    }
#ifdef CONFIG_NET_SERVICES
    if (remoteStatus_open() != 0) {
        _ui_netToolsExit();
        return -ENOMEM;
    }
#endif

    nt->count = 1;
    nt->size = 1;
#ifdef CONFIG_DMR
    // The contact of the channel, if it is a single station
    const rtxStatus_t status = rtx_getCurrentStatus();
    if (rtx_isDmrMode(state.channel.mode) && status.dmrPrivate
        && (status.dmrDstId != 0))
        sniprintf(nt->station, sizeof(nt->station), "%lu",
                  (unsigned long)status.dmrDstId);
#endif
    return 0;
}

void _ui_netToolsExit(void)
{
#ifdef CONFIG_NET_SERVICES
    remoteStatus_close();
#endif
    dmrNet_close();
    free(nt);
    nt = NULL;
}

static const char *problem(const int error)
{
    switch (error) {
        case 0:
        case -ECANCELED:
            return NULL;
        case -ENOTSUP:
            return "Needs DMR or M17";
        case -EADDRNOTAVAIL:
            return "Set the DMR ID";
        case -EPERM:
            return "TX is off here";
        default:
            return "Not a station";
    }
}

static bool pinging(const struct dmrPingStatus *ping)
{
    return (ping->state != DMR_PING_IDLE) && (ping->state != DMR_PING_DONE);
}

static void startStop(void)
{
    struct dmrPingStatus ping;

    dmrNet_status(&ping);
    if (pinging(&ping)) {
        dmrNet_stop();
        return;
    }
    nt->note = problem(dmrNet_ping(dmrNet_station(nt->station),
                                   counts[nt->count], sizes[nt->size],
                                   (uint32_t)getTick()));
}

static void typeStation(const kbd_msg_t msg)
{
    const size_t len = strlen(nt->station);
    const uint8_t key = input_getPressedChar(msg);

    if ((key > KEY_STAR_INDEX) || (len >= STATION_CHARS))
        return;
    nt->station[len] = (key == KEY_STAR_INDEX) ? '.' : ('0' + key);
    nt->station[len + 1] = '\0';
}

bool _ui_pingKey(const kbd_msg_t msg)
{
    const size_t len = strlen(nt->station);
    const bool typing = (nt->row == ROW_STATION);

    if (msg.keys != 0)
        nt->note = NULL;
    if ((msg.keys & KEY_ESC) != 0) {
        if (msg.long_press || !typing || (len == 0))
            return false;
        nt->station[len - 1] = '\0';
        return true;
    }
    if (msg.long_press)
        return true;

    if ((msg.keys & (KEY_UP | KNOB_LEFT)) != 0) {
        nt->row = (nt->row + PING_ROWS - 1) % PING_ROWS;
    } else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0) {
        nt->row = (nt->row + 1) % PING_ROWS;
    } else if ((msg.keys & KEY_ENTER) != 0) {
        if (nt->row == ROW_COUNT)
            nt->count = (nt->count + 1) % ARRAY_SIZE(counts);
        else if (nt->row == ROW_SIZE)
            nt->size = (nt->size + 1) % ARRAY_SIZE(sizes);
        else
            startStop();
    } else if (typing && input_isCharPressed(msg)) {
        typeStation(msg);
    }

    return true;
}

bool _ui_heardKey(const kbd_msg_t msg)
{
    return (msg.keys & KEY_ESC) == 0;
}

/*
 * What the pings do, and their results so far.
 */
static void drawResults(const struct dmrPingStatus *ping, point_t pos)
{
    const color_t color = theme_color(THEME_ACCENT);
    const uint16_t width = _ui_lineWidth();
    static const char *const losses[] = {
        [DMR_PING_SILENCE] = "no answer",
        [DMR_PING_UNREACHABLE] = "unreachable",
        [DMR_PING_TIME_EXCEEDED] = "time exceeded",
    };

    if (ping->state == DMR_PING_IDLE)
        return;

    if (ping->state == DMR_PING_WAITING)
        _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, width,
                        "%u: channel busy?", ping->sent + 1);
    else if (ping->state == DMR_PING_SENT)
        _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, width,
                        "%u: sent", ping->sent);
    else if (ping->lastMs != 0)
        _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, width,
                        "%u: %lu ms", ping->sent, (unsigned long)ping->lastMs);
    else if (ping->lost != 0)
        _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, width,
                        "%u: %s", ping->sent, losses[ping->loss]);

    pos.y += layout.menu_h;
    if (ping->answers == 0)
        _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, width,
                        "0 answers, %u lost", ping->lost);
    else
        _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, width,
                        "%u ok %u lost %lu-%lu ms", ping->answers, ping->lost,
                        (unsigned long)ping->minMs, (unsigned long)ping->maxMs);
}

void _ui_drawPing(void)
{
    static const char *const names[PING_ROWS] = { "To", "Pings", "Bytes", "" };
    struct dmrPingStatus ping;
    char value[VALUE_CHARS];
    point_t pos = layout.line1_pos;

    dmrNet_status(&ping);
    const char *note = (nt->note != NULL) ? nt->note : problem(ping.error);
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color((note != NULL) ? THEME_WARNING : THEME_TEXT),
                    _ui_lineWidth(), "%s", (note != NULL) ? note : "Ping");

    for (uint8_t row = 0; row < PING_ROWS; row++) {
        const char *name = names[row];
        value[0] = '\0';
        if (row == ROW_STATION)
            sniprintf(value, sizeof(value), "%s",
                      (nt->station[0] != '\0') ? nt->station : "DMR ID?");
        else if (row == ROW_COUNT)
            sniprintf(value, sizeof(value), "%u", counts[nt->count]);
        else if (row == ROW_SIZE)
            sniprintf(value, sizeof(value), "%u", sizes[nt->size]);
        else
            name = pinging(&ping) ? "Stop" : "Start (TX)";

        _ui_toolsRow(pos, nt->row == row, name, value);
        pos.y += layout.menu_h;
    }
    drawResults(&ping, pos);
}

/*
 * What a packet is, in words.
 */
static void describe(const struct dmrHeard *heard, char *buf, const size_t size)
{
    if (heard->protocol == PROTO_ICMP)
        sniprintf(buf, size, "%s",
                  (heard->type == DMR_ICMP_ECHO)       ? "ping" :
                  (heard->type == DMR_ICMP_ECHO_REPLY) ? "ping answer" :
                                                         "ICMP");
    else if (heard->protocol == PROTO_UDP)
        sniprintf(buf, size, "UDP port %u", heard->port);
    else if (heard->protocol == PROTO_TCP)
        sniprintf(buf, size, "TCP port %u", heard->port);
    else if (heard->protocol != 0)
        sniprintf(buf, size, "IP protocol %u", heard->protocol);
    else
        sniprintf(buf, size, "service %u", heard->sap);
}

void _ui_drawHeard(void)
{
    struct dmrHeard heard[DMR_NET_HEARD];
    const size_t count = dmrNet_heard(heard);
    const color_t color = theme_color(THEME_TEXT);
    point_t pos = { layout.line1_pos.x, layout.line1_pos.y };
    char what[VALUE_CHARS];

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color,
                    _ui_lineWidth(), "Packets heard");
    if (count == 0) {
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, "%s",
                  rtx_carriesIp(state.channel.mode) ? "Listening" :
                                                      problem(-ENOTSUP));
        return;
    }

    for (size_t i = 0; i < count; i++) {
        gfx_print(pos, HEARD_FONT, TEXT_ALIGN_LEFT, theme_color(THEME_ACCENT),
                  "%lu > %s%lu", (unsigned long)heard[i].src,
                  heard[i].group ? "TG " : "", (unsigned long)heard[i].dst);
        pos.y += HEARD_LINE;
        describe(&heard[i], what, sizeof(what));
        gfx_print(pos, HEARD_FONT, TEXT_ALIGN_LEFT, color, "  %s, %u B", what,
                  heard[i].len);
        pos.y += HEARD_LINE;
    }
}

#ifdef CONFIG_NET_SERVICES
static const char *remoteProblem(const int error)
{
    switch (error) {
        case -ETIMEDOUT:
            return "No answer";
        case -EACCES:
            return "Wrong password";
        case -EAGAIN:
            return "Refused: wait";
        case -ESTALE:
            return "Ask again";
        case -EOPNOTSUPP:
            return "It tells no more";
        case -ENODATA:
            return "Set net password";
        default:
            return problem(error);
    }
}

static void remoteEnter(void)
{
    if (nt->row == REMOTE_ROW_SHOW)
        nt->all = !nt->all;
    else if (nt->row == REMOTE_ROW_ANSWER)
        _ui_settingsListChange(SETTING_REMOTE_STATUS, true);
    else
        nt->note = remoteProblem(remoteStatus_ask(
            dmrNet_station(nt->station), nt->all, (uint32_t)getTick()));
}

bool _ui_remoteKey(const kbd_msg_t msg)
{
    const size_t len = strlen(nt->station);
    const bool typing = (nt->row == REMOTE_ROW_STATION);

    if (msg.keys != 0)
        nt->note = NULL;
    if ((msg.keys & KEY_ESC) != 0) {
        if (msg.long_press || !typing || (len == 0))
            return false;
        nt->station[len - 1] = '\0';
        return true;
    }
    if (msg.long_press)
        return true;

    if ((msg.keys & (KEY_UP | KNOB_LEFT)) != 0)
        nt->row = (nt->row + REMOTE_ROWS - 1) % REMOTE_ROWS;
    else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0)
        nt->row = (nt->row + 1) % REMOTE_ROWS;
    else if ((msg.keys & KEY_ENTER) != 0)
        remoteEnter();
    else if (typing && input_isCharPressed(msg))
        typeStation(msg);

    return true;
}

/*
 * What the other radio said, in three small lines.
 */
static void drawAnswer(const struct remoteAnswer *a, point_t pos)
{
    const color_t color = theme_color(THEME_ACCENT);
    const gps_t *gps = &last_state.gps_data;
    char far[16] = "";

    if (a->state == REMOTE_WAITING)
        gfx_print(pos, HEARD_FONT, TEXT_ALIGN_LEFT, color, "Channel busy?");
    else if (a->state == REMOTE_SENT)
        gfx_print(pos, HEARD_FONT, TEXT_ALIGN_LEFT, color, "Asked");
    if (a->hasStatus == false)
        return;
    if (a->state == REMOTE_DONE)
        gfx_print(pos, HEARD_FONT, TEXT_ALIGN_LEFT, color,
                  "%s, on for %lu:%02lu h", chtext_modeName(a->mode),
                  (unsigned long)(a->uptime / 3600),
                  (unsigned long)((a->uptime / 60) % 60));
    if (a->hasDetails == false)
        return;

    if (a->hasPosition && gps_hasPosition(gps)) {
        const uint32_t m = gps_distance(gps->latitude, gps->longitude,
                                        a->latitude, a->longitude);
        sniprintf(far, sizeof(far), ", %lu.%lu km", (unsigned long)(m / 1000),
                  (unsigned long)((m % 1000) / 100));
    }
    pos.y += HEARD_LINE;
    gfx_print(pos, HEARD_FONT, TEXT_ALIGN_LEFT, color, "%u.%02u V, %u %%%s",
              a->battery / 1000, (a->battery % 1000) / 10, a->percent, far);
    pos.y += HEARD_LINE;
    if (a->hasPosition == false) {
        gfx_print(pos, HEARD_FONT, TEXT_ALIGN_LEFT, color, "No position");
        return;
    }
    gfx_print(pos, HEARD_FONT, TEXT_ALIGN_LEFT, color,
              "%s%ld.%05ld %s%ld.%05ld", (a->latitude < 0) ? "-" : "",
              labs((long)a->latitude) / 1000000,
              (labs((long)a->latitude) % 1000000) / 10,
              (a->longitude < 0) ? "-" : "", labs((long)a->longitude) / 1000000,
              (labs((long)a->longitude) % 1000000) / 10);
}

void _ui_drawRemote(void)
{
    static const char *const names[REMOTE_ROWS] = { "To", "Show", "Start (TX)",
                                                    "Answer" };
    struct remoteAnswer answer;
    char value[VALUE_CHARS];
    point_t pos = layout.line1_pos;

    remoteStatus_get(&answer);
    const char *note = (nt->note != NULL) ? nt->note :
                                            remoteProblem(answer.error);
    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color((note != NULL) ? THEME_WARNING : THEME_TEXT),
                    _ui_lineWidth(), "%s",
                    (note != NULL) ? note : "Status by radio");

    for (uint8_t row = 0; row < REMOTE_ROWS; row++) {
        value[0] = '\0';
        if (row == REMOTE_ROW_STATION)
            sniprintf(value, sizeof(value), "%s",
                      (nt->station[0] != '\0') ? nt->station : "DMR ID?");
        else if (row == REMOTE_ROW_SHOW)
            sniprintf(value, sizeof(value), "%s", nt->all ? "All" : "Status");
        else if (row == REMOTE_ROW_ANSWER)
            _ui_settingsListValue(value, sizeof(value), SETTING_REMOTE_STATUS);

        _ui_toolsRow(pos, nt->row == row, names[row], value);
        pos.y += layout.menu_h;
    }
    drawAnswer(&answer, pos);
}

uint8_t _ui_netOverviewRows(void)
{
    char name[NET_OVERVIEW_TEXT];
    char value[NET_OVERVIEW_TEXT];
    uint8_t rows = 0;

    while (netOverview_row(rows, name, value) == 0)
        rows++;

    return rows;
}

void _ui_drawNetOverview(const uint8_t selected)
{
    const uint8_t rows = _ui_menuRows();
    const uint8_t first = (selected >= rows) ? (selected - rows + 1) : 0;
    char name[NET_OVERVIEW_TEXT];
    char value[NET_OVERVIEW_TEXT];
    point_t pos = layout.line1_pos;

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "All addresses");
    for (uint8_t i = 0; i < rows; i++) {
        if (netOverview_row(first + i, name, value) != 0)
            break;
        _ui_toolsRow(pos, (first + i) == selected, name, value);
        pos.y += layout.menu_h;
    }
}
#endif

#endif // CONFIG_NET_TOOLS
