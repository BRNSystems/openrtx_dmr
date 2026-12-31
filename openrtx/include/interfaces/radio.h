/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RADIO_H
#define RADIO_H

#include <stdbool.h>
#include <stdint.h>
#include "rtx/rtx.h"
#if defined(CONFIG_OOK) || defined(CONFIG_CW)
#include "protocols/data/ook.h"
#include <stddef.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * This file provides a common interface for the platform-dependent low-level
 * rtx driver. Top level application code normally does not have to call directly
 * the API functions provided here, since all the transceiver managment, comprised
 * the handling of digital protocols is done by the 'rtx' module.
 *
 * The radio functionalities are controlled by means of an rtxStatus_t data
 * structure containing all the parameters required to define a given operating
 * configuration for the RF stage such as TX and RX frequencies, ...
 * The data structure is internally accessed by each of the API functions and is
 * guaranteed that the access is performed in read only mode.
 */

/**
 * Initialise low-level radio transceiver.
 *
 * @param rtxState: pointer to an rtxStatus_t structure used to describe the
 * operating configuration of the radio module.
 */
void radio_init(const rtxStatus_t *rtxState);

/**
 * Shut down low-level radio transceiver.
 */
void radio_terminate();

/**
 * Set current operating mode.
 *
 * @param mode: new operating mode.
 */
void radio_setOpmode(const enum opmode mode);

/**
 * Check if digital squelch is opened, that is if a CTC/DCS code is being
 * detected.
 *
 * @return true if RX digital squelch is enabled and if the configured CTC/DCS
 * code is present alongside the carrier.
 */
bool radio_checkRxDigitalSquelch();

/**
 * Enable AF output towards the speakers.
 */
void radio_enableAfOutput();

/**
 * Disable AF output towards the speakers.
 */
void radio_disableAfOutput();

/**
 * Enable the RX stage.
 */
void radio_enableRx();

/**
 * Enable the TX stage.
 */
void radio_enableTx();

#if defined(CONFIG_OOK) || defined(CONFIG_CW)
/** Start a timer-driven keyed-carrier pulse sequence while the radio is in TX. */
int radio_ookTransmit(const struct ook_pulse *pulses, size_t count);

/** Return true while the keyed-carrier pulse sequence is being emitted. */
bool radio_ookActive();
#endif

/**
 * While transmitting, replace the TX CTCSS tone or DCS code by its tail
 * signal, so that receivers close their tone squelch before the carrier
 * drops, or bring the tone back. The carrier stays on either way. Turning a
 * CTCSS tone around takes some 20 ms, in which the call waits. Only
 * targets with CONFIG_TONE_TAIL implement it.
 *
 * @param enable: true for the tail signal, false for the channel's tone.
 */
void radio_setToneTail(const bool enable);

/**
 * While transmitting, put the radio's tone generator on the TX audio in
 * place of the microphone, at a frequency, for a roger beep; 0 Hz keeps the
 * microphone out and sends silence. Only targets with CONFIG_ROGER_BEEP
 * implement it.
 *
 * @param freqHz: tone frequency in Hz, 0 for silence.
 */
void radio_setTxBeep(const uint16_t freqHz);

/**
 * End a roger beep: the microphone back on the TX audio. Only targets with
 * CONFIG_ROGER_BEEP implement it.
 */
void radio_endTxBeep();

/**
 * While transmitting in FM, take the TX audio from the line input, which the
 * MCU feeds, or from the microphone; the carrier stays. Only targets with
 * CONFIG_DTMF_KEYS implement it.
 *
 * @param line: true for the line input.
 */
void radio_setTxLineIn(const bool line);

/**
 * Arm the RX CTCSS detector on a tone of a tone search, in place of the
 * configured CTCSS tone or DCS code; radio_checkRxDigitalSquelch() then
 * reports that tone. Only targets with CONFIG_TONE_SEARCH implement it.
 *
 * @param tone: CTCSS tone, 0.1 Hz, as in ctcss_tone[]; 0 ends the search,
 * a CTCSS or DCS probe, and arms the configured detector again.
 */
void radio_probeRxCtcss(const uint16_t tone);

/**
 * Arm the RX CDCSS detector on a DCS code of a tone search, in place of the
 * configured CTCSS tone or DCS code; radio_checkRxDigitalSquelch() then
 * reports that code. radio_probeRxCtcss(0) ends it. Only targets with
 * CONFIG_TONE_SEARCH implement it.
 *
 * @param code: DCS code, as in dcs_codes[].
 * @param inverted: true for the inverted polarity.
 */
void radio_probeRxDcs(const uint16_t code, const bool inverted);

/**
 * Retune the receiver to a frequency in the band it is in, and change
 * nothing else: the band scope calls it for each bin, where a full
 * radio_updateConfiguration() would cost too much time. Only targets with
 * CONFIG_BAND_SCOPE implement it.
 *
 * @param freq: receive frequency, Hz, in the band of rxFrequency.
 */
void radio_setRxFrequency(const freq_t freq);

/**
 * Disable both the RX and TX stages, as long as transmission of CTC/DCS code
 * and digital squelch.
 */
void radio_disableRtx();

/**
 * Update configuration of the radio module to match the one currently described
 * by the rtxStatus_t configuration data structure.
 * This function has to be called whenever the configuration data structure has
 * been updated, to ensure all the operating parameters of the radio driver are
 * correctly configured.
 */
void radio_updateConfiguration();

/**
 * Get the current RSSI level in dBm.
 *
 * @return RSSI level in dBm.
 */
rssi_t radio_getRssi();

/**
 * Get the noise level of the received audio, for the noise squelch
 * (core/noise_squelch.h). Only on targets with CONFIG_NOISE_SQUELCH.
 *
 * @return noise level, lower is cleaner.
 */
uint8_t radio_getNoise();

/**
 * Get the current operating status of the radio module.
 *
 * @return current operating status.
 */
enum opstatus radio_getStatus();

#ifdef __cplusplus
}
#endif

#endif /* RADIO_H */
