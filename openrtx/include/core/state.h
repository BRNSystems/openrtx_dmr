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
#include "core/gps.h"
#include "hwconfig.h"
#ifdef CONFIG_DMR
#include "protocols/data/dmr_sms.h"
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
#ifdef CONFIG_SSTV
    bool sstvScreenshot;
#endif
    uint8_t smsTxRequest;
    uint8_t smsReturnMode;
    uint8_t step_index;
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
    uint32_t messengerDestination;               // RTTY ID or POCSAG RIC
    char messengerDestinationCall[10];           // APRS addressee
    char messengerText[MESSENGER_TEXT_MAX + 1];  // Message to send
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
 * the state mutex.
 */
void state_terminate();

/**
 * Save settings and VFO to nonvolatile memory once a change has been stable
 * for a couple of seconds. Call periodically from the UI thread, which owns
 * the settings and the VFO, outside the state lock. Nothing is written while
 * transmitting, or while the squelch is open or a digital call is received,
 * since a flash erase stalls the CPU.
 *
 * @param vfo: the VFO channel; in memory mode it is not state.channel.
 */
void state_flushSettings(const channel_t *vfo);

/**
 * Update radio state fetching data from device drivers.
 */
void state_task();

/**
 * Reset the fields of radio state containing user settings and VFO channel.
 */
void state_resetSettingsAndVfo();

#ifdef __cplusplus
} // extern "C"
#endif

#endif /* STATE_H */
