/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/script_run.h"
#include "core/event.h"
#include "core/fs.h"
#include "core/hostlink.h"
#include "core/hostlink_recorder.h"
#include "core/hostlink_xfer.h"
#include "core/log.h"
#include "core/recorder.h"
#include "core/scan.h"
#include "core/script_cmd.h"
#include "core/script_events.h"
#include "core/script_guard.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/ui.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PATH_SIZE 48      ///< Of a file of a script, NUL included.
#define EVENT_POLL_MS 20
#define AUTOSTART_MS 5000 ///< From boot to the scripts.
#define STABLE_MS 60000   ///< Running this long is no crash at start.
#define NOTICE_MS 5000
#define WATCH_MS 3000     ///< The PC still reads the output this long.
#define LOG_WAIT_MS 250   ///< Between two lines of a script.
#define LOG_MAX 16384     ///< Bytes of a log file before it is kept as .old.
#define PTT_REPEAT_MS 500
#define KEYS 4            ///< Keys waiting for the host link thread.
#define KEY_LONG (1UL << 31)
#define AUTOSTART_BYTES (SCRIPT_JOBS * 2 * SCRIPT_NAME_SIZE)
#define TIME_SIZE 24
#define MS_PER_S 1000
#define BEEP_HZ_MAX 4000
#define SIGNAL_MS_MAX 10000

/*
 * A place for a script. The log line outlives it until written.
 */
struct slot {
    struct scriptJob *job;       ///< NULL: free.
    char name[SCRIPT_NAME_SIZE];
    char line[SCRIPT_TEXT_SIZE]; ///< For the log.
    bool logging;                ///< line waits.
};

/*
 * What scripts need, allocated from the first to the last use. The host
 * link thread owns it and frees it; other threads take the mutex, and touch
 * only the fields after the slots.
 */
struct manager {
    struct scriptMachine machine;
    struct scriptWatch watch;
    struct slot slots[SCRIPT_JOBS];
    struct scriptRequest request; ///< The command being run.
    const struct slot *pttOf;     ///< The script holding the PTT.
    uint32_t lastPoll;
    uint32_t pttUntil;            ///< Of ptt.
    uint32_t pttNext;             ///< When to hold it again.
    uint32_t watchUntil;
    bool ptt;
    bool watched; ///< The PC reads the output, until watchUntil.
    bool noticeUp;
    uint8_t keyCount;
    uint8_t viewers;    ///< script_open() calls.
    uint8_t ask;        ///< enum scriptAsk.
    uint8_t messages;   ///< Changes with message and states.
    uint8_t notices;    ///< Changes with notice.
    uint16_t beepHz;
    uint16_t beepMs;    ///< 0: no beep waits.
    uint32_t noticeUntil;
    uint32_t outputEnd; ///< Bytes written to output so far.
    uint32_t keys[KEYS];
    char askName[SCRIPT_NAME_SIZE];
    char message[SCRIPT_MESSAGE_SIZE];
    char notice[SCRIPT_TEXT_SIZE];
    char output[SCRIPT_OUTPUT_SIZE];
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct manager *mgr;      ///< NULL while nothing needs it.
static struct scriptAirtime air; ///< Kept while no script runs.
static uint32_t stoppedAt;       ///< When the limits last ended a TX.
static uint32_t startAt;         ///< When they start at power-on.
static bool startWaits;          ///< Start at power-on is still to come.
static bool marked;              ///< SCRIPT_MARKER is there, of this boot.
static volatile bool crashed;    ///< SCRIPT_MARKER was there at boot.

static uint32_t ticks(void)
{
    return (uint32_t)getTick();
}

static bool passed(const uint32_t now, const uint32_t time)
{
    return (int32_t)(now - time) >= 0;
}

/*
 * Files
 */

static bool nameOk(const char *name)
{
    const size_t len = strlen(name);

    return (len > 0) && (len < SCRIPT_NAME_SIZE) && (name[0] != '.')
        && (strchr(name, '/') == NULL);
}

static void makePath(char *path, const char *dir, const char *name,
                     const char *suffix)
{
    sniprintf(path, PATH_SIZE, "%s/%s%s", dir, name, suffix);
}

static int readSource(void *ctx, void *buf, size_t len)
{
    return fs_read(ctx, buf, len);
}

static int compileFile(const char *name, struct scriptProgram **program,
                       struct scriptError *error)
{
    char path[PATH_SIZE];
    struct fsFile *file;

    *program = NULL;
    error->text = NULL;
    error->line = 0;
    if (nameOk(name) == false)
        return -EINVAL;

    makePath(path, SCRIPT_DIR, name, SCRIPT_SUFFIX);
    int ret = fs_open(&file, path, FS_O_READ);
    if (ret < 0)
        return ret;

    const struct scriptSource source = { .ctx = file, .read = readSource };
    ret = script_compile(&source, program, error);
    fs_close(file);
    return ret;
}

/*
 * The text of SCRIPT_AUTOSTART; "" without one.
 */
static void readAutostart(char *text)
{
    struct fsFile *file;
    int len = 0;

    if (fs_open(&file, SCRIPT_AUTOSTART, FS_O_READ) == 0) {
        len = fs_read(file, text, AUTOSTART_BYTES - 1);
        fs_close(file);
    }
    text[(len > 0) ? len : 0] = '\0';
}

/*
 * The next name of the autostart text: its length, 0 at the end.
 */
static size_t nextName(const char **text)
{
    const char *p = *text;

    while ((*p == '\n') || (*p == '\r') || (*p == ' '))
        p++;
    *text = p;

    return strcspn(p, "\r\n");
}

static const char *findName(const char *text, const char *name)
{
    const size_t want = strlen(name);
    size_t len;

    while ((len = nextName(&text)) > 0) {
        if ((len == want) && (memcmp(text, name, len) == 0))
            return text;
        text += len;
    }

    return NULL;
}

static int writeFile(const char *path, const char *text)
{
    struct fsFile *file;
    int ret = fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC);

    if (ret < 0)
        return ret;

    ret = fs_write(file, text, strlen(text));
    const int closed = fs_close(file);
    return (ret < 0) ? ret : closed;
}

int script_setAutostart(const char *name, const bool on)
{
    char text[AUTOSTART_BYTES + SCRIPT_NAME_SIZE + 1];

    if (nameOk(name) == false)
        return -EINVAL;

    readAutostart(text);
    char *found = (char *)findName(text, name);
    if ((found != NULL) == on)
        return 0;

    if (on) {
        const size_t used = strlen(text);
        const char *gap = ((used > 0) && (text[used - 1] != '\n')) ? "\n" : "";
        if ((used + strlen(name) + 2) >= AUTOSTART_BYTES)
            return -ENOSPC;
        sniprintf(text + used, sizeof(text) - used, "%s%s\n", gap, name);
    } else {
        const char *rest = found + strlen(name);
        rest += strspn(rest, "\r\n");
        memmove(found, rest, strlen(rest) + 1);
    }

    return writeFile(SCRIPT_AUTOSTART, text);
}

int script_list(const size_t index, struct scriptInfo *info)
{
    const size_t suffix = strlen(SCRIPT_SUFFIX);
    struct fsInfo entry;
    struct fsDir *dir;
    size_t place = 0;
    int ret = fs_dirOpen(&dir, SCRIPT_DIR);

    if (ret < 0)
        return ret;

    while ((ret = fs_dirRead(dir, &entry)) > 0) {
        const size_t len = strlen(entry.name);
        if ((entry.type != FS_TYPE_FILE) || (len <= suffix)
            || ((len - suffix) >= SCRIPT_NAME_SIZE)
            || (strcmp(entry.name + len - suffix, SCRIPT_SUFFIX) != 0))
            continue;
        if (place++ == index) {
            entry.name[len - suffix] = '\0';
            strcpy(info->name, entry.name);
            break;
        }
    }
    fs_dirClose(dir);
    if (ret <= 0)
        return (ret < 0) ? ret : -ENOENT;

    char text[AUTOSTART_BYTES];
    readAutostart(text);
    info->autostart = (findName(text, info->name) != NULL);
    info->running = false;
    pthread_mutex_lock(&mutex);
    for (size_t i = 0; (mgr != NULL) && (i < SCRIPT_JOBS); i++) {
        if ((mgr->slots[i].job != NULL)
            && (strcmp(mgr->slots[i].name, info->name) == 0))
            info->running = true;
    }
    pthread_mutex_unlock(&mutex);

    return 0;
}

/*
 * The manager
 */

/*
 * Get the manager, made if needed. Under the mutex.
 */
static struct manager *getManager(void)
{
    if (mgr == NULL)
        mgr = calloc(1, sizeof(*mgr));

    return mgr;
}

static uint8_t countJobs(void)
{
    uint8_t count = 0;

    for (size_t i = 0; i < SCRIPT_JOBS; i++) {
        if (mgr->slots[i].job != NULL)
            count++;
    }

    return count;
}

/*
 * Free the manager once nothing needs it.
 */
static void releaseManager(void)
{
    struct manager *unused = NULL;

    pthread_mutex_lock(&mutex);
    bool logging = false;
    for (size_t i = 0; i < SCRIPT_JOBS; i++)
        logging = logging || mgr->slots[i].logging;
    if ((countJobs() == 0) && !logging && (mgr->viewers == 0)
        && (mgr->ask == SCRIPT_ASK_NONE) && !mgr->noticeUp && !mgr->watched
        && (mgr->beepMs == 0)) {
        unused = mgr;
        mgr = NULL;
    }
    pthread_mutex_unlock(&mutex);
    free(unused);
}

/*
 * Text for the user
 */

static void setNotice(const char *text)
{
    pthread_mutex_lock(&mutex);
    strncpy(mgr->notice, text, sizeof(mgr->notice) - 1);
    mgr->noticeUntil = ticks() + NOTICE_MS;
    mgr->noticeUp = true;
    mgr->notices++;
    if (mgr->notices == 0)
        mgr->notices++;
    pthread_mutex_unlock(&mutex);
}

/*
 * A message for the screen of the scripts; also tells it that something
 * changed.
 */
static void setMessage(const char *text)
{
    pthread_mutex_lock(&mutex);
    strncpy(mgr->message, text, sizeof(mgr->message) - 1);
    mgr->messages++;
    pthread_mutex_unlock(&mutex);
}

/*
 * A text received must not look like lines of its own.
 */
static char printable(const char ch)
{
    return ((uint8_t)ch < ' ') ? ' ' : ch;
}

static void putOutput(const char ch)
{
    mgr->output[mgr->outputEnd % SCRIPT_OUTPUT_SIZE] = ch;
    mgr->outputEnd++;
}

static void writeOutput(const char *text)
{
    for (; *text != '\0'; text++)
        putOutput(printable(*text));
}

size_t script_output(uint32_t *position, uint8_t *buf, const size_t size)
{
    size_t len = 0;

    pthread_mutex_lock(&mutex);
    const bool memory = (getManager() != NULL);
    pthread_mutex_unlock(&mutex);
    if (memory == false) {
        *position = 0;
        return 0;
    }

    // Kept for the next call: a short script would end unseen
    mgr->watched = true;
    mgr->watchUntil = ticks() + WATCH_MS;

    // Older than what is kept, or of a manager since freed
    if ((mgr->outputEnd - *position) > SCRIPT_OUTPUT_SIZE)
        *position = (mgr->outputEnd > SCRIPT_OUTPUT_SIZE) ?
                        (mgr->outputEnd - SCRIPT_OUTPUT_SIZE) :
                        0;
    while ((len < size) && (*position != mgr->outputEnd)) {
        buf[len++] = mgr->output[*position % SCRIPT_OUTPUT_SIZE];
        (*position)++;
    }

    return len;
}

/*
 * Append the waiting line of a script to its log.
 */
static void __attribute__((noinline)) writeLog(struct slot *slot)
{
    char path[PATH_SIZE];
    char text[TIME_SIZE + SCRIPT_TEXT_SIZE + 1];
    struct fsFile *file;

    slot->logging = false;
    fs_mkdir(SCRIPT_LOG_DIR);
    makePath(path, SCRIPT_LOG_DIR, slot->name, ".log");
    if (fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_APPEND) < 0)
        return;

    const datetime_t t = utcToLocalTime(state.time,
                                        state.settings.utc_timezone);
    const int len = sniprintf(text, sizeof(text),
                              "20%02u-%02d-%02d %02d:%02d:%02d %s\n", t.year,
                              t.month, t.date, t.hour, t.minute, t.second,
                              slot->line);
    fs_write(file, text, len);
    const int size = fs_size(file);
    fs_close(file);

    if (size >= LOG_MAX) {
        char old[PATH_SIZE];
        makePath(old, SCRIPT_LOG_DIR, slot->name, ".old");
        fs_rename(path, old);
    }
}

/*
 * Flash writes hold the bus the radio uses: not while transmitting.
 */
static void writeLogs(void)
{
    if (rtx_isTransmitting())
        return;

    for (size_t i = 0; i < SCRIPT_JOBS; i++) {
        if (mgr->slots[i].logging)
            writeLog(&mgr->slots[i]);
    }
}

static void addLog(struct slot *slot, const char *text)
{
    strncpy(slot->line, text, sizeof(slot->line) - 1);
    for (char *p = slot->line; *p != '\0'; p++)
        *p = printable(*p);
    slot->logging = true;
}

/*
 * Transmitting
 */

static const uint8_t txTimeS[SCRIPT_TX_TIMES] = { 5, 10, 30, 60, 120, 180 };
static const uint8_t txShare[SCRIPT_TX_SHARES] = { 1, 5, 10, 25, 50 };

static void getLimits(struct scriptTxLimits *limits)
{
    const settings_t *s = &state.settings;

    limits->enabled = (s->scriptTx != 0);
    limits->low = s->scriptTxLow;
    limits->high = s->scriptTxHigh;
    limits->longest = txTimeS[s->scriptTxTime % SCRIPT_TX_TIMES] * MS_PER_S;
    limits->share = txShare[s->scriptTxShare % SCRIPT_TX_SHARES];
}

static int mayTransmit(const uint8_t cmd)
{
    struct scriptTxLimits limits;
    struct scriptTxRadio radio = { .busy = rtx_isTransmitting() };

    pthread_mutex_lock(&state_mutex);
    getLimits(&limits);
    radio.freq[0] = state.channel.tx_frequency;
    radio.txDisabled = state.channel.rx_only || state.txDisable;
    // The PTT works on the main screens only
    if ((cmd == HOSTLINK_CMD_PTT) || (cmd == HOSTLINK_CMD_AUDIO))
        radio.txDisabled = radio.txDisabled || state.uiTxDisable;
#ifdef CONFIG_DUAL_WATCH
    if (state.settings.dualWatch != 0)
        radio.freq[1] = state.dualOther.channel.tx_frequency;
#endif
    // OOK has the frequency in its presets
    if (state.channel.mode == OPMODE_OOK)
        radio.freq[2] = rtx_getTxFrequency();
#ifdef CONFIG_SCAN
    if (state.scanReport.state != SCAN_REPORT_IDLE)
        radio.busy = true;
#endif
#ifdef CONFIG_BAND_SCOPE
    if (state.scopeActive)
        radio.busy = true;
#endif
    pthread_mutex_unlock(&state_mutex);

    return scriptGuard_transmit(&air, &limits, &radio, ticks());
}

static void releasePtt(void)
{
    static const uint8_t off = 0;

    if (mgr->ptt == false)
        return;

    mgr->ptt = false;
    hostlink_run(HOSTLINK_CMD_PTT, &off, sizeof(off));
}

static void holdPtt(const uint32_t now)
{
    static const uint8_t on = 1;

    if (mgr->ptt == false)
        return;

    if (passed(now, mgr->pttUntil)) {
        releasePtt();
    } else if (passed(now, mgr->pttNext)) {
        mgr->pttNext = now + PTT_REPEAT_MS;
        hostlink_run(HOSTLINK_CMD_PTT, &on, sizeof(on));
    }
}

/*
 * End what a script transmits, whichever way it started.
 */
static void stopTransmitting(void)
{
    static const uint8_t cancel = HOSTLINK_XFER_CANCEL;
    static const uint8_t pttOff = 0;
    struct recorderStatus recorder;

    if (mgr != NULL)
        mgr->ptt = false;
    hostlink_run(HOSTLINK_CMD_PTT, &pttOff, sizeof(pttOff));
    recorder_getStatus(&recorder);
    if (recorder.state == RECORDER_SENDING)
        recorder_stop();
    hostlink_run(HOSTLINK_CMD_XFER, &cancel, sizeof(cancel));
    rtx_stopTx();
}

/*
 * Keep the transmissions of the scripts within the limits. Also without a
 * script: one that ended may have left a message on the air.
 */
static void watchTransmission(const uint32_t now)
{
    struct scriptTxLimits limits;
    const uint32_t freq = rtx_isTransmitting() ? rtx_getTxFrequency() : 0;

    getLimits(&limits);
    if (scriptGuard_watch(&air, &limits, freq, platform_getPttStatus(), now)
        == false)
        return;

    stopTransmitting();
    // It takes the rtx thread a moment: one line for each
    if (passed(now, stoppedAt + MS_PER_S))
        log_write(LOG_LEVEL_WARN, "script", "transmission ended by the limits");
    stoppedAt = now;
}

/*
 * What the machine asks for
 */

static int changeSetting(const struct scriptRequest *r)
{
    const struct settingInfo *info = settings_info(r->setting);
    int ret;

    if (scriptGuard_settingWritable(r->setting) == false)
        return -EACCES;

    pthread_mutex_lock(&state_mutex);
    if (info->type == SETTING_STRING) {
        ret = settings_setData(&state.settings, r->setting,
                               (const uint8_t *)r->value, strlen(r->value));
    } else {
        char *end;
        const long value = strtol(r->value, &end, 10);
        ret = ((end == r->value) || (*end != '\0')) ?
                -EINVAL :
                settings_setNumber(&state.settings, r->setting, value);
    }
    pthread_mutex_unlock(&state_mutex);
    if (ret == 0)
        ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0));

    return ret;
}

static int doCommand(void *ctx, uint8_t cmd, const char *args, size_t argc)
{
    struct scriptRequest *r = &mgr->request;

    int ret = scriptCmd_encode(cmd, args, argc, r);
    if (ret < 0)
        return ret;
    if (r->value != NULL)
        return changeSetting(r);

    const uint8_t access = scriptGuard_access(r->cmd, r->payload, r->len);
    if (access == SCRIPT_ACCESS_DENIED)
        return -EACCES;
    if (access == SCRIPT_ACCESS_TRANSMIT) {
        ret = mayTransmit(r->cmd);
        if (ret < 0)
            return ret;
    }

    ret = hostlink_run(r->cmd, r->payload, r->len);
    if ((ret == 0) && (r->holdMs > 0)) {
        mgr->ptt = true;
        mgr->pttOf = ctx;
        mgr->pttUntil = ticks() + r->holdMs;
        mgr->pttNext = ticks() + PTT_REPEAT_MS;
    }

    return ret;
}

static void readField(void *ctx, uint8_t field, struct scriptValue *value)
{
    (void)ctx;
    scriptEvents_field(field, value);
}

static void readSetting(void *ctx, uint16_t id, struct scriptValue *value)
{
    (void)ctx;
    scriptEvents_setting(id, value);
}

static uint32_t output(void *ctx, uint8_t out, const char *text)
{
    struct slot *slot = ctx;

    switch (out) {
        case SCRIPT_OUT_LOG:
            addLog(slot, text);
            return LOG_WAIT_MS;
        case SCRIPT_OUT_NOTIFY:
            setNotice(text);
            return 0;
        default:
            writeOutput(slot->name);
            writeOutput(": ");
            writeOutput(text);
            putOutput('\n');
            return 0;
    }
}

static int32_t clamp(const int32_t value, const int32_t max)
{
    if (value < 0)
        return 0;

    return (value > max) ? max : value;
}

static void signalUser(void *ctx, int32_t hz, int32_t ms)
{
    (void)ctx;

    if (hz == 0) {
        rtx_ledBlink(clamp(ms, SIGNAL_MS_MAX));
        return;
    }

    pthread_mutex_lock(&mutex);
    mgr->beepHz = clamp(hz, BEEP_HZ_MAX);
    mgr->beepMs = clamp(ms, SIGNAL_MS_MAX);
    pthread_mutex_unlock(&mutex);
}

static const struct script_ops ops = {
    .command = doCommand,
    .field = readField,
    .setting = readSetting,
    .output = output,
    .signal = signalUser,
};

/*
 * Jobs
 */

static struct slot *findSlot(const char *name)
{
    for (size_t i = 0; (mgr != NULL) && (i < SCRIPT_JOBS); i++) {
        if ((mgr->slots[i].job != NULL)
            && (strcmp(mgr->slots[i].name, name) == 0))
            return &mgr->slots[i];
    }

    return NULL;
}

static struct slot *freeSlot(void)
{
    for (size_t i = 0; i < SCRIPT_JOBS; i++) {
        if ((mgr->slots[i].job == NULL) && !mgr->slots[i].logging)
            return &mgr->slots[i];
    }

    return NULL;
}

static void endJob(struct slot *slot)
{
    struct scriptJob *job = slot->job;

    pthread_mutex_lock(&mutex);
    slot->job = NULL;
    mgr->messages++;
    pthread_mutex_unlock(&mutex);

    script_freeJob(job);
    if (mgr->pttOf == slot)
        releasePtt();
}

int script_start(const char *name, struct scriptError *error)
{
    struct scriptProgram *program;

    if (findSlot(name) != NULL)
        return -EEXIST;

    int ret = compileFile(name, &program, error);
    if (ret < 0)
        return ret;

    struct scriptJob *job = script_newJob(program);
    if (job == NULL) {
        free(program);
        return -ENOMEM;
    }

    pthread_mutex_lock(&mutex);
    const bool fresh = (mgr == NULL) || (countJobs() == 0);
    struct slot *slot = NULL;
    ret = -ENOMEM;
    if (getManager() != NULL) {
        slot = freeSlot();
        ret = -EBUSY;
    }
    if (slot != NULL) {
        strcpy(slot->name, name);
        slot->job = job;
        mgr->messages++;
        ret = 0;
    }
    pthread_mutex_unlock(&mutex);

    if (ret < 0)
        script_freeJob(job);
    else if (fresh)
        scriptEvents_init(&mgr->watch);

    return ret;
}

int script_check(const char *name, struct scriptError *error)
{
    struct scriptProgram *program;
    const int ret = compileFile(name, &program, error);

    free(program);
    return ret;
}

int script_stop(const char *name)
{
    int ret = (name[0] == '\0') ? 0 : -ENOENT;

    for (size_t i = 0; (mgr != NULL) && (i < SCRIPT_JOBS); i++) {
        struct slot *slot = &mgr->slots[i];
        if ((slot->job == NULL)
            || ((name[0] != '\0') && (strcmp(slot->name, name) != 0)))
            continue;
        endJob(slot);
        ret = 0;
    }

    return ret;
}

/*
 * Tell the user what stopped a script: on the screen, in the output and in
 * its log.
 */
static void reportError(const char *name, const struct scriptError *error,
                        const int ret)
{
    char text[SCRIPT_TEXT_SIZE];
    const char *what = (error->text != NULL) ? error->text :
                                               script_errorText(ret);

    if (error->line > 0)
        sniprintf(text, sizeof(text), "%s:%u: %s", name, error->line, what);
    else
        sniprintf(text, sizeof(text), "%s: %s", name, what);

    log_write(LOG_LEVEL_WARN, "script", "%s", text);
    setMessage(text);
    if (mgr->viewers == 0)
        setNotice(text);
    writeOutput(text);
    putOutput('\n');
}

static void stepJob(struct slot *slot, const struct scriptClock *clock)
{
    struct scriptError error = { .text = NULL };
    const int ret = script_step(slot->job, &mgr->machine, &ops, slot, clock,
                                &error);

    if (ret > 0)
        return;

    endJob(slot);
    if (ret == 0) {
        char text[SCRIPT_TEXT_SIZE];
        sniprintf(text, sizeof(text), "Ended: %s", slot->name);
        setMessage(text);
        return;
    }

    if (slot->logging == false) {
        char text[SCRIPT_TEXT_SIZE];
        sniprintf(text, sizeof(text), "error in line %u: %s", error.line,
                  error.text);
        addLog(slot, text);
    }
    reportError(slot->name, &error, ret);
}

/*
 * Requests of the UI
 */

static void handleRequest(void)
{
    struct scriptError error = { .text = NULL };
    char name[SCRIPT_NAME_SIZE];
    struct scriptInfo info;
    int ret;

    pthread_mutex_lock(&mutex);
    const uint8_t ask = mgr->ask;
    strcpy(name, mgr->askName);
    pthread_mutex_unlock(&mutex);

    switch (ask) {
        case SCRIPT_ASK_NONE:
            return;
        case SCRIPT_ASK_START:
            script_clearCrash();
            ret = script_start(name, &error);
            break;
        case SCRIPT_ASK_STOP:
            ret = script_stop(name);
            break;
        default:
            ret = -ENOENT;
            for (size_t i = 0; script_list(i, &info) == 0; i++) {
                if (strcmp(info.name, name) == 0)
                    ret = script_setAutostart(name, !info.autostart);
            }
            break;
    }

    if (ret < 0)
        reportError(name, &error, ret);
    else
        setMessage("");
    pthread_mutex_lock(&mutex);
    mgr->ask = SCRIPT_ASK_NONE;
    pthread_mutex_unlock(&mutex);
}

/*
 * Start at power-on
 */

void script_init(const bool keyHeld)
{
    struct fsInfo info;

    if (fs_isMounted() == false)
        return;

    crashed = (fs_stat(SCRIPT_MARKER, &info) == 0);
    if ((state.settings.scriptBoot == 0) || keyHeld)
        return;

    startAt = ticks() + AUTOSTART_MS;
    startWaits = true;
}

static void removeMarker(void)
{
    if (marked)
        fs_remove(SCRIPT_MARKER);
    marked = false;
}

void script_terminate(void)
{
    removeMarker();
}

void script_clearCrash(void)
{
    if (crashed)
        fs_remove(SCRIPT_MARKER);
    crashed = false;
}

bool script_crashed(void)
{
    return crashed;
}

static void __attribute__((noinline)) startAll(void)
{
    char text[AUTOSTART_BYTES];
    char name[SCRIPT_NAME_SIZE];
    const char *p = text;
    size_t len;

    readAutostart(text);
    if (nextName(&p) == 0)
        return;

    pthread_mutex_lock(&mutex);
    const bool memory = (getManager() != NULL);
    pthread_mutex_unlock(&mutex);
    if (memory == false) {
        log_write(LOG_LEVEL_WARN, "script", "no memory to start");
        return;
    }
    if (crashed) {
        setNotice("Scripts are off: the radio crashed as they started");
        log_write(LOG_LEVEL_WARN, "script", "not started after a crash");
        return;
    }
    if (writeFile(SCRIPT_MARKER, "") < 0)
        return;

    marked = true;
    while ((len = nextName(&p)) > 0) {
        struct scriptError error = { .text = NULL };
        const size_t used = (len < sizeof(name)) ? len : (sizeof(name) - 1);
        memcpy(name, p, used);
        name[used] = '\0';
        const int ret = script_start(name, &error);
        if (ret < 0)
            reportError(name, &error, ret);
        p += len;
    }
}

static void pollBoot(void)
{
    const uint32_t now = ticks();

    if (startWaits && passed(now, startAt)) {
        startWaits = false;
        startAll();
    }

    const bool ended = (mgr == NULL) || (countJobs() == 0);
    if (marked && !rtx_isTransmitting()
        && (ended || passed(now, startAt + STABLE_MS)))
        removeMarker();
}

/*
 * The host link thread
 */

static void pollEvents(const uint32_t now)
{
    struct scriptEvents *events = &mgr->machine.events;
    uint32_t keys[KEYS];

    if ((now - mgr->lastPoll) < EVENT_POLL_MS)
        return;

    mgr->lastPoll = now;
    scriptEvents_poll(&mgr->watch, events);

    pthread_mutex_lock(&mutex);
    const uint8_t count = mgr->keyCount;
    memcpy(keys, mgr->keys, sizeof(keys));
    mgr->keyCount = 0;
    if (mgr->noticeUp && passed(now, mgr->noticeUntil))
        mgr->noticeUp = false;
    pthread_mutex_unlock(&mutex);

    for (uint8_t i = 0; i < count; i++)
        scriptEvents_key(events, keys[i] & ~KEY_LONG,
                         (keys[i] & KEY_LONG) != 0);
}

void script_poll(void)
{
    const uint32_t now = ticks();

    watchTransmission(now);
    if (startWaits || marked)
        pollBoot();
    if (mgr == NULL)
        return;

    if (mgr->watched && passed(now, mgr->watchUntil))
        mgr->watched = false;
    handleRequest();
    pollEvents(now);
    holdPtt(now);
    if (countJobs() > 0) {
        const struct scriptClock clock = {
            .now = now,
            .minute = scriptEvents_minute(),
        };
        for (size_t i = 0; i < SCRIPT_JOBS; i++) {
            // A line waits for the end of a transmission: so does its script
            if ((mgr->slots[i].job != NULL) && !mgr->slots[i].logging)
                stepJob(&mgr->slots[i], &clock);
        }
    }
    writeLogs();
    releaseManager();
}

/*
 * The UI thread
 */

uint8_t script_running(void)
{
    pthread_mutex_lock(&mutex);
    const uint8_t count = (mgr != NULL) ? countJobs() : 0;
    pthread_mutex_unlock(&mutex);

    return count;
}

int script_open(void)
{
    pthread_mutex_lock(&mutex);
    const int ret = (getManager() != NULL) ? 0 : -ENOMEM;
    if (ret == 0)
        mgr->viewers++;
    pthread_mutex_unlock(&mutex);

    return ret;
}

void script_close(void)
{
    pthread_mutex_lock(&mutex);
    mgr->viewers--;
    pthread_mutex_unlock(&mutex);
}

int script_request(const uint8_t ask, const char *name)
{
    int ret = -EBUSY;

    pthread_mutex_lock(&mutex);
    if ((getManager() != NULL) && (mgr->ask == SCRIPT_ASK_NONE)) {
        strncpy(mgr->askName, name, sizeof(mgr->askName) - 1);
        mgr->ask = ask;
        ret = 0;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

uint8_t script_message(char *buf, const size_t size)
{
    uint8_t count = 0;

    buf[0] = '\0';
    pthread_mutex_lock(&mutex);
    if (mgr != NULL) {
        sniprintf(buf, size, "%s", mgr->message);
        count = mgr->messages;
    }
    pthread_mutex_unlock(&mutex);

    return count;
}

void script_key(const uint32_t keys, const bool longPress)
{
    if (mgr == NULL)
        return;

    pthread_mutex_lock(&mutex);
    if ((mgr != NULL) && (keys != 0) && (mgr->keyCount < KEYS))
        mgr->keys[mgr->keyCount++] = keys | (longPress ? KEY_LONG : 0);
    pthread_mutex_unlock(&mutex);
}

uint8_t script_notice(char *buf, const size_t size)
{
    uint8_t count = 0;

    if (mgr == NULL)
        return 0;

    pthread_mutex_lock(&mutex);
    if ((mgr != NULL) && mgr->noticeUp) {
        sniprintf(buf, size, "%s", mgr->notice);
        count = mgr->notices;
    }
    pthread_mutex_unlock(&mutex);

    return count;
}

bool script_takeBeep(uint16_t *hz, uint16_t *ms)
{
    if (mgr == NULL)
        return false;

    pthread_mutex_lock(&mutex);
    const bool beep = (mgr != NULL) && (mgr->beepMs != 0);
    if (beep) {
        *hz = mgr->beepHz;
        *ms = mgr->beepMs;
        mgr->beepMs = 0;
    }
    pthread_mutex_unlock(&mutex);

    return beep;
}
