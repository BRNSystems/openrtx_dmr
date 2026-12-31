/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/script_page.h"
#include "core/fs.h"
#include "core/memory_profiling.h"
#include "core/net_action.h"
#include "core/script_events.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define STEPS 16                       ///< Of a script at a time.
#define LINE_MAX_SIZE SCRIPT_TEXT_SIZE ///< Of ECHO: '\n' for the NUL.

struct scriptPage {
    struct scriptMachine machine;
    struct scriptJob *job;
    struct httpText *text; ///< During a step.
    const char *token;
    size_t len;            ///< Bytes of form.
    uint32_t last;         ///< When it was last stepped.
    uint32_t spent;        ///< ms it ran or waited, not those of the network.
    uint32_t written;
    bool changes;
    bool waits;            ///< It ran at the last call and wrote nothing.
    char form[];
};

static int command(void *ctx, uint8_t cmd, const char *args, size_t argc)
{
    const struct scriptPage *page = (const struct scriptPage *)ctx;

    return page->changes ? netAction_run(cmd, args, argc) : -EACCES;
}

static void field(void *ctx, uint8_t field, struct scriptValue *value)
{
    (void)ctx;
    scriptEvents_field(field, value);
}

static void setting(void *ctx, uint16_t id, struct scriptValue *value)
{
    (void)ctx;
    scriptEvents_setting(id, value);
}

static bool isRoom(const struct httpText *t)
{
    return (t->size - t->len) >= LINE_MAX_SIZE;
}

static uint32_t output(void *ctx, uint8_t out, const char *text)
{
    struct scriptPage *page = (struct scriptPage *)ctx;

    if (out != SCRIPT_OUT_ECHO)
        return 0;

    http_put(page->text, text);
    http_put(page->text, "\n");
    page->written += strlen(text) + 1;
    // Wait for the next block, or for the limit
    return (isRoom(page->text) && (page->written < SCRIPT_PAGE_BYTES)) ? 0 : 1;
}

static void signalUser(void *ctx, int32_t hz, int32_t ms)
{
    (void)ctx;
    (void)hz;
    (void)ms;
}

/*
 * A value of the request, escaped: a script writes it to its page as it is.
 */
static void formValue(void *ctx, const char *name, struct scriptValue *value)
{
    const struct scriptPage *page = (const struct scriptPage *)ctx;
    char text[SCRIPT_TEXT_SIZE];
    struct httpText t = {
        .buf = value->text,
        .size = SCRIPT_TEXT_SIZE - 1,
    };

    value->isText = true;
    if (strcmp(name, "token") == 0) {
        http_put(&t, page->token);
    } else if (http_formValue(page->form, page->len, name, text, sizeof(text))
               > 0) {
        http_putEscaped(&t, text);
    }
    value->text[t.len] = '\0';
}

static const struct script_ops ops = {
    .command = command,
    .field = field,
    .setting = setting,
    .output = output,
    .signal = signalUser,
    .form = formValue,
};

static int readSource(void *ctx, void *buf, size_t len)
{
    return fs_read((struct fsFile *)ctx, buf, len);
}

static int compile(const char *path, struct scriptProgram **program,
                   struct scriptError *error)
{
    struct fsFile *file;

    int ret = fs_open(&file, path, FS_O_READ);
    if (ret < 0)
        return ret;

    const struct scriptSource source = { .ctx = file, .read = readSource };
    ret = script_compile(&source, program, error);
    fs_close(file);
    return ret;
}

int scriptPage_start(struct scriptPage **page, const char *path,
                     const struct scriptPageRequest *request,
                     const uint32_t now, struct scriptError *error)
{
    struct scriptProgram *program = NULL;

    *page = NULL;
    // A page is not worth an operating mode that finds no memory
    if ((getHeapSize() != 0) && (getCurrentFreeHeap() < SCRIPT_PAGE_HEAP))
        return -ENOMEM;

    const int ret = compile(path, &program, error);
    if (ret < 0)
        return ret;

    struct scriptPage *p = (struct scriptPage *)calloc(1, sizeof(*p)
                                                              + request->len);
    struct scriptJob *job = (p != NULL) ? script_newJob(program) : NULL;
    if (job == NULL) {
        free(program);
        free(p);
        return -ENOMEM;
    }

    p->job = job;
    p->token = request->token;
    p->len = request->len;
    p->changes = request->changes;
    p->last = now;
    memcpy(p->form, request->form, request->len);
    *page = p;
    return 0;
}

static void putError(struct httpText *t, const struct scriptError *error,
                     const char *text)
{
    http_put(t, "<p>");
    if (error->line > 0)
        http_printf(t, "Line %u: ", error->line);
    http_putEscaped(t, text);
}

bool scriptPage_fill(struct scriptPage *page, struct httpText *t,
                     const uint32_t now)
{
    const struct scriptClock clock = {
        .now = now,
        .minute = scriptEvents_minute(),
    };
    const size_t before = t->len;
    struct scriptError error = { .text = NULL };

    if (page->waits)
        page->spent += now - page->last;
    page->last = now;
    page->text = t;

    int ret = 1;
    for (size_t i = 0; (i < STEPS) && (ret > 0) && isRoom(t); i++) {
        if (page->written >= SCRIPT_PAGE_BYTES) {
            putError(t, &error, "The page is too long");
            return true;
        }
        if (page->spent >= SCRIPT_PAGE_MS) {
            putError(t, &error, "The script takes too long");
            return true;
        }
        ret = script_step(page->job, &page->machine, &ops, page, &clock,
                          &error);
    }
    page->waits = (t->len == before);

    if (ret < 0)
        putError(t, &error,
                 (error.text != NULL) ? error.text : script_errorText(ret));
    return ret <= 0;
}

void scriptPage_free(struct scriptPage *page)
{
    if (page == NULL)
        return;

    script_freeJob(page->job);
    free(page);
}
