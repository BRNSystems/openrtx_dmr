/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef STATE_H
#define STATE_H

#include "core/datatypes.h"
#include "core/settings.h"
#include <pthread.h>
#include <stdbool.h>
#include "core/cps.h"
#include "core/dualwatch.h"
#include "core/gps.h"
#include "core/foxhunt.h"
#include "core/safe_start.h"
#include "rtx/rtx.h"
#include "hwconfig.h"
#ifdef CONFIG_DMR
#include "protocols/data/dmr_sms.h"
#endif
#ifdef CONFIG_SCAN
#include "core/scan.h"
#endif

#define M17_SMS_TEXT_MAX 64 ///< Longest M17 text message, M17::SmsPacket.

/**
 * Longest messenger text sent in RTTY, POCSAG, CW, Hellschreiber, DTMF or
 * APRS: the APRS message, APRS_MESSAGE_MAX_LENGTH.
 */
#define MESSENGER_TEXT_MAX 67

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Part of this structure has been commented because the corresponding
 * functionality is not yet implemented.
 * Uncomment once the related feature is ready
 */
typedef struct {
    uint8_t devStatus;
    datetime_t time;
    uint16_t v_bat;
    uint8_t charge;
    rssi_t rssi;
    uint8_t volume;

    uint8_t ui_screen;
    uint8_t tuner_mode;

    uint16_t channel_index;
    channel_t channel;
    channel_t vfo_channel;
    bool bank_enabled;
    uint16_t bank;
    uint8_t rtxStatus;
    bool tone_enabled;

    bool emergency;
    settings_t settings;
    gps_t gps_data;
    bool gps_set_time;
    bool gpsDetected;
    bool backup_eflash;
    bool restore_eflash;
    bool txDisable;
    bool uiTxDisable;       // Not on a main screen, or locked
    uint8_t pttInMenus : 1, // The PTT transmits nevertheless, ui.c
            ownInMenus : 1, // ... and so does what needs no PTT
            _reservedIm : 6;
    bool standby;           // On but dark, core/standby.h
    bool standbyEnds;       // Its time limit is near
#ifdef CONFIG_IDLE_OFF
    bool idleEnds;          // Off within a minute if nobody uses it
#endif
#ifdef CONFIG_SAFE_START
    uint16_t holdLeft;      // Seconds the safe power-on still lasts
#endif
#ifdef CONFIG_EMCOM
    bool scheduleAway;      // On a schedule's channel: no TX, ui_schedule.c
#endif
#ifdef CONFIG_APRS_AUTO
    bool aprsSos;           // The SOS beacon runs, core/aprs_auto.h
#endif
#ifdef CONFIG_SSTV
    bool sstvScreenshot;
#endif
    uint8_t smsTxRequest;
    uint8_t smsReturnMode; // After it, once; OPMODE_NONE: stay
    uint8_t smsTag; // Of the message to send, to follow it; 0: none
#ifdef CONFIG_MSG_CRYPT
    // smsRxGeneration of the last encrypted text that may be acknowledged
    uint32_t smsTaken;
#endif
    uint8_t step_index;
#ifdef CONFIG_BAND_SCOPE
    freq_t scopeCenter;     // Scope centre frequency
    freq_t scopeFreq;       // Scope centre, or the marker while listening
    bool scopeActive;       // Scope screen shown: rtx in OPMODE_SCOPE
    bool scopeListen;       // Scope listens on scopeFreq
#endif
#ifdef CONFIG_FOX_HUNT
    struct foxhunt fox;     // Fox hunt maximum and beep timing
    bool foxActive;         // Fox hunt screen shown
#endif
#if defined(CONFIG_BAND_SCOPE) || defined(CONFIG_FOX_HUNT)
    freq_t hostRequestFreq; // Frequency of hostRequest
    uint8_t hostRequest;    // enum hostRequest, for the UI
#endif
#ifdef CONFIG_M17
    char m17SmsDestination[10];            // Callsign of the message to send
    char m17SmsText[M17_SMS_TEXT_MAX + 1]; // Message to send over M17
#endif
#ifdef CONFIG_DMR
    uint32_t dmrSmsDestination;            // DMR ID of the message to send
    char dmrSmsText[DMR_SMS_TEXT_MAX + 1]; // Message to send over DMR
    uint8_t dmrSmsFormat;                  // enum dmrSmsFormat to send it in
#endif
#if defined(CONFIG_RTTY) || defined(CONFIG_POCSAG) || defined(CONFIG_CW) \
    || defined(CONFIG_APRS)
    // Messenger message for the modes that have a message setting of their
    // own: sent from here, the setting left as it is
    uint32_t messengerDestination;              // RTTY ID or POCSAG RIC
    char messengerDestinationCall[10];          // APRS addressee
    char messengerText[MESSENGER_TEXT_MAX + 1]; // Message to send
#endif
#ifdef CONFIG_SCAN
    struct scanReport scanReport; // The scan, for the host link
#endif
#ifdef CONFIG_DMR
    bool dmrMonitor; // Receive every DMR call of the frequency
#endif
#ifdef CONFIG_DUAL_WATCH
    struct dualSide dualOther; // Side not shown, core/dualwatch.h
    uint8_t dualSideB   : 1,   // The side shown is B
            dualAway    : 1,   // The receiver is on the side not shown
            dualRequest : 2,   // From the host link, enum dualRequest
            _reserved   : 4;
    const channel_t *dualChannel; // Tuned while away; belongs to the UI thread
    uint16_t dualListed;       // Its number if it is of the list, from 1, else 0
    uint8_t dualEvent;         // Last change, enum dualEvent
    uint8_t dualGeneration;    // Counts the changes
#endif
#ifdef CONFIG_M17_BERT
    uint8_t m17BertMode;       // enum m17BertMode, set by the BERT page
    uint8_t m17BertGen;        // Incremented to clear the BERT counters
#endif
#ifdef CONFIG_M17_DEST
    char m17Command[10];       // Destination of the last reflector command
    uint8_t m17CommandGen;     // Incremented by each new command
    bool m17CommandNow;        // Send it at once, not on the next PTT
#endif
} state_t;

extern const uint32_t freq_steps[];
extern const size_t n_freq_steps;

enum TunerMode {
    VFO = 0,
    CH,
    SCAN,
    CHSCAN,
};

/**
 * What the host link asks the UI to do, in state.hostRequest, followed by an
 * EVENT_HOST: screens the UI owns are opened and closed by the UI only.
 */
enum hostRequest {
    HOST_REQUEST_NONE = 0,
    HOST_REQUEST_SCOPE_START,  ///< Open the scope on hostRequestFreq.
    HOST_REQUEST_SCOPE_STOP,   ///< Close the scope.
    HOST_REQUEST_SCOPE_CONFIG, ///< Scope settings changed: restart sweeping.
    HOST_REQUEST_SCOPE_LISTEN, ///< Listen on hostRequestFreq, 0: sweep.
    HOST_REQUEST_FOX_START,    ///< Open the fox hunt.
    HOST_REQUEST_FOX_STOP,     ///< Close the fox hunt.
};

enum RtxStatus {
    RTX_OFF = 0,
    RTX_RX,
    RTX_TX,
};

enum DeviceStatus {
    PWROFF = 0,
    STARTUP,
    RUNNING,
    DATATRANSFER,
    SHUTDOWN,
};

extern state_t state;
extern pthread_mutex_t state_mutex;

/**
 * Initialise radio state mutex and radio state variable, reading the
 * informations from device drivers.
 */
void state_init();

/**
 * Terminate the radio state saving persistent settings to flash and destroy
 * the state mutex. A save that runs is waited for; if it was of the settings
 * as they are, they are not written again.
 */
void state_terminate();

/**
 * Save settings and VFO to nonvolatile memory once a change has been stable
 * for a couple of seconds. Call periodically from the UI thread, which owns
 * the settings and the VFO, outside the state lock. Nothing is started while
 * transmitting, or while the squelch is open or a digital call is received,
 * since a flash erase stalls the CPU.
 *
 * With CONFIG_SETTINGS_INI a copy of both is written in a thread of its own,
 * for which this call does not wait. When the radio begins to transmit it
 * gives up and is repeated later; until it is done the old file stays and
 * state_settingsPending() is true. Without memory for the thread it is done
 * before this call returns.
 *
 * @param vfo: the VFO channel; in memory mode it is not state.channel.
 */
void state_flushSettings(const channel_t *vfo);

/**
 * Save the settings and the VFO if they changed since the last save, and
 * wait for it, as before a restart. From the UI thread, outside the state
 * lock.
 *
 * @param vfo: the VFO channel, as for state_flushSettings().
 * @return 0, or the error of the save.
 */
int state_saveSettingsNow(const channel_t *vfo);

/**
 * Save the settings and the VFO, if they changed since the last save, without
 * waiting for the delay of state_flushSettings(). From the UI thread, outside
 * the state lock.
 *
 * @param vfo: the VFO channel, as for state_flushSettings().
 * @return true while there is a save to wait for, running or put off by
 * state_holdSettings(): call again. False with nothing to do, when the same
 * content could not be saved just before, or when the save ended, well or
 * not, before this call returned.
 */
bool state_startSettingsSave(const channel_t *vfo);

/**
 * Whether a save runs. Call periodically from the UI thread: it also takes
 * the result of one that ended, and frees its memory.
 *
 * @return true while the settings are being written.
 */
bool state_settingsSaving(void);

/**
 * @param vfo: the VFO channel, as for state_flushSettings().
 * @return true if the settings or the VFO changed since they were last
 * stored.
 */
bool state_settingsPending(const channel_t *vfo);

#ifdef CONFIG_SETTINGS_INI
struct textReport;

/**
 * Read the settings file again (core/config_file.h) over the settings and
 * VFO A in use, as the host link asks after a PC changed it. The file is
 * read outside the state lock; the result is stored under it. The caller
 * tells the UI, which applies what the menus apply at once.
 *
 * @param report: filled with what the file held; may be NULL.
 * @return 0, -EBUSY while the radio transmits, or the error of
 * configFile_load(). On an error nothing changes: the caller may try again.
 */
int state_reloadSettings(struct textReport *report);

/**
 * Keep the settings file from being written, before it is replaced for the PC
 * or the volume is formatted: a save that runs is stopped, none starts for
 * some seconds, until state_reloadSettings() or until this is taken back.
 * Waits for the write in progress; not from the UI or the rtx thread.
 *
 * @param hold: false to allow saves again.
 */
void state_holdSettings(const bool hold);
#endif

/**
 * Update radio state fetching data from device drivers.
 */
void state_task();

/**
 * The volume to use: settings.volumeLock while it is not 0, else the knob
 * smoothed against the previous volume.
 *
 * @param knob: knob position, 0 - 255.
 * @param previous: the volume until now.
 * @return the new volume, 0 - 255.
 */
uint8_t state_volume(const uint8_t knob, const uint8_t previous);

/**
 * Whether the user forbids to transmit: on this channel, or with the setting
 * tx_lock (docs/specs/tx-lock.md).
 */
static inline bool state_rxOnly(void)
{
    return state.channel.rx_only || (state.settings.txLock != 0);
}

/**
 * Whether the screen shown, or a lock, keeps the PTT from transmitting.
 */
static inline bool state_uiBlocksPtt(void)
{
    return state.uiTxDisable && (state.pttInMenus == 0);
}

/**
 * Whether the screen shown, or a lock, holds back what no PTT started.
 */
static inline bool state_uiBlocksOwn(void)
{
    return state.uiTxDisable && (state.ownInMenus == 0);
}

/**
 * Whether only the PTT key may transmit, just after power-on:
 * core/safe_start.h.
 */
static inline bool state_txHeld(void)
{
#ifdef CONFIG_SAFE_START
    return safeStart_holdsTx(&state.settings, state.holdLeft);
#else
    return false;
#endif
}

/**
 * Fill in all that keeps the rtx thread from transmitting: the channel, the
 * scan, a schedule, a converter, the screen, standby and the settings
 * tx_in_menus and tx_own (docs/specs/tx-everywhere.md). The caller holds the
 * mutex of the configuration.
 *
 * @param cfg: configuration for the rtx thread.
 * @param ch: channel it is made from.
 */
void state_txInhibits(rtxStatus_t *cfg, const channel_t *ch);

/**
 * Whether the radio would send a message of its own now, or one of the PC's:
 * not on a receive-only channel, nor in a menu, locked, or in standby unless
 * the settings allow it there. The caller holds state_mutex.
 *
 * @return true if a message handed to the rtx would be sent.
 */
bool state_txAllowed(void);

/**
 * Whether the radio listens to the channel of a schedule for a while, where
 * nothing is to be transmitted (docs/specs/emcom.md).
 */
static inline bool state_listenOnly(void)
{
#ifdef CONFIG_EMCOM
    return state.scheduleAway;
#else
    return false;
#endif
}

/**
 * Put the channel of the user into state.channel, if the radio has tuned to
 * another one by itself for a moment (core/gateway.h, core/schedule.h). To be
 * called before state.channel is kept to come back to, or changed for the
 * user. ui_hostVfoGet() alone finds the VFO of the user below a schedule. The
 * caller holds state_mutex.
 */
void state_ownChannel(void);

/**
 * Reset the fields of radio state containing user settings and VFO channel.
 */
void state_resetSettingsAndVfo();

#ifdef CONFIG_M17_DEST
/**
 * Hand a reflector command to the M17 mode with the next rtx
 * configuration: the destination of the next transmission, or a short
 * transmission at once. The caller holds state_mutex (the UI thread does)
 * and then asks for the rtx configuration.
 *
 * @param text: destination field, at most 9 characters.
 * @param now: send it at once, not on the next PTT.
 */
void state_m17Command(const char *text, const bool now);
#endif

#ifdef __cplusplus
} // extern "C"
#endif

#endif /* STATE_H */
