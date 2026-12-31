/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCRIPT_RUN_H
#define SCRIPT_RUN_H

#include "core/script.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The scripts running on the radio, docs/specs/automation.md. They run on
 * the host link thread, script_poll(). Nothing is allocated while no script
 * runs, no screen shows them and no notice is up.
 */

#define SCRIPT_DIR "/scripts"
#define SCRIPT_LOG_DIR SCRIPT_DIR "/log"
#define SCRIPT_AUTOSTART SCRIPT_DIR "/autostart.txt"
#define SCRIPT_MARKER SCRIPT_DIR "/.starting"
#define SCRIPT_SUFFIX ".rtx"
#define SCRIPT_NAME_SIZE 24    ///< Name without the suffix, with the NUL.
#define SCRIPT_JOBS 3          ///< Scripts running at once.
#define SCRIPT_MESSAGE_SIZE 64
#define SCRIPT_OUTPUT_SIZE 256 ///< Output kept.

/**
 * What the UI asks for with script_request().
 */
enum scriptAsk {
    SCRIPT_ASK_NONE = 0,
    SCRIPT_ASK_START,  ///< Start the script.
    SCRIPT_ASK_STOP,   ///< Stop it.
    SCRIPT_ASK_TOGGLE, ///< Turn its start at power-on on or off.
};

/**
 * A script in the list.
 */
struct scriptInfo {
    char name[SCRIPT_NAME_SIZE];
    bool running;
    bool autostart; ///< Named in SCRIPT_AUTOSTART.
};

/**
 * Note at boot whether scripts start by themselves: as the settings say, no
 * key held and none crashed the radio the last time. Once, before the
 * threads start, with the volume mounted.
 *
 * @param keyHeld: a key is held.
 */
void script_init(const bool keyHeld);

/**
 * A normal switch-off: the scripts did not crash the radio. Before the
 * volume is unmounted.
 */
void script_terminate(void);

/*
 * Host link thread only
 */

/**
 * Run the scripts for a moment. Called every few ms.
 */
void script_poll(void);

/**
 * Start a script.
 *
 * @param name: its name.
 * @param error: filled when the script has an error.
 * @return 0, -ENOENT, -EEXIST if it runs, -EBUSY with SCRIPT_JOBS running,
 * -ENOMEM, or the errors of script_compile().
 */
int script_start(const char *name, struct scriptError *error);

/**
 * Compile a script without running it.
 *
 * @param name: its name.
 * @param error: filled when the script has an error.
 * @return as script_start().
 */
int script_check(const char *name, struct scriptError *error);

/**
 * Stop a script and what it transmits by PTT.
 *
 * @param name: its name, or "" for all.
 * @return 0, or -ENOENT if it does not run.
 */
int script_stop(const char *name);

/**
 * Let a script start at power-on, or not.
 *
 * @param name: its name.
 * @param on: start it.
 * @return 0 or a negative errno value.
 */
int script_setAutostart(const char *name, const bool on);

/**
 * Allow the start at power-on again after a crash.
 */
void script_clearCrash(void);

/**
 * Output of the scripts since a position. It is kept for a few seconds after
 * each call, also without a script.
 *
 * @param position: where to read from; set to the end of what was read.
 * @param buf: destination.
 * @param size: size of buf.
 * @return bytes copied.
 */
size_t script_output(uint32_t *position, uint8_t *buf, const size_t size);

/*
 * Any thread but rtx
 */

/**
 * A script by its place in the directory.
 *
 * @param index: from 0.
 * @param info: filled.
 * @return 0, -ENOENT past the last, or a negative errno value.
 */
int script_list(const size_t index, struct scriptInfo *info);

/**
 * @return true if the last start at power-on crashed the radio, so there is
 * none until script_clearCrash().
 */
bool script_crashed(void);

/**
 * @return the number of scripts running.
 */
uint8_t script_running(void);

/*
 * UI thread
 */

/**
 * Keep the messages for a screen, until script_close().
 *
 * @return 0 or -ENOMEM.
 */
int script_open(void);

/**
 * End script_open().
 */
void script_close(void);

/**
 * Ask the host link thread for something; its answer is a message.
 *
 * @param ask: enum scriptAsk.
 * @param name: the script.
 * @return 0, or -EBUSY while the last request waits.
 */
int script_request(const uint8_t ask, const char *name);

/**
 * The last message for the screen: an error, or that a script ended.
 *
 * @param buf: destination.
 * @param size: size of buf.
 * @return a count that changes with each message and state.
 */
uint8_t script_message(char *buf, const size_t size);

/**
 * Tell the scripts of a key.
 *
 * @param keys: enum key.
 * @param longPress: held.
 */
void script_key(const uint32_t keys, const bool longPress);

/**
 * Text of NOTIFY to show over the screen.
 *
 * @param buf: destination.
 * @param size: size of buf.
 * @return a count that changes with each text, 0 without one.
 */
uint8_t script_notice(char *buf, const size_t size);

/**
 * Take the beep a script asked for.
 *
 * @param hz: set to the pitch.
 * @param ms: set to the length.
 * @return true if there is one.
 */
bool script_takeBeep(uint16_t *hz, uint16_t *ms);

#ifdef __cplusplus
}
#endif

#endif // SCRIPT_RUN_H
