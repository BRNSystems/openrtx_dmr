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

#define HZ_PER_MHZ 1000000U
#define STEP_HZ 10U ///< Frequencies have five decimals.
#define MICRO 1000000
#define MS_PER_S 1000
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

static void putFrequency(struct httpText *t, const uint32_t hz)
{
    http_printf(t, "%lu.%05lu", (unsigned long)(hz / HZ_PER_MHZ),
                (unsigned long)((hz % HZ_PER_MHZ) / STEP_HZ));
}

static void putMicro(struct httpText *t, const int32_t value)
{
    const long size = labs((long)value);

    http_printf(t, "%s%ld.%06ld", (value < 0) ? "-" : "", size / MICRO,
                size % MICRO);
}

/*
 * A text of a field that may lack its NUL.
 */
static void putField(struct httpText *t, const char *text, const size_t size)
{
    char copy[CPS_STR_SIZE + 1];
    const size_t max = (size < CPS_STR_SIZE) ? size : CPS_STR_SIZE;
    const size_t len = strnlen(text, max);

    memcpy(copy, text, len);
    copy[len] = '\0';
    http_putEscaped(t, copy);
}

static void putMinutes(struct httpText *t, const uint32_t minutes)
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
static bool showsPosition(const struct httpPage *page)
{
    return httpPages_allowed(NET_PAGE_POSITION) && page->full
        && (state.settings.netPassword[0] != '\0');
}

/*
 * The start of a form for a page, with the token.
 */
static void putForm(const struct httpPage *page, struct httpText *t)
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
    putFrequency(t, state.channel.rx_frequency);
    http_put(t, "</b> MHz, TX ");
    putFrequency(t, state.channel.tx_frequency);
    if (converter_active(&state.settings)) {
        char shown[CONVERTER_TEXT_SIZE];
        converter_format(shown, sizeof(shown),
                         converter_shown(&state.settings,
                                         state.channel.rx_frequency));
        http_printf(t, "<br>Through the converter %s MHz", shown);
    }
    http_printf(t, "<br>%d dBm%s<br>20%02u-%02d-%02d %02d:%02d UTC, up %lu s",
                (int)rtx_getRssi(), rtx_isTransmitting() ? ", transmitting" : "",
                clock.year % 100U, clock.month, clock.date, clock.hour,
                clock.minute, (unsigned long)uptime());
}

static void putDetails(struct httpText *t)
{
    http_printf(t, "<p>Battery %u mV, %u %%<br>%u of %u bytes of heap free",
                state.v_bat, state.charge, getCurrentFreeHeap(), getHeapSize());
}

static void putPosition(struct httpText *t)
{
    const gps_t *gps = &state.gps_data;

    if (gps_hasPosition(gps) == false) {
        http_put(t, "<p>No GPS position");
        return;
    }

    http_put(t, "<p>Position ");
    putMicro(t, gps->latitude);
    http_put(t, " ");
    putMicro(t, gps->longitude);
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
            if (showsPosition(page) && gps_hasPosition(gps)) {
                http_put(t, ",\"latitude\":");
                putMicro(t, gps->latitude);
                http_put(t, ",\"longitude\":");
                putMicro(t, gps->longitude);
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
    putMinutes(t, entry.minutes);
    http_printf(t, "<td>%s<td>%s ",
                (entry.flags & SMS_HISTORY_SENT) ? "sent" : "received",
                (mode != NULL) ? mode : "");
    if (entry.source_call[0] != '\0')
        putField(t, entry.source_call, sizeof(entry.source_call));
    else
        http_printf(t, "%lu", (unsigned long)entry.source);
    http_put(t, " to ");
    if (entry.destination_call[0] != '\0')
        putField(t, entry.destination_call, sizeof(entry.destination_call));
    else
        http_printf(t, "%lu", (unsigned long)entry.destination);
    http_put(t, "<td>");
    entry.text[sizeof(entry.text) - 1] = '\0';
    http_putEscaped(t, entry.text);
    return true;
}

static void putEvent(const struct eventRecord *rec, struct httpText *t)
{
    static const char *const kinds[] = { "", "sent", "received", "message" };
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
    putFrequency(t, rec->frequency & ~EVENTLOG_CONVERTER);
    if (rec->frequency & EVENTLOG_CONVERTER)
        http_put(t, " + offset");
    http_printf(t, "<td>%u.%u s<td>", rec->duration / TENTHS,
                rec->duration % TENTHS);
    if (rec->kind == EVENT_RX)
        http_printf(t, "%d dBm", rec->level);
    http_put(t, "<td>");
    putField(t, rec->src, sizeof(rec->src));
    http_put(t, "<td>");
    putField(t, rec->dst, sizeof(rec->dst));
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
    putField(t, contact.name, sizeof(contact.name));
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
    putField(t, channel.name, sizeof(channel.name));
    http_printf(t, "<td>%s<td>", chtext_modeName(channel.mode));
    putFrequency(t, channel.rx_frequency);
    http_put(t, "<td>");
    putFrequency(t, channel.tx_frequency);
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
    return true;
}

/*
 * Message board
 */

static bool boardRow(struct httpPage *page, const uint32_t index,
                     struct httpText *t)
{
    struct netNote note;

    if (index == 0) {
        if (page->changes == false)
            return true;
        putForm(page, t);
        http_put(t, "<input name=\"name\" maxlength=\"16\" placeholder=\"Name\">"
                    " <input name=\"text\" maxlength=\"100\" size=\"50\" "
                    "placeholder=\"Text\"> <button>Write</button></form>");
        return true;
    }

    // cursor: the newest note of this page and those after it
    if (page->cursor == 0)
        page->cursor = netBoard_newest() + 1;
    if ((page->cursor <= index) || (index > NET_BOARD_NOTES)
        || (netBoard_read(page->cursor - index, &note) < 0))
        return false;
    // A deleted one
    if (note.text[0] == '\0')
        return true;

    http_put(t, "<p><b>");
    http_putEscaped(t, note.name);
    http_put(t, "</b> ");
    putMinutes(t, note.minutes);
    http_put(t, "<br>");
    http_putEscaped(t, note.text);
    return true;
}

static int postNote(const char *form, const size_t len, const uint32_t now)
{
    const datetime_t clock = state.time;
    struct netNote note;

    memset(&note, 0x00, sizeof(note));
    const int name = http_formValue(form, len, "name", note.name,
                                    sizeof(note.name));
    const int text = http_formValue(form, len, "text", note.text,
                                    sizeof(note.text));
    if ((name == -EINVAL) || (text < 0))
        return -EINVAL;

    note.minutes = sms_history_minutes(2000 + clock.year, clock.month,
                                       clock.date, clock.hour, clock.minute);
    note.flags = NET_NOTE_OWNER;
    http_clean(note.name, sizeof(note.name) - 1);
    http_clean(note.text, sizeof(note.text) - 1);
    return netBoard_add(&note, now);
}

/*
 * Configuration: a small form for each command and each setting.
 */

static void putCommandForm(const struct httpPage *page, const char *command,
                           const char *label, struct httpText *t)
{
    putForm(page, t);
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
            putFrequency(t, state.channel.rx_frequency);
            http_put(t, "\"> <input name=\"w\" value=\"");
            putFrequency(t, state.channel.tx_frequency);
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
    const struct settingHelp *help = settings_help(id);
    int64_t value = 0;
    putForm(page, t);
    http_printf(t,
                "<input type=\"hidden\" name=\"c\" value=\"config\">"
                "<input type=\"hidden\" name=\"s\" value=\"%s\">%s "
                "<input name=\"v\" value=\"",
                info->name, info->name);
    if (settings_getNumber(&state.settings, id, &value) == 0)
        http_printf(t, "%ld", (long)value);
    else
        putField(t, (const char *)settings_getData(&state.settings, id),
                 info->max);
    http_put(t, "\"> <button>Set</button> ");
    if ((help->choices != NULL) && (strlen(help->choices) <= CHOICES_MAX)) {
        http_printf(t, "from %ld: ", (long)info->min);
        http_putEscaped(t, help->choices);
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

int httpPages_post(const struct httpRoute *route, const char *form,
                   const size_t len, const uint32_t now)
{
    return (route->item == NET_PAGE_BOARD) ? postNote(form, len, now) :
                                             postConfig(form, len);
}

/*
 * The table of the pages
 */

static const struct httpRoute routes[] = {
    { .path = "", .title = NULL, .row = statusRow, .item = NET_PAGE_NUM },
    { .path = "status.json", .title = "Status as JSON", .row = jsonRow,
      .item = NET_PAGE_NUM, .isJson = true },
    { .path = "messages", .title = "Messages", .row = messageRow,
      .item = NET_PAGE_MESSAGES, .isPrivate = true, .isTable = true },
    { .path = "calls", .title = "Last heard", .row = callRow,
      .item = NET_PAGE_CALLS, .isPrivate = true, .isTable = true },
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
      .row = fileRow, .item = NET_PAGE_PICTURES, .isPrivate = true,
      .isTable = true },
    { .path = "scripts/", .title = "Scripts", .root = SCRIPT_DIR,
      .row = scriptRow, .item = NET_PAGE_SCRIPTS, .isPrivate = true,
      .isTable = true },
    { .path = "files/", .title = "All files", .root = "", .row = fileRow,
      .item = NET_PAGE_FILES, .isPrivate = true, .isTable = true },
    { .path = "board", .title = "Message board", .row = boardRow,
      .item = NET_PAGE_BOARD, .posts = true },
    { .path = "config", .title = "Configuration", .row = configRow,
      .item = NET_PAGE_CONFIG, .isPrivate = true, .posts = true },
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
        if (showsPosition(page))
            putPosition(t);
        return true;
    }

    const size_t link = index - STATUS_LINKS;
    if (link < ARRAY_SIZE(routes)) {
        const struct httpRoute *route = &routes[link];
        if ((route->title != NULL) && httpPages_allowed(route->item)
            && (password || (route->isPrivate == false)))
            http_printf(t, "<p><a href=\"/radio/%s\">%s</a>", route->path,
                        route->title);
        return true;
    }
    if ((link == ARRAY_SIZE(routes)) && password && (page->full == false))
        http_put(t, "<p><a href=\"/radio/login\">Log in</a>");
    return link < ARRAY_SIZE(routes);
}
