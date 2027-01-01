/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/http_pages.h"
#include "core/converter.h"
#include "core/channel_text.h"
#include "core/eventlog.h"
#include "core/fs.h"
#include "core/gps.h"
#include "core/http_rows.h"
#include "core/http_script.h"
#include "core/memory_profiling.h"
#include "core/msg_contacts.h"
#include "core/net_action.h"
#include "core/net_board.h"
#include "core/net_guard.h"
#include "core/rec_file.h"
#include "core/script_cmd.h"
#include "core/script_run.h"
#include "core/settings_help.h"
#include "core/settings_table.h"
#include "core/sstv_file.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define HZ_PER_MHZ 1000000U
#define STEP_HZ 10U ///< Frequencies have five decimals.
#define MICRO 1000000
#define MS_PER_S 1000
#define S_PER_MINUTE 60U
#define MINUTES_PER_DAY 1440U
#define MINUTES_PER_HOUR 60U
#define TENTHS 10
#define VALUE_SIZE 100    ///< Of a value in a form, with the NUL.
#define COMMAND_SIZE 12   ///< Name of a command.
#define CHOICES_MAX 120   ///< Longer lists of choices are left out.

/// Rows of the status page before the links to the others.
enum statusRow {
    STATUS_RADIO = 0,
    STATUS_DETAILS,
    STATUS_POSITION,
    STATUS_LINKS,
};

/*
 * Common to several pages
 */

void httpRow_frequency(struct httpText *t, const uint32_t hz)
{
    http_printf(t, "%lu.%05lu", (unsigned long)(hz / HZ_PER_MHZ),
                (unsigned long)((hz % HZ_PER_MHZ) / STEP_HZ));
}

void httpRow_micro(struct httpText *t, const int32_t value)
{
    const long size = labs((long)value);

    http_printf(t, "%s%ld.%06ld", (value < 0) ? "-" : "", size / MICRO,
                size % MICRO);
}

/*
 * A text of a field that may lack its NUL.
 */
void httpRow_field(struct httpText *t, const char *text, const size_t size)
{
    char copy[CPS_STR_SIZE + 1];
    const size_t max = (size < CPS_STR_SIZE) ? size : CPS_STR_SIZE;
    const size_t len = strnlen(text, max);

    memcpy(copy, text, len);
    copy[len] = '\0';
    http_putEscaped(t, copy);
}

void httpRow_age(struct httpText *t, const uint32_t ms)
{
    const uint32_t seconds = ms / MS_PER_S;

    if (seconds < (2 * S_PER_MINUTE))
        http_printf(t, "%lu s ago", (unsigned long)seconds);
    else
        http_printf(t, "%lu min ago", (unsigned long)(seconds / S_PER_MINUTE));
}

int httpRow_query(const struct httpPage *page, const char *name, char *out,
                  const size_t size)
{
    return http_formValue(page->query, strlen(page->query), name, out, size);
}

void httpRow_minutes(struct httpText *t, const uint32_t minutes)
{
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;

    if (minutes == 0) {
        http_put(t, "-");
        return;
    }

    sms_history_date(minutes, &year, &month, &day, &hour, &minute);
    http_printf(t, "%u-%02u-%02u %02u:%02u", year, month, day, hour, minute);
}

bool httpPages_allowed(const uint8_t item)
{
    return (item == NET_PAGE_NUM)
        || settings_netPage(&state.settings, item);
}

static bool showsDetails(const struct httpPage *page)
{
    return httpPages_allowed(NET_PAGE_DETAILS) && page->full;
}

/*
 * The position is private: never without a password.
 */
bool httpRow_showsPosition(const struct httpPage *page)
{
    return httpPages_allowed(NET_PAGE_POSITION) && page->full
        && (state.settings.netPassword[0] != '\0');
}

void httpRow_form(const struct httpPage *page, struct httpText *t)
{
    http_printf(t,
                "<form method=\"post\" action=\"/radio/%s\">"
                "<input type=\"hidden\" name=\"t\" value=\"%s\">",
                page->route->path, page->token);
}

/*
 * Status
 */

static uint32_t uptime(void)
{
    return (uint32_t)(getTick() / MS_PER_S);
}

static void putRadio(struct httpText *t)
{
    const datetime_t clock = state.time;

    http_put(t, "<p>");
    http_putEscaped(t, chtext_modeName(state.channel.mode));
    http_put(t, " <b>");
    httpRow_frequency(t, state.channel.rx_frequency);
    http_put(t, "</b> MHz, TX ");
    httpRow_frequency(t, state.channel.tx_frequency);
    if (converter_active(&state.settings)) {
        char shown[CONVERTER_TEXT_SIZE];
        converter_format(shown, sizeof(shown),
                         converter_shown(&state.settings,
                                         state.channel.rx_frequency));
        http_printf(t, "<br>Through the converter %s MHz", shown);
    }
    const uint32_t up = uptime() / S_PER_MINUTE;
    http_printf(t,
                "<br>%d dBm%s<br>20%02u-%02d-%02d %02d:%02d UTC, up "
                "%lu d %02lu:%02lu",
                (int)rtx_getRssi(),
                rtx_isTransmitting() ? ", transmitting" : "",
                clock.year % 100U, clock.month, clock.date, clock.hour,
                clock.minute, (unsigned long)(up / MINUTES_PER_DAY),
                (unsigned long)((up % MINUTES_PER_DAY) / MINUTES_PER_HOUR),
                (unsigned long)(up % MINUTES_PER_HOUR));
}

static void putDetails(struct httpText *t)
{
    http_printf(t, "<p>Battery %u mV, %u %%<br>%u of %u bytes of heap free",
                state.v_bat, state.charge, getCurrentFreeHeap(), getHeapSize());
#ifdef CONFIG_GPS
    const gps_t *gps = &state.gps_data;
    if (state.settings.gps_enabled == false)
        http_put(t, "<br>GPS off");
    else
        http_printf(t, "<br>GPS %s, %u satellites",
                    gps_hasPosition(gps) ? "on" : "searching",
                    gps->satellites_tracked);
#endif
}

static void putPosition(struct httpText *t)
{
    const gps_t *gps = &state.gps_data;

    if (gps_hasPosition(gps) == false) {
        http_put(t, "<p>No GPS position");
        return;
    }

    http_put(t, "<p>Position ");
    httpRow_micro(t, gps->latitude);
    http_put(t, " ");
    httpRow_micro(t, gps->longitude);
    http_printf(t, ", %d m, %u km/h", gps->altitude, gps->speed);
}

static bool statusRow(struct httpPage *page, const uint32_t index,
                      struct httpText *t);

static bool jsonRow(struct httpPage *page, const uint32_t index,
                    struct httpText *t)
{
    const gps_t *gps = &state.gps_data;

    switch (index) {
        case STATUS_RADIO:
            http_put(t, "{\"mode\":\"");
            http_putJson(t, chtext_modeName(state.channel.mode));
            http_printf(t,
                        "\",\"rx_hz\":%lu,\"tx_hz\":%lu,\"rssi_dbm\":%d,"
                        "\"transmitting\":%s,\"uptime_s\":%lu",
                        (unsigned long)state.channel.rx_frequency,
                        (unsigned long)state.channel.tx_frequency,
                        (int)rtx_getRssi(),
                        rtx_isTransmitting() ? "true" : "false",
                        (unsigned long)uptime());
            return true;
        case STATUS_DETAILS:
            if (showsDetails(page))
                http_printf(t,
                            ",\"battery_mv\":%u,\"battery_percent\":%u,"
                            "\"heap_free\":%u,\"heap_size\":%u",
                            state.v_bat, state.charge, getCurrentFreeHeap(),
                            getHeapSize());
            return true;
        case STATUS_POSITION:
            if (httpRow_showsPosition(page) && gps_hasPosition(gps)) {
                http_put(t, ",\"latitude\":");
                httpRow_micro(t, gps->latitude);
                http_put(t, ",\"longitude\":");
                httpRow_micro(t, gps->longitude);
                http_printf(t, ",\"altitude_m\":%d", gps->altitude);
            }
            http_put(t, "}\n");
            return true;
        default:
            return false;
    }
}

/*
 * Lists
 */

static bool messageRow(struct httpPage *page, const uint32_t index,
                       struct httpText *t)
{
    struct sms_history_entry entry;
    size_t count = 0;

    // cursor: slot to read next; number: of the message before
    if ((index == 0) || (page->number == 0)) {
        struct sms_history_span span;
        if ((sms_history_default_span(&span) < 0) || (index >= span.count))
            return false;
        page->cursor = (span.newest + SMS_HISTORY_CAPACITY - index)
                     % SMS_HISTORY_CAPACITY;
        page->number = UINT32_MAX;
    }

    if ((sms_history_default_read_from(page->cursor, true, &entry, 1, &count)
         < 0)
        || (count == 0) || (entry.sequence >= page->number))
        return false;

    page->number = entry.sequence;
    page->cursor = (entry.slot + SMS_HISTORY_CAPACITY - 1)
                 % SMS_HISTORY_CAPACITY;

    const char *mode = msgContacts_modeName(entry.transport);
    http_put(t, "<tr><td>");
    httpRow_minutes(t, entry.minutes);
    http_printf(t, "<td>%s<td>%s ",
                (entry.flags & SMS_HISTORY_SENT) ? "sent" : "received",
                (mode != NULL) ? mode : "");
    if (entry.source_call[0] != '\0')
        httpRow_field(t, entry.source_call, sizeof(entry.source_call));
    else
        http_printf(t, "%lu", (unsigned long)entry.source);
    http_put(t, " to ");
    if (entry.destination_call[0] != '\0')
        httpRow_field(t, entry.destination_call, sizeof(entry.destination_call));
    else
        http_printf(t, "%lu", (unsigned long)entry.destination);
    http_put(t, "<td>");
    entry.text[sizeof(entry.text) - 1] = '\0';
    http_putEscaped(t, entry.text);
    return true;
}

static void putEvent(const struct eventRecord *rec, struct httpText *t)
{
    static const char *const kinds[] = { "", "sent", "received", "message",
                                       "crash" };
    const uint32_t time = rec->time;

    http_put(t, "<tr><td>");
    if (time == 0)
        http_put(t, "-");
    else
        http_printf(t, "20%02u-%02u-%02u %02u:%02u:%02u",
                    (unsigned)(time >> 26), (unsigned)((time >> 22) & 0x0F),
                    (unsigned)((time >> 17) & 0x1F),
                    (unsigned)((time >> 12) & 0x1F),
                    (unsigned)((time >> 6) & 0x3F), (unsigned)(time & 0x3F));
    http_printf(t, "<td>%s<td>%s<td>",
                (rec->kind < ARRAY_SIZE(kinds)) ? kinds[rec->kind] : "",
                chtext_modeName(rec->mode));
    httpRow_frequency(t, rec->frequency & ~EVENTLOG_CONVERTER);
    if (rec->frequency & EVENTLOG_CONVERTER)
        http_put(t, " + offset");
    http_printf(t, "<td>%u.%u s<td>", rec->duration / TENTHS,
                rec->duration % TENTHS);
    if (rec->kind == EVENT_RX)
        http_printf(t, "%d dBm", rec->level);
    http_put(t, "<td>");
    httpRow_field(t, rec->src, sizeof(rec->src));
    http_put(t, "<td>");
    httpRow_field(t, rec->dst, sizeof(rec->dst));
}

static bool logRow(struct httpPage *page, const uint32_t index,
                   struct httpText *t)
{
    struct eventRecord rec;

    (void)page;
    if (eventlog_read(index, &rec, 1) == 0)
        return false;
    putEvent(&rec, t);
    return true;
}

static bool callRow(struct httpPage *page, const uint32_t index,
                    struct httpText *t)
{
    struct eventRecord recs[EVENTLOG_HEARD_MAX];

    (void)page;
    if (index >= eventlog_lastHeard(recs, EVENTLOG_HEARD_MAX))
        return false;
    putEvent(&recs[index], t);
    return true;
}

static bool contactRow(struct httpPage *page, const uint32_t index,
                       struct httpText *t)
{
    contact_t contact;

    (void)page;
    if (index == 0)
        http_put(t, "<tr><td><a href=\"/radio/contacts.csv\">"
                    "Contacts of the messages</a>");
    pthread_mutex_lock(&state_mutex);
    const int ret = (index <= UINT16_MAX) ? cps_readContact(&contact, index) :
                                            -1;
    pthread_mutex_unlock(&state_mutex);
    if (ret != 0)
        return index == 0;

    http_put(t, "<tr><td>");
    httpRow_field(t, contact.name, sizeof(contact.name));
    http_printf(t, "<td>%s<td>", chtext_modeName(contact.mode));
    if (rtx_isDmrMode(contact.mode))
        http_printf(t, "%lu", (unsigned long)contact.info.dmr.id);
    return true;
}

static bool channelRow(struct httpPage *page, const uint32_t index,
                       struct httpText *t)
{
    channel_t channel;

    (void)page;
    pthread_mutex_lock(&state_mutex);
    const int ret = (index <= UINT16_MAX) ? cps_readChannel(&channel, index) :
                                            -1;
    pthread_mutex_unlock(&state_mutex);
    if (ret != 0)
        return false;

    http_printf(t, "<tr><td>%lu<td>", (unsigned long)index + 1);
    httpRow_field(t, channel.name, sizeof(channel.name));
    http_printf(t, "<td>%s<td>", chtext_modeName(channel.mode));
    httpRow_frequency(t, channel.rx_frequency);
    http_put(t, "<td>");
    httpRow_frequency(t, channel.tx_frequency);
    return true;
}

static bool scriptRow(struct httpPage *page, const uint32_t index,
                      struct httpText *t)
{
    struct scriptInfo info;

    (void)page;
    if (index == 0)
        http_put(t, "<tr><td><a href=\"log/\">Logs</a>");
    if (script_list(index, &info) != 0)
        return index == 0;

    http_put(t, "<tr><td><a href=\"");
    http_putUrl(t, info.name);
    http_put(t, SCRIPT_SUFFIX "\">");
    http_putEscaped(t, info.name);
    http_printf(t, "</a><td>%s<td>%s", info.running ? "running" : "",
                info.autostart ? "starts at power-on" : "");
    return true;
}

/*
 * A directory. Links are relative, so they do not depend on the page's
 * root; what the network does not get is not listed.
 */
static bool fileRow(struct httpPage *page, const uint32_t index,
                    struct httpText *t)
{
    char path[FS_PATH_MAX + FS_NAME_MAX + 2];
    struct fsInfo info;
    struct fsDir *dir;

    if (fs_dirOpen(&dir, page->path) < 0)
        return false;
    int ret = 1;
    for (uint32_t i = 0; (i <= index) && (ret == 1); i++)
        ret = fs_dirRead(dir, &info);
    fs_dirClose(dir);
    if (ret != 1)
        return false;

    const size_t len = strlen(page->path);
    memcpy(path, page->path, len);
    size_t end = len;
    if (path[end - 1] != '/')
        path[end++] = '/';
    strcpy(path + end, info.name);
    if (netGuard_pathOk(path) == false)
        return true;

    const char *slash = (info.type == FS_TYPE_DIR) ? "/" : "";
    http_put(t, "<tr><td><a href=\"./");
    http_putUrl(t, info.name);
    http_printf(t, "%s\">", slash);
    http_putEscaped(t, info.name);
    http_printf(t, "%s</a><td>", slash);
    if (info.type == FS_TYPE_FILE)
        http_printf(t, "%lu", (unsigned long)info.size);
    if ((info.type == FS_TYPE_FILE) && (info.size <= HTTP_EDIT_TEXT)
        && httpEdit_allowed(page)) {
        http_put(t, "<td><a href=\"/radio/edit?p=");
        http_putUrl(t, path);
        http_put(t, "\">edit</a>");
    }
    return true;
}

/*
 * The pictures, newest first: their names begin with a number, and the file
 * system sorts them.
 */
static bool pictureRow(struct httpPage *page, const uint32_t index,
                       struct httpText *t)
{
    struct fsInfo info;
    struct fsDir *dir;

    // number: files there are
    if (page->number == 0) {
        if (fs_dirOpen(&dir, page->path) < 0)
            return false;
        while (fs_dirRead(dir, &info) == 1)
            page->number++;
        fs_dirClose(dir);
    }
    if ((index >= page->number)
        || (fileRow(page, page->number - 1 - index, t) == false))
        return false;
    if (page->air)
        return true;

    if (fs_dirOpen(&dir, page->path) < 0)
        return true;
    int ret = 1;
    for (uint32_t i = 0; (i < (page->number - index)) && (ret == 1); i++)
        ret = fs_dirRead(dir, &info);
    fs_dirClose(dir);
    const char *type = strrchr(info.name, '.');
    if ((ret == 1) && (type != NULL) && (strcasecmp(type, ".bmp") == 0)) {
        http_put(t, "<tr><td colspan=\"2\"><img loading=\"lazy\" alt=\"\" "
                    "width=\"320\" src=\"./");
        http_putUrl(t, info.name);
        http_put(t, "\">");
    }
    return true;
}

/*
 * The user's own pages, those that lead somewhere.
 */
static bool ownRow(struct httpPage *page, const uint32_t index,
                   struct httpText *t)
{
    struct fsInfo info;
    struct fsDir *dir;

    (void)page;
    if (fs_dirOpen(&dir, HTTP_ROOT) < 0)
        return false;
    int ret = 1;
    for (uint32_t i = 0; (i <= index) && (ret == 1); i++)
        ret = fs_dirRead(dir, &info);
    fs_dirClose(dir);
    if (ret != 1)
        return false;

    const char *type = strrchr(info.name, '.');
    if ((type != NULL) && (strcasecmp(type, SCRIPT_SUFFIX) == 0)
        && (httpPages_allowed(NET_PAGE_RUN) == false))
        return true;

    const char *slash = (info.type == FS_TYPE_DIR) ? "/" : "";
    http_put(t, "<tr><td><a href=\"/");
    http_putUrl(t, info.name);
    http_printf(t, "%s\">", slash);
    http_putEscaped(t, info.name);
    http_printf(t, "%s</a>", slash);
    return true;
}

/*
 * Configuration: a small form for each command and each setting.
 */

static void putCommandForm(const struct httpPage *page, const char *command,
                           const char *label, struct httpText *t)
{
    httpRow_form(page, t);
    http_printf(t,
                "<input type=\"hidden\" name=\"c\" value=\"%s\">%s "
                "<input name=\"v\" value=\"",
                command, label);
}

static void endForm(struct httpText *t)
{
    http_put(t, "\"> <button>Set</button></form>");
}

static void radioForm(const struct httpPage *page, const uint32_t index,
                      struct httpText *t)
{
    switch (index) {
        case 0:
            putCommandForm(page, "freq", "RX and TX, MHz", t);
            httpRow_frequency(t, state.channel.rx_frequency);
            http_put(t, "\"> <input name=\"w\" value=\"");
            httpRow_frequency(t, state.channel.tx_frequency);
            break;
        case 1:
            putCommandForm(page, "mode", "Mode", t);
            http_putEscaped(t, scriptCmd_modeName(state.channel.mode));
            break;
        case 2:
            putCommandForm(page, "bandwidth", "Bandwidth, 12.5 or 25 kHz", t);
            http_put(t, (state.channel.bandwidth == BW_25) ? "25" : "12.5");
            break;
        case 3:
            putCommandForm(page, "squelch", "Squelch, dBm", t);
            http_printf(t, "%d", state.settings.sqlDbm);
            break;
        default:
            putCommandForm(page, "channel", "Channel of the memory", t);
            http_printf(t, "%u", state.channel_index + 1);
            break;
    }
    endForm(t);
}

#define RADIO_FORMS 5

/*
 * The names of the values of a setting. Apart, so that its buffer is not on
 * the stack below the printf of configRow().
 */
static void __attribute__((noinline)) putChoices(struct httpText *t,
                                                 const uint16_t id)
{
    char choices[CHOICES_MAX + 1];

    settings_help(id, HELP_CHOICES, choices, sizeof(choices));
    http_putEscaped(t, choices);
}

static bool configRow(struct httpPage *page, const uint32_t index,
                      struct httpText *t)
{
    if (page->changes == false) {
        if (index == 0)
            http_put(t, "<p>Changes are off: on the radio, USB Network &#62; "
                        "Page may change.");
        return index == 0;
    }
    if (index < RADIO_FORMS) {
        radioForm(page, index, t);
        return true;
    }

    const uint16_t id = index - RADIO_FORMS;
    if (id >= SETTING_COUNT)
        return false;
    if (netGuard_settingWritable(id) == false)
        return true;

    const struct settingInfo *info = settings_info(id);
    const size_t len = settings_help(id, HELP_CHOICES, NULL, 0);
    int64_t value = 0;
    httpRow_form(page, t);
    http_printf(t,
                "<input type=\"hidden\" name=\"c\" value=\"config\">"
                "<input type=\"hidden\" name=\"s\" value=\"%s\">%s "
                "<input name=\"v\" value=\"",
                info->name, info->name);
    if (settings_getNumber(&state.settings, id, &value) == 0)
        http_printf(t, "%ld", (long)value);
    else
        httpRow_field(t, (const char *)settings_getData(&state.settings, id),
                 info->max);
    http_put(t, "\"> <button>Set</button> ");
    if ((len > 0) && (len <= CHOICES_MAX)) {
        http_printf(t, "from %ld: ", (long)info->min);
        putChoices(t, id);
    }
    http_put(t, "</form>");
    return true;
}

/*
 * The arguments of "config": set NAME=VALUE.
 */
static int settingArgs(const char *form, const size_t len, char *args)
{
    static const char set[] = "set";
    char *name = args + sizeof(set);

    memcpy(args, set, sizeof(set));
    const int nameLen = http_formValue(form, len, "s", name, VALUE_SIZE);
    if ((nameLen <= 0) || (strchr(name, '=') != NULL))
        return -EINVAL;

    name[nameLen] = '=';
    const int ret = http_formValue(form, len, "v", name + nameLen + 1,
                                   VALUE_SIZE);
    return (ret < 0) ? -EINVAL : 2;
}

/*
 * The arguments of the other commands: the values v and w, w at will.
 */
static int commandArgs(const char *form, const size_t len, char *args)
{
    const int first = http_formValue(form, len, "v", args, VALUE_SIZE);
    if (first <= 0)
        return -EINVAL;

    const int second = http_formValue(form, len, "w", args + first + 1,
                                      VALUE_SIZE);
    if (second == -EINVAL)
        return -EINVAL;

    return (second > 0) ? 2 : 1;
}

/*
 * A form of the configuration: c, a command of the scripts, and its values;
 * for "config" s is the setting.
 */
static int postConfig(const char *form, const size_t len)
{
    static const char config[] = "config";
    char name[COMMAND_SIZE];
    char args[2 * (VALUE_SIZE + sizeof(config))];

    const int nameLen = http_formValue(form, len, "c", name, sizeof(name));
    const int cmd = (nameLen > 0) ? scriptCmd_find(name, nameLen) : -EINVAL;
    if (cmd < 0)
        return -EINVAL;

    const int argc = (strcmp(name, config) == 0) ?
                         settingArgs(form, len, args) :
                         commandArgs(form, len, args);
    if (argc < 0)
        return argc;
    if (scriptCmd_countOk(cmd, argc) == false)
        return -EINVAL;

    return netAction_run(cmd, args, argc);
}

int httpPages_post(const struct httpPage *page, const char *form,
                   const size_t len)
{
    switch (page->route->item) {
        case NET_PAGE_CHAT:
            return httpGuests_postLine(page, form, len);
        case NET_PAGE_BOARD:
            return httpGuests_postNote(page, form, len);
        case NET_PAGE_FILES:
            return httpEdit_post(page, form, len);
        default:
            return postConfig(form, len);
    }
}

void httpPages_run(const uint32_t now)
{
    httpSignal_run(now);
    httpSatellites_run(now);
    httpAbout_run(now);
    netBoard_run(now);
}

void httpPages_close(void)
{
    httpSignal_close();
    httpSatellites_close();
    // What waits is written later then, or lost with the power
    if (rtx_isTransmitting() == false) {
        httpAbout_close();
        netBoard_flush();
    }
}

/*
 * The table of the pages
 */

static const struct httpRoute routes[] = {
    { .path = "", .title = NULL, .row = statusRow, .item = NET_PAGE_NUM,
      .script = HTTP_SCRIPT_LIVE },
    { .path = "chat", .title = "Chat", .row = httpGuests_chatRow,
      .item = NET_PAGE_CHAT, .posts = true, .guests = true, .ownQuery = true,
      .script = HTTP_SCRIPT_CHAT },
    { .path = "chat.txt", .row = httpGuests_linesRow, .item = NET_PAGE_CHAT,
      .isText = true, .posts = true, .guests = true, .ownQuery = true },
    { .path = "board", .title = "Message board", .row = httpGuests_boardRow,
      .item = NET_PAGE_BOARD, .isList = true, .posts = true, .guests = true },
    { .path = "messages", .title = "Messages", .row = messageRow,
      .item = NET_PAGE_MESSAGES, .isPrivate = true, .isTable = true },
    { .path = "calls", .title = "Last heard", .row = callRow,
      .item = NET_PAGE_CALLS, .isPrivate = true, .isTable = true,
      .script = HTTP_SCRIPT_LIVE },
    { .path = "aprs", .title = "APRS stations", .row = httpHeard_aprsRow,
      .item = NET_PAGE_APRS, .isPrivate = true, .isTable = true,
      .script = HTTP_SCRIPT_LIVE },
    { .path = "pager", .title = "Pager messages", .row = httpHeard_pagerRow,
      .item = NET_PAGE_POCSAG, .isPrivate = true, .isTable = true,
      .script = HTTP_SCRIPT_LIVE },
    { .path = "sensors", .title = "Sensors, remotes",
      .row = httpHeard_sensorRow, .item = NET_PAGE_SENSORS, .isPrivate = true,
      .isTable = true, .script = HTTP_SCRIPT_LIVE },
    { .path = "balloons", .title = "Weather balloons",
      .row = httpHeard_sondeRow, .item = NET_PAGE_SONDE, .isTable = true,
      .script = HTTP_SCRIPT_LIVE },
    { .path = "warnings", .title = "Weather warnings",
      .row = httpHeard_warningRow, .item = NET_PAGE_WARNINGS },
    { .path = "signal", .title = "Signal", .row = httpSignal_row,
      .item = NET_PAGE_SIGNAL, .script = HTTP_SCRIPT_LIVE },
    { .path = "satellites", .title = "Satellites", .row = httpSatellites_row,
      .item = NET_PAGE_SATELLITES, .isPrivate = true, .isTable = true,
      .script = HTTP_SCRIPT_LIVE },
    { .path = "log", .title = "Event log", .row = logRow, .item = NET_PAGE_LOG,
      .isPrivate = true, .isTable = true },
    { .path = "contacts", .title = "Contacts", .row = contactRow,
      .item = NET_PAGE_CONTACTS, .isPrivate = true, .isTable = true },
    { .path = "contacts.csv", .root = MSG_CONTACTS_FILE,
      .item = NET_PAGE_CONTACTS, .isPrivate = true },
    { .path = "channels", .title = "Channels", .row = channelRow,
      .item = NET_PAGE_CHANNELS, .isTable = true },
    { .path = "recordings/", .title = "Recordings", .root = REC_DIR,
      .row = fileRow, .item = NET_PAGE_RECORDINGS, .isPrivate = true,
      .isTable = true },
    { .path = "pictures/", .title = "SSTV pictures", .root = SSTV_FILE_DIR,
      .row = pictureRow, .item = NET_PAGE_PICTURES, .isPrivate = true,
      .isTable = true, .images = true },
    { .path = "own", .title = "Own pages", .row = ownRow, .item = NET_PAGE_WWW,
      .isTable = true },
    { .path = "scripts/", .title = "Scripts", .root = SCRIPT_DIR,
      .row = scriptRow, .item = NET_PAGE_SCRIPTS, .isPrivate = true,
      .isTable = true },
    { .path = "files/", .title = "All files", .root = "", .row = fileRow,
      .item = NET_PAGE_FILES, .isPrivate = true, .isTable = true },
    { .path = "edit", .title = "Edit a file", .row = httpEdit_row,
      .item = NET_PAGE_FILES, .isPrivate = true, .posts = true,
      .ownQuery = true, .edits = true },
    { .path = "games", .title = "Games", .row = httpAbout_gameRow,
      .item = NET_PAGE_GAMES, .script = HTTP_SCRIPT_GAME },
    { .path = "about", .title = "About", .row = httpAbout_row,
      .item = NET_PAGE_ABOUT },
    { .path = "config", .title = "Configuration", .row = configRow,
      .item = NET_PAGE_CONFIG, .isPrivate = true, .posts = true },
    { .path = "status.json", .title = "Status as JSON", .row = jsonRow,
      .item = NET_PAGE_NUM, .isJson = true },
};

/// The logs of the scripts: files like any other.
static const struct httpRoute scriptFiles = {
    .path = "scripts/", .title = "Scripts", .root = SCRIPT_DIR, .row = fileRow,
    .item = NET_PAGE_SCRIPTS, .isPrivate = true, .isTable = true,
};

bool httpPages_isPrivate(const uint8_t item)
{
    // Those that are no page of their own
    if ((item == NET_PAGE_POSITION) || (item == NET_PAGE_RUN))
        return true;

    for (size_t i = 0; i < ARRAY_SIZE(routes); i++) {
        if (routes[i].item == item)
            return routes[i].isPrivate;
    }

    return false;
}

const struct httpRoute *httpPages_status(void)
{
    return &routes[0];
}

const struct httpRoute *httpPages_find(const char *path)
{
    for (size_t i = 0; i < ARRAY_SIZE(routes); i++) {
        const size_t len = strlen(routes[i].path);

        if (strcmp(path, routes[i].path) == 0)
            return &routes[i];
        if ((len == 0) || (routes[i].path[len - 1] != '/')
            || (strncmp(path, routes[i].path, len) != 0))
            continue;
        return (routes[i].row == scriptRow) ? &scriptFiles : &routes[i];
    }

    return NULL;
}

/*
 * What is shown to whom asks now, then the links to the pages allowed.
 */
static bool statusRow(struct httpPage *page, const uint32_t index,
                      struct httpText *t)
{
    const bool password = (state.settings.netPassword[0] != '\0');

    if (index == STATUS_RADIO) {
        putRadio(t);
        return true;
    }
    if (index == STATUS_DETAILS) {
        if (showsDetails(page))
            putDetails(t);
        return true;
    }
    if (index == STATUS_POSITION) {
        if (httpRow_showsPosition(page))
            putPosition(t);
        http_put(t, "<p>");
        return true;
    }

    const size_t link = index - STATUS_LINKS;
    if (link < ARRAY_SIZE(routes)) {
        const struct httpRoute *route = &routes[link];
        if ((route->title != NULL) && httpPages_allowed(route->item)
            && (password || (route->isPrivate == false))
            && ((route->edits == false) || httpEdit_allowed(page)))
            http_printf(t, " <a href=\"/radio/%s\">%s</a>%s", route->path,
                        route->title, page->air ? "<br>" : "");
        return true;
    }
    if ((link == ARRAY_SIZE(routes)) && password && (page->full == false))
        http_put(t, " <a href=\"/radio/login\">Log in</a>");
    return link < ARRAY_SIZE(routes);
}
