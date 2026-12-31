/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCRIPT_EVENTS_H
#define SCRIPT_EVENTS_H

#include "core/script.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Events and values of the radio for scripts, found by comparing its state
 * with that of the last look: no other part of the firmware has to report
 * anything.
 */

/**
 * The state at the last look.
 */
struct scriptWatch {
    uint32_t messages;     ///< smsRxGeneration.
    uint32_t stations;     ///< aprsHeardGeneration.
    uint32_t freq;         ///< RX frequency of the channel, Hz.
    uint32_t recorder;     ///< recorder_changes().
    uint32_t ook;          ///< ookRx_generation().
    uint32_t files;        ///< xferStatus generation.
    uint32_t data;         ///< dataHeard generation.
    uint16_t pictures;     ///< sstvSaveStats saved.
    char caller[12];       ///< fmRxId.
    uint32_t overs;        ///< eventlog_appended().
    uint8_t mode;          ///< Of the channel.
    uint8_t scan;          ///< scanReport.generation.
    uint8_t dual;          ///< dualGeneration.
    uint8_t charge;        ///< Percent.
    uint8_t recorderState; ///< enum recorderState.
    uint8_t switchOff;     ///< Readings in a row that say off.
    uint8_t standby;       ///< enum standbyValue.
    bool signal;
    bool call;
    bool tx;
    bool fix;
    bool off; ///< The power switch is off.
};

/**
 * Take the state as it is, without events.
 *
 * @param w: filled.
 */
void scriptEvents_init(struct scriptWatch *w);

/**
 * Add the events since the last look. Not from the rtx thread.
 *
 * @param w: the last look, updated.
 * @param events: where they go.
 */
void scriptEvents_poll(struct scriptWatch *w, struct scriptEvents *events);

/**
 * Add a key press.
 *
 * @param events: where it goes.
 * @param keys: enum key.
 * @param longPress: held.
 */
void scriptEvents_key(struct scriptEvents *events, const uint32_t keys,
                      const bool longPress);

/**
 * Read a value of the radio.
 *
 * @param field: enum scriptField, not of an event.
 * @param value: filled.
 */
void scriptEvents_field(const uint8_t field, struct scriptValue *value);

/**
 * Read a setting.
 *
 * @param id: setting id.
 * @param value: filled.
 */
void scriptEvents_setting(const uint16_t id, struct scriptValue *value);

/**
 * @return the minute of the day, local time.
 */
uint16_t scriptEvents_minute(void);

#ifdef __cplusplus
}
#endif

#endif // SCRIPT_EVENTS_H
