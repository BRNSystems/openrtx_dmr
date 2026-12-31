/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCRIPT_H
#define SCRIPT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Scripts, docs/specs/automation.md: a compiler from text to bytecode and
 * the machine that runs it a few instructions at a time. Neither knows the
 * radio: they reach it through struct script_ops.
 *
 * Not thread safe: the caller compiles and steps from one thread.
 */

#define SCRIPT_TEXT_SIZE 67  ///< Bytes of a text value, with the NUL.
#define SCRIPT_LINE_SIZE 160 ///< Longest line, with the NUL.
#define SCRIPT_CODE_MAX 3072 ///< Bytes of bytecode.
#define SCRIPT_VARS_MAX 16
#define SCRIPT_LOOPS_MAX 16
#define SCRIPT_HANDLERS_MAX 8 ///< ON, EVERY and AT blocks.
#define SCRIPT_CALLS_MAX 4    ///< Functions calling each other.
#define SCRIPT_STACK_MAX 6    ///< Values of an expression.
#define SCRIPT_ARGS_SIZE 160  ///< Arguments of a command, NUL separated.
#define SCRIPT_EVENTS 4       ///< Events kept for the scripts.
#define SCRIPT_BUDGET 32      ///< Instructions of a step.
#define SCRIPT_CALL_SIZE 10   ///< Callsign in an event, with the NUL.

/**
 * A number or a text.
 */
struct scriptValue {
    int32_t number;              ///< The number.
    bool isText;                 ///< text holds the value, not number.
    char text[SCRIPT_TEXT_SIZE]; ///< The text, NUL terminated.
};

/**
 * What a script can wait for.
 */
enum scriptEventType {
    SCRIPT_EVT_ANY = 0, ///< Any of the others, in WAIT and ON only.
    SCRIPT_EVT_MESSAGE,
    SCRIPT_EVT_SIGNAL,
    SCRIPT_EVT_SIGNAL_END,
    SCRIPT_EVT_CALL,
    SCRIPT_EVT_CALL_END,
    SCRIPT_EVT_CALLER,
    SCRIPT_EVT_TX,
    SCRIPT_EVT_TX_END,
    SCRIPT_EVT_APRS,
    SCRIPT_EVT_CHANNEL,
    SCRIPT_EVT_SCAN,
    SCRIPT_EVT_DUAL,
    SCRIPT_EVT_RECORD,
    SCRIPT_EVT_BATTERY,
    SCRIPT_EVT_GPS_FIX,
    SCRIPT_EVT_GPS_LOST,
    SCRIPT_EVT_KEY,
    SCRIPT_EVT_POWER_OFF, ///< The power switch was turned off.
    SCRIPT_EVT_POWER_ON,  ///< It was turned on again.
    SCRIPT_EVT_STANDBY,   ///< Dark or lit again, or about to go off.
    SCRIPT_EVT_OOK,       ///< A remote or sensor heard in the mode OOK.
    SCRIPT_EVT_OVER,      ///< A reception came into the event log.
    SCRIPT_EVT_FILE,      ///< A file transfer ended.
    SCRIPT_EVT_PICTURE,   ///< A received SSTV picture was saved.
    SCRIPT_EVT_DATA,      ///< A data packet that is no text message.
    SCRIPT_EVT_COUNT,     ///< Number of events, not an event.
};

/**
 * An event. Its texts come from anywhere, also off the air: they are only
 * ever values.
 */
struct scriptEvent {
    uint32_t from;                   ///< Sender ID, 0 if there is none.
    uint32_t to;                     ///< Destination ID.
    uint32_t freq;                   ///< Frequency, Hz.
    int32_t value;                   ///< By event.
    int16_t rssi;                    ///< Signal, dBm.
    uint8_t type;                    ///< enum scriptEventType.
    const char *kind;                ///< Static word, or NULL.
    char fromCall[SCRIPT_CALL_SIZE]; ///< Sender in place of the ID, or "".
    char toCall[SCRIPT_CALL_SIZE];   ///< Destination, or "".
    char text[SCRIPT_TEXT_SIZE];     ///< Text, or "".
};

/**
 * The values a script reads with $name. Those from SCRIPT_FIELD_EVENT_NAME
 * on are of the event, $event.name; the machine itself answers them and
 * those before SCRIPT_FIELD_RSSI.
 */
enum scriptField {
    SCRIPT_FIELD_OK = 0,
    SCRIPT_FIELD_ERROR,
    SCRIPT_FIELD_RSSI,
    SCRIPT_FIELD_FREQ,
    SCRIPT_FIELD_TXFREQ,
    SCRIPT_FIELD_MODE,
    SCRIPT_FIELD_POWER,
    SCRIPT_FIELD_CHANNEL,
    SCRIPT_FIELD_VOLUME,
    SCRIPT_FIELD_CHARGE,
    SCRIPT_FIELD_BATTERY,
    SCRIPT_FIELD_TX,
    SCRIPT_FIELD_SCAN,
    SCRIPT_FIELD_UPTIME,
    SCRIPT_FIELD_HOUR,
    SCRIPT_FIELD_MINUTE,
    SCRIPT_FIELD_SECOND,
    SCRIPT_FIELD_DAY,
    SCRIPT_FIELD_MONTH,
    SCRIPT_FIELD_YEAR,
    SCRIPT_FIELD_WEEKDAY,
    SCRIPT_FIELD_FIX,
    SCRIPT_FIELD_LAT,
    SCRIPT_FIELD_LON,
    SCRIPT_FIELD_ALTITUDE,
    SCRIPT_FIELD_SPEED,
    SCRIPT_FIELD_SATS,
    SCRIPT_FIELD_HEAP,
    SCRIPT_FIELD_EVENT_NAME,
    SCRIPT_FIELD_EVENT_TEXT,
    SCRIPT_FIELD_EVENT_FROM,
    SCRIPT_FIELD_EVENT_TO,
    SCRIPT_FIELD_EVENT_FREQ,
    SCRIPT_FIELD_EVENT_RSSI,
    SCRIPT_FIELD_EVENT_KIND,
    SCRIPT_FIELD_EVENT_VALUE,
    SCRIPT_FIELD_COUNT, ///< Number of fields, not a field.
};

/**
 * Where text of a script goes.
 */
enum scriptOutput {
    SCRIPT_OUT_ECHO = 0, ///< The output.
    SCRIPT_OUT_LOG,      ///< The log file of the script.
    SCRIPT_OUT_NOTIFY,   ///< The screen.
};

/**
 * What a script reaches of the radio.
 */
struct script_ops {
    /**
     * Run a command.
     *
     * @param ctx: ctx of the step.
     * @param cmd: index of the command, core/script_cmd.h.
     * @param args: arguments, each NUL terminated.
     * @param argc: number of arguments.
     * @return 0 or a negative errno value.
     */
    int (*command)(void *ctx, uint8_t cmd, const char *args, size_t argc);

    /**
     * Read a field.
     *
     * @param ctx: ctx of the step.
     * @param field: enum scriptField.
     * @param value: filled with it.
     */
    void (*field)(void *ctx, uint8_t field, struct scriptValue *value);

    /**
     * Read a setting.
     *
     * @param ctx: ctx of the step.
     * @param id: its id, core/settings_table.h.
     * @param value: filled with it.
     */
    void (*setting)(void *ctx, uint16_t id, struct scriptValue *value);

    /**
     * Write text.
     *
     * @param ctx: ctx of the step.
     * @param out: enum scriptOutput.
     * @param text: the text.
     * @return ms the script waits before it goes on.
     */
    uint32_t (*output)(void *ctx, uint8_t out, const char *text);

    /**
     * Beep or blink.
     *
     * @param ctx: ctx of the step.
     * @param hz: pitch, 0: blink the LEDs.
     * @param ms: length.
     */
    void (*signal)(void *ctx, int32_t hz, int32_t ms);

    /**
     * Read a value of the request a web page is made for, $form.NAME.
     *
     * @param ctx: ctx of the step.
     * @param name: its name.
     * @param value: filled with it, "" without one.
     */
    void (*form)(void *ctx, const char *name, struct scriptValue *value);
};

/**
 * Where the compiler reads the text.
 */
struct scriptSource {
    void *ctx; ///< For read().

    /**
     * Read the next bytes.
     *
     * @param ctx: ctx of the source.
     * @param buf: destination.
     * @param len: size of buf.
     * @return bytes read, 0 at the end, or a negative errno value.
     */
    int (*read)(void *ctx, void *buf, size_t len);
};

/**
 * What stopped the compiler or a script.
 */
struct scriptError {
    const char *text; ///< Static text, NULL without an error.
    uint16_t line;    ///< From 1, 0 if no line is to blame.
};

/**
 * A compiled script. Freed with free().
 */
struct scriptProgram {
    uint16_t len;   ///< Bytes of code.
    uint8_t vars;   ///< Variables.
    uint8_t loops;  ///< Counters of LOOPs.
    uint8_t code[]; ///< Bytecode.
};

/**
 * The last events, shared by the scripts.
 */
struct scriptEvents {
    uint32_t next; ///< Number of the next event, counting from 0.
    struct scriptEvent ring[SCRIPT_EVENTS];
};

/**
 * Work memory of a step, shared by the scripts.
 */
struct scriptMachine {
    struct scriptValue stack[SCRIPT_STACK_MAX];
    char args[SCRIPT_ARGS_SIZE];
    struct scriptEvents events;
    size_t argLen;
    uint8_t argc;
    uint8_t depth; ///< Values on the stack.
};

/**
 * The clock of a step.
 */
struct scriptClock {
    uint32_t now;    ///< Tick, ms.
    uint16_t minute; ///< Minute of the day, local time.
};

struct scriptJob;

/**
 * Compile a script. Takes about 1.2 KB of heap besides the program while it
 * runs.
 *
 * @param source: the text.
 * @param program: set to the program, NULL on failure.
 * @param error: filled on failure.
 * @return 0, -EINVAL for an error in the text, -ENOMEM, -EFBIG for a script
 * too long, or the error of read().
 */
int script_compile(const struct scriptSource *source,
                   struct scriptProgram **program, struct scriptError *error);

/**
 * Name of an event.
 *
 * @param type: enum scriptEventType.
 * @return the name in scripts.
 */
const char *script_eventName(const uint8_t type);

/**
 * Words for an error of a command.
 *
 * @param error: negative errno value.
 * @return a static text.
 */
const char *script_errorText(const int error);

/**
 * Prepare a program to run.
 *
 * @param program: the program, owned by the job if this succeeds.
 * @return the job, or NULL without memory.
 */
struct scriptJob *script_newJob(struct scriptProgram *program);

/**
 * Free a job and its program.
 *
 * @param job: the job, or NULL.
 */
void script_freeJob(struct scriptJob *job);

/**
 * Run at most SCRIPT_BUDGET instructions, or one command.
 *
 * @param job: the job.
 * @param machine: work memory, with the events.
 * @param ops: the radio.
 * @param ctx: handed to the ops.
 * @param clock: the time.
 * @param error: filled when the script failed.
 * @return 1 while the script runs, 0 when it ended, a negative errno value
 * when it failed.
 */
int script_step(struct scriptJob *job, struct scriptMachine *machine,
                const struct script_ops *ops, void *ctx,
                const struct scriptClock *clock, struct scriptError *error);

/**
 * Add an event for all scripts, replacing the oldest.
 *
 * @param events: the events.
 * @param event: the event, copied.
 */
void script_addEvent(struct scriptEvents *events,
                     const struct scriptEvent *event);

/**
 * Set a value to a number.
 *
 * @param value: the value.
 * @param number: the number.
 */
void script_setNumber(struct scriptValue *value, const int32_t number);

/**
 * Set a value to a text, cut to fit.
 *
 * @param value: the value.
 * @param text: the text.
 */
void script_setText(struct scriptValue *value, const char *text);

#ifdef __cplusplus
}
#endif

#endif // SCRIPT_H
