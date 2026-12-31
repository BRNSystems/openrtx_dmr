/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/script.h"
#include "core/script_cmd.h"
#include "core/script_code.h"
#include "core/script_guard.h"
#include "core/settings_table.h"
#include "core/utils.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define NAME_SIZE 12 ///< Variable or function name, with the NUL.
#define FUNCTIONS_MAX 8
#define PARAMS_MAX 4
#define BLOCKS_MAX 8
#define OPERATORS_MAX 12 ///< Operators waiting for their right side.
#define CODE_STEP 256    ///< Growth of the code buffer.
#define READ_SIZE 64
#define MS_PER_S 1000
#define SECONDS_MAX 604800 ///< A week.
#define EVERY_MIN_MS 1000
#define BEEP_HZ 1000
#define BEEP_MS 200
#define LED_MS 3000
#define NUMBER_DIGITS 9 ///< Digits that always fit in an int32_t.
#define PAREN 0xFF      ///< Open parenthesis among the operators.

enum blockKind {
    BLOCK_IF,
    BLOCK_ELSE,
    BLOCK_LOOP,
    BLOCK_FUNCTION,
    BLOCK_HANDLER,
};

/*
 * An open block. Jumps whose target is not known yet form a chain: each
 * operand holds the place of the one before, 0 ends it.
 */
struct block {
    uint16_t start; ///< Where a loop repeats.
    uint16_t next;  ///< Jumps to the next branch, or past the block.
    uint16_t exits; ///< Jumps to its end.
    uint8_t kind;   ///< enum blockKind.
};

struct function {
    char name[NAME_SIZE];
    uint16_t address;
    uint8_t params[PARAMS_MAX]; ///< Their variables.
    uint8_t count;              ///< Parameters.
};

struct compiler {
    const struct scriptSource *source;
    struct scriptProgram *program;
    struct scriptError *error;
    const char *p; ///< Where in the line.
    size_t len;    ///< Bytes of code.
    size_t size;   ///< Room for code.
    size_t inPos;
    size_t inLen;
    int ret; ///< The first error, 0 without one.
    uint16_t line;
    uint8_t vars;
    uint8_t loops;
    uint8_t functions;
    uint8_t blocks;
    uint8_t handlers;
    uint8_t depth; ///< Values on the stack here.
    char names[SCRIPT_VARS_MAX][NAME_SIZE];
    struct function function[FUNCTIONS_MAX];
    struct block block[BLOCKS_MAX];
    char in[READ_SIZE];
    char text[SCRIPT_LINE_SIZE]; ///< The line.
    char piece[SCRIPT_TEXT_SIZE];
};

static const char *const eventNames[SCRIPT_EVT_COUNT] = {
    [SCRIPT_EVT_ANY] = "any",
    [SCRIPT_EVT_MESSAGE] = "message",
    [SCRIPT_EVT_SIGNAL] = "signal",
    [SCRIPT_EVT_SIGNAL_END] = "signal_end",
    [SCRIPT_EVT_CALL] = "call",
    [SCRIPT_EVT_CALL_END] = "call_end",
    [SCRIPT_EVT_CALLER] = "caller",
    [SCRIPT_EVT_TX] = "tx",
    [SCRIPT_EVT_TX_END] = "tx_end",
    [SCRIPT_EVT_APRS] = "aprs",
    [SCRIPT_EVT_CHANNEL] = "channel",
    [SCRIPT_EVT_SCAN] = "scan",
    [SCRIPT_EVT_DUAL] = "dual",
    [SCRIPT_EVT_RECORD] = "record",
    [SCRIPT_EVT_BATTERY] = "battery",
    [SCRIPT_EVT_GPS_FIX] = "gps_fix",
    [SCRIPT_EVT_GPS_LOST] = "gps_lost",
    [SCRIPT_EVT_KEY] = "key",
    [SCRIPT_EVT_POWER_OFF] = "power_off",
    [SCRIPT_EVT_POWER_ON] = "power_on",
    [SCRIPT_EVT_STANDBY] = "standby",
    [SCRIPT_EVT_OOK] = "ook",
    [SCRIPT_EVT_OVER] = "over",
    [SCRIPT_EVT_FILE] = "file",
    [SCRIPT_EVT_PICTURE] = "picture",
    [SCRIPT_EVT_DATA] = "data",
};

static const char *const fieldNames[SCRIPT_FIELD_COUNT] = {
    [SCRIPT_FIELD_OK] = "ok",
    [SCRIPT_FIELD_ERROR] = "error",
    [SCRIPT_FIELD_RSSI] = "rssi",
    [SCRIPT_FIELD_FREQ] = "freq",
    [SCRIPT_FIELD_TXFREQ] = "txfreq",
    [SCRIPT_FIELD_MODE] = "mode",
    [SCRIPT_FIELD_POWER] = "power",
    [SCRIPT_FIELD_CHANNEL] = "channel",
    [SCRIPT_FIELD_VOLUME] = "volume",
    [SCRIPT_FIELD_CHARGE] = "charge",
    [SCRIPT_FIELD_BATTERY] = "battery",
    [SCRIPT_FIELD_TX] = "tx",
    [SCRIPT_FIELD_SCAN] = "scan",
    [SCRIPT_FIELD_UPTIME] = "uptime",
    [SCRIPT_FIELD_HOUR] = "hour",
    [SCRIPT_FIELD_MINUTE] = "minute",
    [SCRIPT_FIELD_SECOND] = "second",
    [SCRIPT_FIELD_DAY] = "day",
    [SCRIPT_FIELD_MONTH] = "month",
    [SCRIPT_FIELD_YEAR] = "year",
    [SCRIPT_FIELD_WEEKDAY] = "weekday",
    [SCRIPT_FIELD_FIX] = "fix",
    [SCRIPT_FIELD_LAT] = "lat",
    [SCRIPT_FIELD_LON] = "lon",
    [SCRIPT_FIELD_ALTITUDE] = "altitude",
    [SCRIPT_FIELD_SPEED] = "speed",
    [SCRIPT_FIELD_SATS] = "sats",
    [SCRIPT_FIELD_HEAP] = "heap",
    [SCRIPT_FIELD_EVENT_NAME] = "name",
    [SCRIPT_FIELD_EVENT_TEXT] = "text",
    [SCRIPT_FIELD_EVENT_FROM] = "from",
    [SCRIPT_FIELD_EVENT_TO] = "to",
    [SCRIPT_FIELD_EVENT_FREQ] = "freq",
    [SCRIPT_FIELD_EVENT_RSSI] = "rssi",
    [SCRIPT_FIELD_EVENT_KIND] = "kind",
    [SCRIPT_FIELD_EVENT_VALUE] = "value",
};

static const struct {
    const char *text;
    uint8_t op;
    uint8_t priority;
} operators[] = {
    { "OR", SCRIPT_OP_OR, 1 },
    { "AND", SCRIPT_OP_AND, 2 },
    { "==", SCRIPT_OP_EQ, 4 },
    { "!=", SCRIPT_OP_NE, 4 },
    { "<=", SCRIPT_OP_LE, 4 },
    { ">=", SCRIPT_OP_GE, 4 },
    { "<", SCRIPT_OP_LT, 4 },
    { ">", SCRIPT_OP_GT, 4 },
    { "CONTAINS", SCRIPT_OP_CONTAINS, 4 },
    { "STARTS", SCRIPT_OP_STARTS, 4 },
    { "+", SCRIPT_OP_ADD, 5 },
    { "-", SCRIPT_OP_SUB, 5 },
    { "*", SCRIPT_OP_MUL, 6 },
    { "/", SCRIPT_OP_DIV, 6 },
    { "%", SCRIPT_OP_MOD, 6 },
};

#define PRIORITY_NOT 3
#define PRIORITY_NEG 7

const char *script_eventName(const uint8_t type)
{
    return eventNames[type];
}

static void failWith(struct compiler *c, const int ret, const char *text)
{
    if (c->ret != 0)
        return;

    c->ret = ret;
    c->error->text = text;
    c->error->line = c->line;
}

static void fail(struct compiler *c, const char *text)
{
    failWith(c, -EINVAL, text);
}

/*
 * Characters
 */

static bool isDigit(const char ch)
{
    return (ch >= '0') && (ch <= '9');
}

static bool isNameChar(const char ch)
{
    return ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z'))
        || (ch == '_') || isDigit(ch);
}

static bool isBlank(const char ch)
{
    return (ch == ' ') || (ch == '\t');
}

static void skipBlanks(struct compiler *c)
{
    while (isBlank(*c->p))
        c->p++;
}

static bool atEnd(struct compiler *c)
{
    skipBlanks(c);
    return *c->p == '\0';
}

static size_t nameLength(const char *text)
{
    size_t len = 0;

    while (isNameChar(text[len]))
        len++;

    return len;
}

/*
 * Take a word if the line goes on with it.
 */
static bool takeWord(struct compiler *c, const char *word)
{
    const size_t len = strlen(word);

    skipBlanks(c);
    if ((strncmp(c->p, word, len) != 0) || isNameChar(c->p[len]))
        return false;

    c->p += len;
    return true;
}

static bool sameName(const char *name, const char *text, const size_t len)
{
    return (strncmp(name, text, len) == 0) && (name[len] == '\0');
}

/*
 * Bytecode
 */

static void emit(struct compiler *c, const uint8_t byte)
{
    if (c->ret != 0)
        return;

    if (c->len == c->size) {
        const size_t size = c->size + CODE_STEP;
        if (size > SCRIPT_CODE_MAX) {
            failWith(c, -EFBIG, "script too long");
            return;
        }

        void *grown = realloc(c->program, sizeof(struct scriptProgram) + size);
        if (grown == NULL) {
            failWith(c, -ENOMEM, "out of memory");
            return;
        }
        c->program = grown;
        c->size = size;
    }

    c->program->code[c->len++] = byte;
}

static void emit16(struct compiler *c, const uint16_t value)
{
    emit(c, value & 0xFF);
    emit(c, value >> 8);
}

static void emit32(struct compiler *c, const uint32_t value)
{
    emit16(c, value & 0xFFFF);
    emit16(c, value >> 16);
}

static void emitOp(struct compiler *c, const uint8_t op, const uint8_t operand)
{
    emit(c, op);
    emit(c, operand);
}

static void pushed(struct compiler *c)
{
    c->depth++;
    if (c->depth > SCRIPT_STACK_MAX)
        fail(c, "expression too deep");
}

static void emitNumber(struct compiler *c, const int32_t number)
{
    emit(c, SCRIPT_OP_NUMBER);
    emit32(c, (uint32_t)number);
    pushed(c);
}

static void emitString(struct compiler *c, const uint8_t op, const char *text,
                       const size_t len)
{
    emitOp(c, op, len);
    for (size_t i = 0; i < len; i++)
        emit(c, (uint8_t)text[i]);
    pushed(c);
}

static void emitText(struct compiler *c, const char *text, const size_t len)
{
    emitString(c, SCRIPT_OP_TEXT, text, len);
}

/*
 * An instruction that takes two values and leaves one.
 */
static void emitJoining(struct compiler *c, const uint8_t op)
{
    emit(c, op);
    c->depth--;
}

static void emitLine(struct compiler *c)
{
    emit(c, SCRIPT_OP_LINE);
    emit16(c, c->line);
}

/*
 * The address operand of a jump, linked into a chain.
 */
static void emitChained(struct compiler *c, uint16_t *chain)
{
    const uint16_t place = c->len;

    emit16(c, *chain);
    *chain = place;
}

static void emitJump(struct compiler *c, const uint8_t op, uint16_t *chain)
{
    emit(c, op);
    emitChained(c, chain);
    if (op == SCRIPT_OP_JUMP_FALSE)
        c->depth--;
}

/*
 * Let the jumps of a chain end here.
 */
static void patch(struct compiler *c, uint16_t *chain)
{
    uint16_t place = *chain;

    *chain = 0;
    while ((c->ret == 0) && (place != 0)) {
        uint8_t *operand = &c->program->code[place];
        place = getLe16(operand);
        putLe16(operand, c->len);
    }
}

/*
 * Names
 */

static int findVariable(struct compiler *c, const char *name, const size_t len)
{
    for (uint8_t i = 0; i < c->vars; i++) {
        if (sameName(c->names[i], name, len))
            return i;
    }

    return -ENOENT;
}

static int findField(const char *name, const size_t len, const uint8_t first,
                     const uint8_t end)
{
    for (uint8_t i = first; i < end; i++) {
        if (sameName(fieldNames[i], name, len))
            return i;
    }

    return -ENOENT;
}

/*
 * The variable named next in the line, made if it is new.
 */
static uint8_t takeVariable(struct compiler *c)
{
    skipBlanks(c);
    const char *name = c->p;
    const size_t len = nameLength(name);

    c->p += len;
    if ((len == 0) || isDigit(name[0])) {
        fail(c, "a name is missing");
        return 0;
    }
    if (len >= NAME_SIZE) {
        fail(c, "name too long");
        return 0;
    }
    if ((findField(name, len, 0, SCRIPT_FIELD_EVENT_NAME) >= 0)
        || sameName("event", name, len) || sameName("setting", name, len)) {
        fail(c, "the radio has a value of that name");
        return 0;
    }

    const int found = findVariable(c, name, len);
    if (found >= 0)
        return found;
    if (c->vars == SCRIPT_VARS_MAX) {
        fail(c, "too many variables");
        return 0;
    }

    memcpy(c->names[c->vars], name, len);
    return c->vars++;
}

static uint8_t takeEvent(struct compiler *c)
{
    skipBlanks(c);
    const char *name = c->p;
    const size_t len = nameLength(name);

    c->p += len;
    for (uint8_t i = 0; i < SCRIPT_EVT_COUNT; i++) {
        if (sameName(eventNames[i], name, len))
            return i;
    }

    fail(c, "unknown event");
    return 0;
}

/*
 * The part of a name after its point: $event.text, $setting.volume_lock.
 */
static void memberReference(struct compiler *c, const bool event)
{
    const char *name = ++c->p;
    const size_t len = nameLength(name);

    c->p += len;
    if (event) {
        const int field = findField(name, len, SCRIPT_FIELD_EVENT_NAME,
                                    SCRIPT_FIELD_COUNT);
        if (field < 0)
            fail(c, "an event has no such value");
        emitOp(c, SCRIPT_OP_FIELD, field);
    } else {
        const uint16_t id = settings_find(name, len);
        if (scriptGuard_settingReadable(id) == false)
            fail(c, "unknown setting");
        emit(c, SCRIPT_OP_SETTING);
        emit16(c, id);
    }
    pushed(c);
}

/*
 * A value of the request of a web page: $form.name.
 */
static void formReference(struct compiler *c)
{
    const char *name = ++c->p;
    const size_t len = nameLength(name);

    c->p += len;
    if ((len == 0) || (len >= SCRIPT_FORM_NAME_SIZE)) {
        fail(c, "bad name after $form.");
        return;
    }
    emitString(c, SCRIPT_OP_FORM, name, len);
}

/*
 * Push the value named after a '$'.
 */
static void reference(struct compiler *c)
{
    const char *name = c->p;
    const size_t len = nameLength(name);
    const bool event = sameName("event", name, len);

    c->p += len;
    if ((*c->p == '.') && (event || sameName("setting", name, len))) {
        memberReference(c, event);
        return;
    }

    const int variable = findVariable(c, name, len);
    const int field = findField(name, len, 0, SCRIPT_FIELD_EVENT_NAME);
    // Not a word of the radio: scripts may have a variable of that name
    if ((variable < 0) && (*c->p == '.') && sameName("form", name, len)) {
        formReference(c);
        return;
    }
    if (variable >= 0)
        emitOp(c, SCRIPT_OP_VAR, variable);
    else if (field >= 0)
        emitOp(c, SCRIPT_OP_FIELD, field);
    else
        fail(c, "unknown name");
    pushed(c);
}

/*
 * A whole number without sign.
 */
static int32_t takeNumber(struct compiler *c)
{
    uint32_t number = 0;

    while (isDigit(*c->p)) {
        const uint8_t digit = *c->p++ - '0';
        if (number > ((uint32_t)(INT32_MAX - digit) / 10U)) {
            fail(c, "number too large");
            return 0;
        }
        number = number * 10U + digit;
    }

    return (int32_t)number;
}

/*
 * Expressions: operators wait on a stack of their own until one of no
 * higher priority follows, so nested parentheses take no stack of the
 * thread.
 */

struct operatorStack {
    struct {
        uint8_t op;
        uint8_t priority;
    } items[OPERATORS_MAX];
    uint8_t count;
    uint8_t parens;
};

static void holdOperator(struct compiler *c, struct operatorStack *s,
                         const uint8_t op, const uint8_t priority)
{
    if (s->count == OPERATORS_MAX) {
        fail(c, "expression too long");
        return;
    }

    s->items[s->count].op = op;
    s->items[s->count].priority = priority;
    s->count++;
}

/*
 * Write the waiting operators of at least this priority, up to an open
 * parenthesis.
 */
static void releaseOperators(struct compiler *c, struct operatorStack *s,
                             const uint8_t priority)
{
    while (s->count > 0) {
        const uint8_t op = s->items[s->count - 1].op;
        if ((op == PAREN) || (s->items[s->count - 1].priority < priority))
            return;

        s->count--;
        if ((op == SCRIPT_OP_NOT) || (op == SCRIPT_OP_NEG))
            emit(c, op);
        else
            emitJoining(c, op);
    }
}

static void quotedOperand(struct compiler *c)
{
    const char quote = *c->p++;
    const char *end = strchr(c->p, quote);

    if (end == NULL) {
        fail(c, "a quote is missing");
        return;
    }
    if ((end - c->p) >= SCRIPT_TEXT_SIZE)
        fail(c, "text too long");

    emitText(c, c->p, end - c->p);
    c->p = end + 1;
}

/*
 * What may stand before an operator. Returns whether the operand is
 * complete, false after a prefix.
 */
static bool operand(struct compiler *c, struct operatorStack *s)
{
    skipBlanks(c);
    const char ch = *c->p;

    if (ch == '(') {
        c->p++;
        s->parens++;
        holdOperator(c, s, PAREN, 0);
        return false;
    }
    if (ch == '-') {
        c->p++;
        holdOperator(c, s, SCRIPT_OP_NEG, PRIORITY_NEG);
        return false;
    }
    if (takeWord(c, "NOT")) {
        holdOperator(c, s, SCRIPT_OP_NOT, PRIORITY_NOT);
        return false;
    }

    if (isDigit(ch)) {
        emitNumber(c, takeNumber(c));
    } else if ((ch == '"') || (ch == '\'')) {
        quotedOperand(c);
    } else if (ch == '$') {
        c->p++;
        reference(c);
    } else {
        fail(c, "a value is missing");
    }

    return true;
}

/*
 * The operator next in the line. Returns whether there is one.
 */
static bool binaryOperator(struct compiler *c, struct operatorStack *s)
{
    skipBlanks(c);
    for (size_t i = 0; i < ARRAY_SIZE(operators); i++) {
        const char *text = operators[i].text;
        const size_t len = strlen(text);
        if (strncmp(c->p, text, len) != 0)
            continue;
        if (isNameChar(text[0]) && isNameChar(c->p[len]))
            continue;

        c->p += len;
        releaseOperators(c, s, operators[i].priority);
        holdOperator(c, s, operators[i].op, operators[i].priority);
        return true;
    }

    return false;
}

/*
 * Close the parentheses next in the line, as many as are open.
 */
static void closeParens(struct compiler *c, struct operatorStack *s)
{
    skipBlanks(c);
    while ((*c->p == ')') && (s->parens > 0)) {
        c->p++;
        s->parens--;
        releaseOperators(c, s, 0);
        s->count--;
        skipBlanks(c);
    }
}

/*
 * An expression: the rest of the line, or with group one in parentheses.
 */
static void expression(struct compiler *c, const bool group)
{
    struct operatorStack s = { .count = 0 };
    bool more = true;

    while (more && (c->ret == 0)) {
        while ((c->ret == 0) && (operand(c, &s) == false))
            ;
        // A parenthesis too many was counted, but not held
        if (c->ret != 0)
            break;
        closeParens(c, &s);
        if (group && (s.parens == 0))
            break;
        more = binaryOperator(c, &s);
    }

    if (s.parens > 0)
        fail(c, "a ) is missing");
    releaseOperators(c, &s, 0);
    if ((group == false) && (atEnd(c) == false))
        fail(c, "unexpected text");
}

/*
 * Words of a statement
 */

/*
 * The next bytes of a word as text, up to a '$', a quote or its end.
 */
static size_t literalPiece(struct compiler *c, char *quote)
{
    size_t len = 0;

    while (*c->p != '\0') {
        const char ch = *c->p;
        if ((*quote == '\0') && isBlank(ch))
            break;
        if ((*quote != '\0') ? (ch == *quote) : ((ch == '"') || (ch == '\''))) {
            *quote = (*quote != '\0') ? '\0' : ch;
            c->p++;
            continue;
        }
        if ((ch == '$') && (*quote != '\'')) {
            if (c->p[1] != '$')
                break;
            c->p++;
        }
        if (len == (SCRIPT_TEXT_SIZE - 1)) {
            fail(c, "text too long");
            break;
        }
        c->piece[len++] = *c->p++;
    }

    return len;
}

static bool numberWord(struct compiler *c)
{
    const char *p = c->p;
    size_t digits = 0;

    while (isDigit(p[digits]))
        digits++;

    return (digits > 0) && (digits <= NUMBER_DIGITS)
        && ((digits == 1) || (p[0] != '0'))
        && ((p[digits] == '\0') || isBlank(p[digits]));
}

/*
 * Push the value of a word: a number, one value, an expression in
 * parentheses, or its pieces joined to a text.
 */
static void word(struct compiler *c)
{
    char quote = '\0';
    bool first = true;

    skipBlanks(c);
    if (*c->p == '(') {
        expression(c, true);
        return;
    }
    if (numberWord(c)) {
        emitNumber(c, takeNumber(c));
        return;
    }

    do {
        const size_t len = literalPiece(c, &quote);
        const bool value = (*c->p == '$');
        if ((len > 0) || (first && !value)) {
            emitText(c, c->piece, len);
            if (first == false)
                emitJoining(c, SCRIPT_OP_JOIN);
            first = false;
        }
        if (value) {
            c->p++;
            reference(c);
            if (first == false)
                emitJoining(c, SCRIPT_OP_JOIN);
            first = false;
        }
    } while ((c->ret == 0) && (*c->p != '\0')
             && ((quote != '\0') || !isBlank(*c->p)));

    if (quote != '\0')
        fail(c, "a quote is missing");
}

/*
 * Push the rest of the line as one text, a blank between its words.
 */
static void words(struct compiler *c)
{
    bool first = true;

    while ((c->ret == 0) && (first || !atEnd(c))) {
        if (first == false) {
            emitText(c, " ", 1);
            emitJoining(c, SCRIPT_OP_JOIN);
        }
        word(c);
        if (first == false)
            emitJoining(c, SCRIPT_OP_JOIN);
        first = false;
    }
}

/*
 * A time in seconds, written with decimals, as ms.
 */
static uint32_t takeSeconds(struct compiler *c)
{
    const uint32_t seconds = takeNumber(c);
    uint32_t ms = 0;

    if (*c->p == '.') {
        c->p++;
        for (uint32_t unit = MS_PER_S / 10; isDigit(*c->p); c->p++) {
            ms += (*c->p - '0') * unit;
            unit /= 10;
        }
    }
    if (seconds > SECONDS_MAX)
        fail(c, "time too long");
    if ((*c->p != '\0') && !isBlank(*c->p))
        fail(c, "a time in seconds is expected");

    return seconds * MS_PER_S + ms;
}

/*
 * Push a time as ms.
 */
static void seconds(struct compiler *c)
{
    skipBlanks(c);
    if (isDigit(*c->p)) {
        emitNumber(c, takeSeconds(c));
        return;
    }
    if ((*c->p != '(') && (*c->p != '$')) {
        fail(c, "a time in seconds is expected");
        return;
    }

    word(c);
    emitNumber(c, MS_PER_S);
    emitJoining(c, SCRIPT_OP_MUL);
}

/*
 * Commands
 */

static void command(struct compiler *c, const bool try)
{
    skipBlanks(c);
    const char *name = c->p;
    size_t len = 0;
    while ((name[len] != '\0') && !isBlank(name[len]))
        len++;

    const int cmd = scriptCmd_find(name, len);
    if (cmd < 0) {
        fail(c, "unknown command");
        return;
    }

    c->p += len;
    uint8_t count = 0;
    while ((c->ret == 0) && !atEnd(c)) {
        word(c);
        emit(c, SCRIPT_OP_ARG);
        c->depth--;
        count++;
    }
    if (scriptCmd_countOk(cmd, count) == false)
        fail(c, "wrong number of arguments");

    emitOp(c, SCRIPT_OP_RUN, cmd);
    emit(c, count);
    emit(c, try ? 1 : 0);
}

/*
 * Push the condition of an IF: an expression, or whether a command
 * succeeded.
 */
static void condition(struct compiler *c)
{
    skipBlanks(c);
    const char *start = c->p;
    if ((*start == '(') || (*start == '$') || takeWord(c, "NOT")) {
        c->p = start;
        expression(c, false);
        return;
    }

    command(c, true);
    emitOp(c, SCRIPT_OP_FIELD, SCRIPT_FIELD_OK);
    pushed(c);
}

/*
 * Statements
 */

static struct block *openBlock(struct compiler *c, const uint8_t kind)
{
    if (c->blocks == BLOCKS_MAX) {
        fail(c, "blocks nested too deep");
        return &c->block[0];
    }

    struct block *b = &c->block[c->blocks++];
    *b = (struct block){ .kind = kind };
    return b;
}

static struct block *openTopBlock(struct compiler *c, const uint8_t kind)
{
    if (c->blocks != 0)
        fail(c, "only outside other blocks");

    return openBlock(c, kind);
}

static struct block *innerLoop(struct compiler *c)
{
    for (uint8_t i = c->blocks; i > 0; i--) {
        if (c->block[i - 1].kind == BLOCK_LOOP)
            return &c->block[i - 1];
    }

    fail(c, "not in a loop");
    return &c->block[0];
}

static struct block *lastBlock(struct compiler *c, const uint8_t kind)
{
    if ((c->blocks == 0) || (c->block[c->blocks - 1].kind != kind)) {
        fail(c, "without an IF");
        return &c->block[0];
    }

    return &c->block[c->blocks - 1];
}

static void jumpBack(struct compiler *c, const struct block *b)
{
    emit(c, SCRIPT_OP_JUMP);
    emit16(c, b->start);
}

static void statementSet(struct compiler *c)
{
    // The name counts from the next line on, unless it has a value already
    const uint8_t vars = c->vars;
    const uint8_t variable = takeVariable(c);
    const uint8_t after = c->vars;

    skipBlanks(c);
    if (*c->p != '=') {
        fail(c, "= is missing");
        return;
    }
    c->p++;
    c->vars = vars;
    expression(c, false);
    c->vars = after;
    emitOp(c, SCRIPT_OP_STORE, variable);
    c->depth--;
}

static void statementIf(struct compiler *c)
{
    condition(c);
    struct block *b = openBlock(c, BLOCK_IF);
    emitJump(c, SCRIPT_OP_JUMP_FALSE, &b->next);
}

static void statementElif(struct compiler *c)
{
    struct block *b = lastBlock(c, BLOCK_IF);

    emitJump(c, SCRIPT_OP_JUMP, &b->exits);
    patch(c, &b->next);
    emitLine(c);
    condition(c);
    emitJump(c, SCRIPT_OP_JUMP_FALSE, &b->next);
}

static void statementElse(struct compiler *c)
{
    struct block *b = lastBlock(c, BLOCK_IF);

    emitJump(c, SCRIPT_OP_JUMP, &b->exits);
    patch(c, &b->next);
    b->kind = BLOCK_ELSE;
}

static void statementWhile(struct compiler *c)
{
    struct block *b = openBlock(c, BLOCK_LOOP);

    b->start = c->len;
    emitLine(c);
    expression(c, false);
    emitJump(c, SCRIPT_OP_JUMP_FALSE, &b->next);
}

static void statementLoop(struct compiler *c)
{
    const bool counted = (atEnd(c) == false);
    const uint8_t counter = c->loops;

    if (counted) {
        emitLine(c);
        expression(c, false);
        emitOp(c, SCRIPT_OP_LOOP_SET, counter);
        c->depth--;
        if (counter == SCRIPT_LOOPS_MAX) {
            fail(c, "too many loops");
            return;
        }
        c->loops++;
    }

    struct block *b = openBlock(c, BLOCK_LOOP);
    b->start = c->len;
    emitLine(c);
    if (counted) {
        emitOp(c, SCRIPT_OP_LOOP_NEXT, counter);
        emitChained(c, &b->next);
    }
}

static void statementBreak(struct compiler *c)
{
    emitJump(c, SCRIPT_OP_JUMP, &innerLoop(c)->exits);
}

static void statementContinue(struct compiler *c)
{
    jumpBack(c, innerLoop(c));
}

static struct function *findFunction(struct compiler *c, const char *name,
                                     const size_t len)
{
    for (uint8_t i = 0; i < c->functions; i++) {
        if (sameName(c->function[i].name, name, len))
            return &c->function[i];
    }

    return NULL;
}

static void statementFunction(struct compiler *c)
{
    struct block *b = openTopBlock(c, BLOCK_FUNCTION);
    skipBlanks(c);
    const char *name = c->p;
    const size_t len = nameLength(name);

    c->p += len;
    if ((len == 0) || (len >= NAME_SIZE)) {
        fail(c, "a name of 1 to 11 characters is expected");
        return;
    }
    if (findFunction(c, name, len) != NULL) {
        fail(c, "function defined twice");
        return;
    }
    if (c->functions == FUNCTIONS_MAX) {
        fail(c, "too many functions");
        return;
    }

    struct function *f = &c->function[c->functions++];
    memcpy(f->name, name, len);
    while ((c->ret == 0) && !atEnd(c)) {
        if (f->count == PARAMS_MAX) {
            fail(c, "too many parameters");
            return;
        }
        f->params[f->count++] = takeVariable(c);
    }

    emitJump(c, SCRIPT_OP_JUMP, &b->next);
    f->address = c->len;
}

static void statementCall(struct compiler *c)
{
    skipBlanks(c);
    const size_t len = nameLength(c->p);
    const struct function *f = findFunction(c, c->p, len);

    if (f == NULL) {
        fail(c, "unknown function: define it above");
        return;
    }

    c->p += len;
    uint8_t count = 0;
    while ((c->ret == 0) && !atEnd(c)) {
        word(c);
        count++;
    }
    if (count != f->count)
        fail(c, "wrong number of arguments");

    for (uint8_t i = count; i > 0; i--)
        emitOp(c, SCRIPT_OP_STORE, f->params[(i - 1) % PARAMS_MAX]);
    c->depth = 0;
    emit(c, SCRIPT_OP_CALL);
    emit16(c, f->address);
}

static void statementReturn(struct compiler *c)
{
    if ((c->blocks == 0) || (c->block[0].kind != BLOCK_FUNCTION))
        fail(c, "not in a function");
    emit(c, SCRIPT_OP_RETURN);
}

static void statementDelay(struct compiler *c)
{
    seconds(c);
    emit(c, SCRIPT_OP_DELAY);
    c->depth--;
}

static void statementWait(struct compiler *c)
{
    const uint8_t event = takeEvent(c);
    const bool timeout = takeWord(c, "TIMEOUT");
    uint16_t done = 0;

    if (timeout) {
        seconds(c);
        c->depth--;
    }
    emitOp(c, SCRIPT_OP_WAIT_BEGIN, timeout ? 1 : 0);

    const uint16_t again = c->len;
    emitOp(c, SCRIPT_OP_WAIT, event);
    if (takeWord(c, "WHERE") == false)
        return;

    // Done after a timeout, else wait again until the condition is true
    emitOp(c, SCRIPT_OP_FIELD, SCRIPT_FIELD_OK);
    pushed(c);
    emitJump(c, SCRIPT_OP_JUMP_FALSE, &done);
    expression(c, false);
    emit(c, SCRIPT_OP_JUMP_FALSE);
    emit16(c, again);
    c->depth--;
    patch(c, &done);
}

static struct block *openHandler(struct compiler *c, const uint8_t kind,
                                 const uint32_t argument)
{
    struct block *b = openTopBlock(c, BLOCK_HANDLER);

    if (c->handlers == SCRIPT_HANDLERS_MAX)
        fail(c, "too many ON, EVERY and AT");
    c->handlers++;

    emitOp(c, SCRIPT_OP_HANDLER, kind);
    emit32(c, argument);
    emitChained(c, &b->next);
    return b;
}

static void statementOn(struct compiler *c)
{
    const uint8_t event = takeEvent(c);
    struct block *b = openHandler(c, SCRIPT_HANDLER_EVENT, event);

    if (takeWord(c, "WHERE")) {
        emitLine(c);
        expression(c, false);
        emitJump(c, SCRIPT_OP_JUMP_FALSE, &b->exits);
    }
}

static void statementEvery(struct compiler *c)
{
    skipBlanks(c);
    const uint32_t ms = takeSeconds(c);

    if (ms < EVERY_MIN_MS)
        fail(c, "at least a second");
    openHandler(c, SCRIPT_HANDLER_EVERY, ms);
}

static void statementAt(struct compiler *c)
{
    skipBlanks(c);
    const int32_t hour = takeNumber(c);

    if (*c->p != ':') {
        fail(c, "a time HH:MM is expected");
        return;
    }
    c->p++;
    const bool digits = isDigit(c->p[0]) && isDigit(c->p[1]);
    const int32_t minute = takeNumber(c);
    if (!digits || (hour > 23) || (minute > 59))
        fail(c, "a time HH:MM is expected");
    openHandler(c, SCRIPT_HANDLER_AT, hour * 60 + minute);
}

static void statementEnd(struct compiler *c)
{
    if (c->blocks == 0) {
        fail(c, "END without a block");
        return;
    }

    struct block *b = &c->block[--c->blocks];
    switch (b->kind) {
        case BLOCK_LOOP:
            jumpBack(c, b);
            break;
        case BLOCK_FUNCTION:
            emit(c, SCRIPT_OP_RETURN);
            break;
        case BLOCK_HANDLER:
            patch(c, &b->exits);
            emit(c, SCRIPT_OP_HANDLER_END);
            break;
        default:
            break;
    }
    patch(c, &b->next);
    patch(c, &b->exits);
}

static void statementOutput(struct compiler *c, const uint8_t out)
{
    words(c);
    emitOp(c, SCRIPT_OP_OUTPUT, out);
    c->depth--;
}

static void statementEcho(struct compiler *c)
{
    statementOutput(c, SCRIPT_OUT_ECHO);
}

static void statementLog(struct compiler *c)
{
    statementOutput(c, SCRIPT_OUT_LOG);
}

static void statementNotify(struct compiler *c)
{
    statementOutput(c, SCRIPT_OUT_NOTIFY);
}

static void statementBeep(struct compiler *c)
{
    if (atEnd(c))
        emitNumber(c, BEEP_HZ);
    else
        word(c);
    if (atEnd(c))
        emitNumber(c, BEEP_MS);
    else
        word(c);
    emit(c, SCRIPT_OP_SIGNAL);
    c->depth -= 2;
}

static void statementLed(struct compiler *c)
{
    emitNumber(c, 0);
    if (atEnd(c))
        emitNumber(c, LED_MS);
    else
        seconds(c);
    emit(c, SCRIPT_OP_SIGNAL);
    c->depth -= 2;
}

static void statementStop(struct compiler *c)
{
    emit(c, SCRIPT_OP_STOP);
}

static void statementTry(struct compiler *c)
{
    command(c, true);
}

/*
 * ownLine: the statement writes its line itself, where jumps need it.
 */
static const struct {
    const char *name;
    void (*compile)(struct compiler *c);
    bool ownLine;
} statements[] = {
    { "SET", statementSet, false },
    { "IF", statementIf, false },
    { "ELIF", statementElif, true },
    { "ELSE", statementElse, true },
    { "END", statementEnd, true },
    { "WHILE", statementWhile, true },
    { "LOOP", statementLoop, true },
    { "BREAK", statementBreak, false },
    { "CONTINUE", statementContinue, false },
    { "FUNCTION", statementFunction, true },
    { "CALL", statementCall, false },
    { "RETURN", statementReturn, false },
    { "DELAY", statementDelay, false },
    { "WAIT", statementWait, false },
    { "ON", statementOn, false },
    { "EVERY", statementEvery, false },
    { "AT", statementAt, false },
    { "ECHO", statementEcho, false },
    { "LOG", statementLog, false },
    { "NOTIFY", statementNotify, false },
    { "BEEP", statementBeep, false },
    { "LED", statementLed, false },
    { "STOP", statementStop, false },
    { "TRY", statementTry, false },
};

static void statement(struct compiler *c)
{
    c->p = c->text;
    c->depth = 0;
    if (atEnd(c) || (*c->p == '#'))
        return;

    for (size_t i = 0; i < ARRAY_SIZE(statements); i++) {
        if (takeWord(c, statements[i].name) == false)
            continue;
        if (statements[i].ownLine == false)
            emitLine(c);
        statements[i].compile(c);
        if (atEnd(c) == false)
            fail(c, "unexpected text");
        return;
    }

    emitLine(c);
    command(c, false);
}

/*
 * The next byte of the source, 0 at its end.
 */
static char nextChar(struct compiler *c)
{
    if (c->inPos == c->inLen) {
        const int n = c->source->read(c->source->ctx, c->in, sizeof(c->in));
        c->inPos = 0;
        c->inLen = (n > 0) ? n : 0;
        if (n < 0)
            failWith(c, n, "the file cannot be read");
        if (n <= 0)
            return '\0';
    }

    return c->in[c->inPos++];
}

/*
 * Read a line. Returns false after the last.
 */
static bool readLine(struct compiler *c)
{
    size_t len = 0;
    char ch = nextChar(c);

    if (ch == '\0')
        return false;

    c->line++;
    while ((ch != '\n') && (ch != '\0')) {
        if (len == (sizeof(c->text) - 1)) {
            fail(c, "line too long");
            return false;
        }
        if (ch != '\r')
            c->text[len++] = ch;
        ch = nextChar(c);
    }
    c->text[len] = '\0';

    return c->ret == 0;
}

int script_compile(const struct scriptSource *source,
                   struct scriptProgram **program, struct scriptError *error)
{
    *program = NULL;
    error->line = 0;
    error->text = "out of memory";
    struct compiler *c = calloc(1, sizeof(*c));
    if (c == NULL)
        return -ENOMEM;

    error->text = NULL;
    c->source = source;
    c->error = error;
    while ((c->ret == 0) && readLine(c))
        statement(c);
    if (c->blocks > 0)
        fail(c, "END is missing");
    emit(c, SCRIPT_OP_END);

    const int ret = c->ret;
    if (ret == 0) {
        c->program->len = c->len;
        c->program->vars = c->vars;
        c->program->loops = c->loops;
        // Smaller: cannot fail, and if it does the old block is as good
        *program = realloc(c->program, sizeof(**program) + c->len);
        if (*program == NULL)
            *program = c->program;
    } else {
        free(c->program);
    }
    free(c);

    return ret;
}
