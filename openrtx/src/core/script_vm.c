/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/script.h"
#include "core/script_code.h"
#include "core/utils.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUMBER_SIZE 12     ///< Characters of an int32_t, with the NUL.
#define DAY_MINUTES 1440
#define AT_LATE_MINUTES 10 ///< Longest the clock may jump over an AT block.

enum contextState {
    CONTEXT_RUNNING,
    CONTEXT_DELAY, ///< Until until.
    CONTEXT_WAIT,  ///< For an event, until until with timeout.
    CONTEXT_ENDED,
};

/*
 * A line of execution: the main program, or the handler block running.
 */
struct context {
    struct scriptEvent event; ///< The last one taken.
    uint32_t until;
    uint32_t seen;            ///< Number of the next event to look at.
    uint16_t calls[SCRIPT_CALLS_MAX];
    uint16_t pc;
    uint16_t line;
    int16_t error; ///< Of the last command, 0 if it succeeded.
    uint8_t depth; ///< Calls.
    uint8_t state; ///< enum contextState.
    bool timeout;
    bool ok;       ///< Result of the last command or WAIT.
};

struct handler {
    uint32_t argument;
    uint32_t due; ///< Of EVERY: when next.
    uint16_t address;
    uint8_t kind; ///< enum scriptHandlerKind.
    bool pending;
};

struct scriptJob {
    struct scriptProgram *program;
    struct scriptValue *vars;
    struct context main;
    struct context block; ///< Running unless ended.
    struct handler handlers[SCRIPT_HANDLERS_MAX];
    uint32_t seen;        ///< Next event for the handlers.
    uint8_t scanned;      ///< Handlers that had that event.
    uint8_t count;        ///< Handlers.
    uint16_t minute;      ///< Of the last look at the clock.
    bool started;
    int32_t loops[];      ///< Counters, then the variables.
};

/*
 * What an instruction needs.
 */
struct run {
    struct scriptJob *job;
    struct scriptMachine *m;
    const struct script_ops *ops;
    void *ctx;
    struct context *c;
    struct scriptError *error;
    uint32_t now;
    int ret;   ///< 1 to go on, 0 to end the script, or a negative errno.
    bool stop; ///< The step ends here.
};

/*
 * Values
 */

void script_setNumber(struct scriptValue *value, const int32_t number)
{
    value->number = number;
    value->isText = false;
}

void script_setText(struct scriptValue *value, const char *text)
{
    const size_t len = strnlen(text, SCRIPT_TEXT_SIZE - 1);

    memcpy(value->text, text, len);
    value->text[len] = '\0';
    value->isText = true;
}

static void makeText(struct scriptValue *value)
{
    if (value->isText)
        return;

    sniprintf(value->text, NUMBER_SIZE, "%ld", (long)value->number);
    value->isText = true;
}

/*
 * Whether a value is a number, also one written as text.
 */
static bool numberOf(const struct scriptValue *value, int32_t *number)
{
    if (value->isText == false) {
        *number = value->number;
        return true;
    }

    char *end;
    const char first = value->text[0];
    if ((first != '-') && ((first < '0') || (first > '9')))
        return false;

    errno = 0;
    const long parsed = strtol(value->text, &end, 10);
    if ((errno != 0) || (*end != '\0') || (end == value->text)
        || (parsed > INT32_MAX) || (parsed < INT32_MIN))
        return false;

    *number = (int32_t)parsed;
    return true;
}

static bool isTrue(const struct scriptValue *value)
{
    int32_t number;

    if (numberOf(value, &number))
        return number != 0;

    return value->text[0] != '\0';
}

static char lower(const char ch)
{
    return ((ch >= 'A') && (ch <= 'Z')) ? (ch - 'A' + 'a') : ch;
}

static bool startsWith(const char *text, const char *start)
{
    while (*start != '\0') {
        if (lower(*text++) != lower(*start++))
            return false;
    }

    return true;
}

static bool contains(const char *text, const char *part)
{
    do {
        if (startsWith(text, part))
            return true;
    } while (*text++ != '\0');

    return false;
}

static int compare(struct scriptValue *a, struct scriptValue *b)
{
    int32_t x;
    int32_t y;

    if (numberOf(a, &x) && numberOf(b, &y))
        return (x > y) - (x < y);

    makeText(a);
    makeText(b);
    return strcmp(a->text, b->text);
}

/*
 * Machine
 */

static void failRun(struct run *r, const int ret, const char *text)
{
    r->ret = ret;
    r->stop = true;
    r->error->text = text;
    r->error->line = r->c->line;
}

static uint8_t fetch(struct run *r)
{
    return r->job->program->code[r->c->pc++];
}

static uint16_t fetch16(struct run *r)
{
    const uint16_t value = getLe16(&r->job->program->code[r->c->pc]);

    r->c->pc += 2;
    return value;
}

static uint32_t fetch32(struct run *r)
{
    const uint32_t value = getLe32(&r->job->program->code[r->c->pc]);

    r->c->pc += 4;
    return value;
}

static struct scriptValue *push(struct run *r)
{
    return &r->m->stack[r->m->depth++];
}

static struct scriptValue *pop(struct run *r)
{
    return &r->m->stack[--r->m->depth];
}

static int32_t popNumber(struct run *r)
{
    int32_t number = 0;

    if (numberOf(pop(r), &number) == false)
        failRun(r, -EINVAL, "not a number");

    return number;
}

static void join(struct scriptValue *a, struct scriptValue *b)
{
    makeText(a);
    makeText(b);
    const size_t used = strlen(a->text);
    const size_t len = strnlen(b->text, SCRIPT_TEXT_SIZE - 1 - used);
    memcpy(a->text + used, b->text, len);
    a->text[used + len] = '\0';
}

static int32_t arithmetic(struct run *r, const uint8_t op, const int32_t x,
                          const int32_t y)
{
    int64_t result = 0;

    switch (op) {
        case SCRIPT_OP_ADD:
            result = (int64_t)x + y;
            break;
        case SCRIPT_OP_SUB:
            result = (int64_t)x - y;
            break;
        case SCRIPT_OP_MUL:
            result = (int64_t)x * y;
            break;
        default:
            if (y == 0) {
                failRun(r, -EINVAL, "division by zero");
                return 0;
            }
            result = (op == SCRIPT_OP_DIV) ? ((int64_t)x / y) :
                                             ((int64_t)x % y);
            break;
    }

    if ((result > INT32_MAX) || (result < INT32_MIN))
        failRun(r, -ERANGE, "number too large");

    return (int32_t)result;
}

static void opArithmetic(struct run *r, const uint8_t op)
{
    struct scriptValue *b = pop(r);
    struct scriptValue *a = &r->m->stack[r->m->depth - 1];
    int32_t x;
    int32_t y;

    if ((op == SCRIPT_OP_JOIN)
        || ((op == SCRIPT_OP_ADD) && (a->isText || b->isText))) {
        join(a, b);
        return;
    }

    if ((numberOf(a, &x) == false) || (numberOf(b, &y) == false)) {
        failRun(r, -EINVAL, "not a number");
        return;
    }
    script_setNumber(a, arithmetic(r, op, x, y));
}

static void opCompare(struct run *r, const uint8_t op)
{
    struct scriptValue *b = pop(r);
    struct scriptValue *a = &r->m->stack[r->m->depth - 1];
    bool result;

    switch (op) {
        case SCRIPT_OP_OR:
            result = isTrue(a) || isTrue(b);
            break;
        case SCRIPT_OP_AND:
            result = isTrue(a) && isTrue(b);
            break;
        case SCRIPT_OP_EQ:
            result = compare(a, b) == 0;
            break;
        case SCRIPT_OP_NE:
            result = compare(a, b) != 0;
            break;
        case SCRIPT_OP_LT:
            result = compare(a, b) < 0;
            break;
        case SCRIPT_OP_LE:
            result = compare(a, b) <= 0;
            break;
        case SCRIPT_OP_GT:
            result = compare(a, b) > 0;
            break;
        case SCRIPT_OP_GE:
            result = compare(a, b) >= 0;
            break;
        default:
            makeText(a);
            makeText(b);
            result = (op == SCRIPT_OP_CONTAINS) ? contains(a->text, b->text) :
                                                  startsWith(a->text, b->text);
            break;
    }

    script_setNumber(a, result ? 1 : 0);
}

static void opNot(struct run *r)
{
    const bool value = isTrue(pop(r));

    script_setNumber(push(r), value ? 0 : 1);
}

static void opNegate(struct run *r)
{
    const int32_t number = popNumber(r);

    if (number == INT32_MIN)
        failRun(r, -ERANGE, "number too large");
    else
        script_setNumber(push(r), -number);
}

/*
 * A station: its callsign if it has one, else the ID.
 */
static void setStation(struct scriptValue *value, const char *call,
                       const uint32_t id)
{
    if (call[0] != '\0')
        script_setText(value, call);
    else
        script_setNumber(value, (int32_t)id);
}

static void opField(struct run *r)
{
    const uint8_t field = fetch(r);
    const struct scriptEvent *event = &r->c->event;
    struct scriptValue *value = push(r);

    switch (field) {
        case SCRIPT_FIELD_OK:
            script_setNumber(value, r->c->ok ? 1 : 0);
            break;
        case SCRIPT_FIELD_ERROR:
            script_setText(value, script_errorText(r->c->error));
            break;
        case SCRIPT_FIELD_EVENT_NAME:
            script_setText(value, script_eventName(event->type));
            break;
        case SCRIPT_FIELD_EVENT_TEXT:
            script_setText(value, event->text);
            break;
        case SCRIPT_FIELD_EVENT_FROM:
            setStation(value, event->fromCall, event->from);
            break;
        case SCRIPT_FIELD_EVENT_TO:
            setStation(value, event->toCall, event->to);
            break;
        case SCRIPT_FIELD_EVENT_FREQ:
            script_setNumber(value, (int32_t)event->freq);
            break;
        case SCRIPT_FIELD_EVENT_RSSI:
            script_setNumber(value, event->rssi);
            break;
        case SCRIPT_FIELD_EVENT_KIND:
            script_setText(value, (event->kind != NULL) ? event->kind : "");
            break;
        case SCRIPT_FIELD_EVENT_VALUE:
            script_setNumber(value, event->value);
            break;
        default:
            r->ops->field(r->ctx, field, value);
            break;
    }
}

static void opText(struct run *r)
{
    struct scriptValue *value = push(r);
    const uint8_t len = fetch(r);

    memcpy(value->text, &r->job->program->code[r->c->pc], len);
    value->text[len] = '\0';
    value->isText = true;
    r->c->pc += len;
}

/*
 * A value of the request, by its name; "" for a script that makes no page.
 */
static void opForm(struct run *r)
{
    char name[SCRIPT_FORM_NAME_SIZE];

    opText(r);
    struct scriptValue *value = pop(r);
    strcpy(name, value->text);
    value->text[0] = '\0';
    if (r->ops->form != NULL)
        r->ops->form(r->ctx, name, value);
    push(r);
}

static void opArg(struct run *r)
{
    struct scriptMachine *m = r->m;
    struct scriptValue *value = pop(r);

    makeText(value);
    const size_t size = strlen(value->text) + 1;
    if ((m->argLen + size) > sizeof(m->args)) {
        failRun(r, -EINVAL, "arguments too long");
        return;
    }

    memcpy(m->args + m->argLen, value->text, size);
    m->argLen += size;
}

static void opRun(struct run *r)
{
    const uint8_t cmd = fetch(r);
    const uint8_t argc = fetch(r);
    const bool try = (fetch(r) != 0);
    const int ret = r->ops->command(r->ctx, cmd, r->m->args, argc);

    r->m->argLen = 0;
    r->c->ok = (ret >= 0);
    r->c->error = (ret < 0) ? ret : 0;
    if ((ret < 0) && !try)
        failRun(r, ret, script_errorText(ret));

    // The rest of an IF goes on; the next statement waits for a step
    r->stop = true;
}

static void sleepUntil(struct run *r, const uint32_t ms)
{
    if (ms == 0)
        return;

    r->c->until = r->now + ms;
    r->c->state = CONTEXT_DELAY;
    r->stop = true;
}

static void opOutput(struct run *r)
{
    const uint8_t out = fetch(r);
    struct scriptValue *value = pop(r);

    makeText(value);
    sleepUntil(r, r->ops->output(r->ctx, out, value->text));
}

static void opDelay(struct run *r)
{
    const int32_t ms = popNumber(r);

    if (r->ret > 0)
        sleepUntil(r, (ms > 0) ? ms : 0);
}

static void opSignal(struct run *r)
{
    const int32_t ms = popNumber(r);
    const int32_t hz = popNumber(r);

    if (r->ret > 0)
        r->ops->signal(r->ctx, hz, ms);
}

static void opCall(struct run *r)
{
    const uint16_t address = fetch16(r);

    if (r->c->depth == SCRIPT_CALLS_MAX) {
        failRun(r, -EINVAL, "calls nested too deep");
        return;
    }
    r->c->calls[r->c->depth++] = r->c->pc;
    r->c->pc = address;
}

/*
 * Note a handler block and go on after it. They are outside other blocks, so
 * each is reached once and the compiler's count holds.
 */
static void opHandler(struct run *r)
{
    struct scriptJob *job = r->job;
    struct handler h = { .kind = fetch(r) };

    h.argument = fetch32(r);
    const uint16_t after = fetch16(r);
    h.address = r->c->pc;
    h.due = r->now + h.argument;
    r->c->pc = after;

    // An event from now on: those before were not for this script
    if (job->count == 0)
        job->seen = r->m->events.next;
    job->handlers[job->count++] = h;
}

/*
 * The next event kept from number *seen on, NULL if there is none.
 */
static const struct scriptEvent *nextEvent(const struct scriptEvents *events,
                                           uint32_t *seen)
{
    if (*seen == events->next)
        return NULL;
    if ((events->next - *seen) > SCRIPT_EVENTS)
        *seen = events->next - SCRIPT_EVENTS;

    return &events->ring[*seen % SCRIPT_EVENTS];
}

static bool eventMatches(const struct scriptEvent *event, const uint32_t type)
{
    return (type == SCRIPT_EVT_ANY) || (event->type == type);
}

static bool passed(const uint32_t now, const uint32_t time)
{
    return (int32_t)(now - time) >= 0;
}

static void opWaitBegin(struct run *r)
{
    struct context *c = r->c;

    c->timeout = (fetch(r) != 0);
    if (c->timeout) {
        const int32_t ms = popNumber(r);
        c->until = r->now + ((ms > 0) ? ms : 0);
    }
    c->seen = r->m->events.next;
}

/*
 * Take the next event of the type, or stay at this instruction.
 */
static void opWait(struct run *r)
{
    struct context *c = r->c;
    const uint16_t here = c->pc - 1;
    const uint8_t type = fetch(r);
    const struct scriptEvent *event;

    c->state = CONTEXT_RUNNING;
    while ((event = nextEvent(&r->m->events, &c->seen)) != NULL) {
        c->seen++;
        if (eventMatches(event, type)) {
            c->event = *event;
            c->ok = true;
            c->error = 0;
            return;
        }
    }

    if (c->timeout && passed(r->now, c->until)) {
        c->ok = false;
        c->error = -ETIMEDOUT;
        return;
    }

    c->pc = here;
    c->state = CONTEXT_WAIT;
    r->stop = true;
}

static void opLoopNext(struct run *r)
{
    int32_t *counter = &r->job->loops[fetch(r)];
    const uint16_t done = fetch16(r);

    if (*counter <= 0)
        r->c->pc = done;
    else
        (*counter)--;
}

static void endContext(struct run *r)
{
    r->c->state = CONTEXT_ENDED;
    r->stop = true;
}

static void execute(struct run *r, const uint8_t op)
{
    struct context *c = r->c;
    uint8_t index;

    switch (op) {
        case SCRIPT_OP_LINE:
            c->line = fetch16(r);
            break;
        case SCRIPT_OP_NUMBER:
            script_setNumber(push(r), (int32_t)fetch32(r));
            break;
        case SCRIPT_OP_TEXT:
            opText(r);
            break;
        case SCRIPT_OP_VAR:
            *push(r) = r->job->vars[fetch(r)];
            break;
        case SCRIPT_OP_FIELD:
            opField(r);
            break;
        case SCRIPT_OP_SETTING:
            r->ops->setting(r->ctx, fetch16(r), push(r));
            break;
        case SCRIPT_OP_FORM:
            opForm(r);
            break;
        case SCRIPT_OP_STORE:
            index = fetch(r);
            r->job->vars[index] = *pop(r);
            break;
        case SCRIPT_OP_NOT:
            opNot(r);
            break;
        case SCRIPT_OP_NEG:
            opNegate(r);
            break;
        case SCRIPT_OP_JUMP:
            c->pc = fetch16(r);
            break;
        case SCRIPT_OP_JUMP_FALSE: {
            const uint16_t address = fetch16(r);
            if (isTrue(pop(r)) == false)
                c->pc = address;
            break;
        }
        case SCRIPT_OP_LOOP_SET:
            index = fetch(r);
            r->job->loops[index] = popNumber(r);
            break;
        case SCRIPT_OP_LOOP_NEXT:
            opLoopNext(r);
            break;
        case SCRIPT_OP_CALL:
            opCall(r);
            break;
        case SCRIPT_OP_RETURN:
            c->pc = c->calls[--c->depth];
            break;
        case SCRIPT_OP_HANDLER:
            opHandler(r);
            break;
        case SCRIPT_OP_ARG:
            opArg(r);
            break;
        case SCRIPT_OP_RUN:
            opRun(r);
            break;
        case SCRIPT_OP_OUTPUT:
            opOutput(r);
            break;
        case SCRIPT_OP_SIGNAL:
            opSignal(r);
            break;
        case SCRIPT_OP_DELAY:
            opDelay(r);
            break;
        case SCRIPT_OP_WAIT_BEGIN:
            opWaitBegin(r);
            break;
        case SCRIPT_OP_WAIT:
            opWait(r);
            break;
        case SCRIPT_OP_STOP:
            r->ret = 0;
            r->stop = true;
            break;
        case SCRIPT_OP_END:
        case SCRIPT_OP_HANDLER_END:
            endContext(r);
            break;
        default:
            if ((op >= SCRIPT_OP_ADD) && (op <= SCRIPT_OP_JOIN))
                opArithmetic(r, op);
            else
                opCompare(r, op);
            break;
    }
}

/*
 * Handlers
 */

/*
 * Mark the AT blocks whose minute came since the last look. The clock set
 * by more than a few minutes skips them.
 */
static void checkMinute(struct scriptJob *job, const uint16_t minute)
{
    const uint16_t gone = (minute + DAY_MINUTES - job->minute) % DAY_MINUTES;

    job->minute = minute;
    if ((gone == 0) || (gone > AT_LATE_MINUTES))
        return;

    for (uint8_t i = 0; i < job->count; i++) {
        struct handler *h = &job->handlers[i];
        const uint32_t ago = (minute + DAY_MINUTES - h->argument) % DAY_MINUTES;
        if ((h->kind == SCRIPT_HANDLER_AT) && (ago < gone))
            h->pending = true;
    }
}

static void checkPeriods(struct scriptJob *job, const uint32_t now)
{
    for (uint8_t i = 0; i < job->count; i++) {
        struct handler *h = &job->handlers[i];
        if ((h->kind != SCRIPT_HANDLER_EVERY) || !passed(now, h->due))
            continue;

        h->pending = true;
        h->due += h->argument;
        // Late by whole periods: they are not caught up
        if (passed(now, h->due))
            h->due = now + h->argument;
    }
}

static void startBlock(struct scriptJob *job, const struct handler *h,
                       const struct scriptEvent *event)
{
    struct context *c = &job->block;

    c->pc = h->address;
    c->state = CONTEXT_RUNNING;
    c->depth = 0;
    c->ok = true;
    c->error = 0;
    if (event != NULL)
        c->event = *event;
}

/*
 * Start the block of the next event with one, or of a time that came.
 */
static void startHandler(struct scriptJob *job,
                         const struct scriptEvents *events)
{
    const struct scriptEvent *event;

    for (uint8_t i = 0; i < job->count; i++) {
        struct handler *h = &job->handlers[i];
        if (h->pending) {
            h->pending = false;
            startBlock(job, h, NULL);
            return;
        }
    }

    const uint32_t before = job->seen;
    while ((event = nextEvent(events, &job->seen)) != NULL) {
        if (job->seen != before)
            job->scanned = 0;
        while (job->scanned < job->count) {
            const struct handler *h = &job->handlers[job->scanned++];
            if ((h->kind == SCRIPT_HANDLER_EVENT)
                && eventMatches(event, h->argument)) {
                startBlock(job, h, event);
                return;
            }
        }
        job->scanned = 0;
        job->seen++;
    }
}

/*
 * What runs now: a block, else the main program, or NULL.
 */
static struct context *chooseContext(struct scriptJob *job,
                                     const struct scriptEvents *events,
                                     const struct scriptClock *clock)
{
    checkMinute(job, clock->minute);
    checkPeriods(job, clock->now);

    if (job->block.state == CONTEXT_ENDED) {
        // Blocks run while the main program waits, or after it
        if ((job->main.state != CONTEXT_RUNNING) && (job->count > 0))
            startHandler(job, events);
        if (job->block.state == CONTEXT_ENDED)
            return &job->main;
    }

    return &job->block;
}

struct scriptJob *script_newJob(struct scriptProgram *program)
{
    const size_t loops = program->loops * sizeof(int32_t);
    struct scriptJob *job = calloc(
        1, sizeof(*job) + loops + program->vars * sizeof(struct scriptValue));

    if (job == NULL)
        return NULL;

    job->program = program;
    job->vars = (struct scriptValue *)&job->loops[program->loops];
    job->main.ok = true;
    job->block.state = CONTEXT_ENDED;
    return job;
}

void script_freeJob(struct scriptJob *job)
{
    if (job == NULL)
        return;

    free(job->program);
    free(job);
}

int script_step(struct scriptJob *job, struct scriptMachine *machine,
                const struct script_ops *ops, void *ctx,
                const struct scriptClock *clock, struct scriptError *error)
{
    if (job->started == false) {
        job->started = true;
        job->minute = clock->minute;
    }

    struct run r = {
        .job = job,
        .m = machine,
        .ops = ops,
        .ctx = ctx,
        .c = chooseContext(job, &machine->events, clock),
        .error = error,
        .now = clock->now,
        .ret = 1,
    };

    if (r.c->state == CONTEXT_ENDED)
        return (job->count > 0) ? 1 : 0;
    if (r.c->state == CONTEXT_DELAY) {
        if (passed(clock->now, r.c->until) == false)
            return 1;
        r.c->state = CONTEXT_RUNNING;
    }

    // Always up to the end of a statement: the stack is the next script's
    uint16_t budget = SCRIPT_BUDGET;
    while ((r.ret > 0)
           && ((r.stop == false) || (r.c->state == CONTEXT_RUNNING))) {
        const uint8_t op = job->program->code[r.c->pc];
        if ((op == SCRIPT_OP_LINE) && (r.stop || (budget == 0)))
            break;
        r.c->pc++;
        execute(&r, op);
        if (budget > 0)
            budget--;
    }
    machine->depth = 0;
    machine->argLen = 0;

    return r.ret;
}

void script_addEvent(struct scriptEvents *events,
                     const struct scriptEvent *event)
{
    events->ring[events->next % SCRIPT_EVENTS] = *event;
    events->next++;
}

const char *script_errorText(const int error)
{
    switch (-error) {
        case 0:
            return "";
        case EACCES:
            return "access denied";
        case EPERM:
            return "not possible now";
        case EINVAL:
            return "bad argument";
        case ERANGE:
            return "out of range";
        case EBUSY:
            return "busy";
        case EAGAIN:
            return "share of time used up";
        case ENOENT:
            return "not found";
        case ENOTSUP:
            return "not on this radio";
        case ENOMEM:
            return "out of memory";
        case ETIMEDOUT:
            return "timeout";
        default:
            return "failed";
    }
}
