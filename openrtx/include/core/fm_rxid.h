/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FM_RXID_H
#define FM_RXID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/selcall.h"
#include "protocols/data/dsc.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The ID that the station heard in FM sends of itself: 5 tones
 * (docs/specs/selcall.md), MDC1200 or FleetSync (docs/specs/msk-id.md), and the
 * weather alerts of a NOAA station (docs/specs/weather-alerts.md), and DTMF
 * digits (docs/specs/code-squelch.md), and the calls and the identification of
 * ships (docs/specs/marine.md). While on
 * it keeps an audio loop on the received audio, squelch open or not, since
 * the ID starts with the carrier. When the recorder or the USB sound card
 * takes the loop it listens to theirs. For the FM OpMode, all from the rtx
 * thread.
 */

#define FM_RXID_BYTES 12 ///< Longest ID and a NUL.

/**
 * IDs sent as data to look for, the values of settings_t.fmDataId.
 */
enum fmDataId {
    FM_DATA_ID_OFF = 0,   ///< None.
    FM_DATA_ID_MDC1200,   ///< MDC1200 only.
    FM_DATA_ID_FLEETSYNC, ///< FleetSync only.
    FM_DATA_ID_BOTH,      ///< Both.
    FM_DATA_ID_NUM,
};

/// Time an ID stays after the signal, in ms.
#define FM_RXID_SHOW_MS 10000

/// Time without a signal after which the next one is another over, in ms.
#define FM_RXID_GAP_MS 1000

/**
 * Start, keep running or stop. Call at every step while receiving.
 *
 * @param standard: 5-tone IDs to look for, enum selcallStd.
 * @param dataId: IDs sent as data to look for, enum fmDataId.
 * @param alerts: weather alerts to look for, enum sameRx.
 * @param marine: data of ships to look for, enum marineRx.
 * @param dtmf: DTMF digits to look for. It stops when all five are off.
 * @param signal: a signal is received.
 * @param now: ms, any epoch.
 */
void fmRxId_update(const uint8_t standard, const uint8_t dataId,
                   const uint8_t alerts, const uint8_t marine,
                   const bool dtmf, const bool signal, const uint32_t now);

/**
 * Stop, before a transmission or at the end of the mode; the ID is
 * forgotten.
 */
void fmRxId_stop(void);

/**
 * Give the received audio up for now, as while the VOX listens; the ID shown
 * stays. fmRxId_update() takes it back once nobody else has the loop.
 */
void fmRxId_pause(void);

/**
 * @param id: filled with the ID of the station heard, NUL terminated, empty
 * if there is none.
 */
void fmRxId_get(char id[FM_RXID_BYTES]);

/**
 * Take a 5-tone ID or DTMF digits received since the last call.
 *
 * @param id: filled with the ID or the last digits, NUL terminated.
 * @param tones: set to true for a 5-tone ID, false for DTMF digits.
 * @return false if there is nothing new.
 */
bool fmRxId_takeCode(char id[FM_RXID_BYTES], bool *tones);

/**
 * Take a weather alert received since the last call. One that may have errors
 * is for all places.
 *
 * @param places: the places wanted, as for same_isFor().
 * @param text: filled with the event, the places and the time; "? " before it
 * if it may have errors.
 * @param size: size of text, at least 66.
 * @param sender: filled with the station that sent it.
 * @param senderSize: size of sender.
 * @return false if there is none.
 */
bool fmRxId_takeAlert(const char *places, char *text, const size_t size,
                      char *sender, const size_t senderSize);

/**
 * Take an MDC1200 emergency received since the last call. Its ID stands as
 * "1234 EMERG" for the over, whatever else the radio sends.
 *
 * @return true if there was one.
 */
bool fmRxId_takeEmergency(void);

/**
 * Take a digital selective call received since the last call.
 *
 * @param call: filled with the call.
 * @return false if there is none.
 */
bool fmRxId_takeCall(struct dscCall *call);

#ifdef __cplusplus
}
#endif

#endif // FM_RXID_H
