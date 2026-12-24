/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef C6000_SYMTX_H
#define C6000_SYMTX_H

#include <stdbool.h>
#include "interfaces/audio.h"
#include "interfaces/chip_modem.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Output driver for SINK_RTX on stock MD-UV3x0 radios. A stream at a symbol
 * rate (4800 or 2400 symbols/s) carries one 4FSK symbol per sample, -3, -1,
 * +1, +3 or 0 for idle, and is sent through the HR_C6000 physical layer
 * mode; any other stream is passed to the PWM driver, whose configuration
 * is the device's config field. Circular double buffer only, each half a
 * whole number of 144-symbol slots. A stop returns once the last symbol
 * and one idle slot are sent. Single instance. Design in
 * docs/specs/hrc6000-symbol-tx.md.
 */
extern const struct audioDriver C6000_symtx_audio_driver;

/**
 * Set the function that keys the power amplifier. The driver calls it with
 * true at the second timeslot of a symbol transmission, when the modulator
 * has reached its idle level (modem-hrc6000.md 10.3), and with false at the
 * end of the session or at a terminate. Called from the HR_C6000 audio
 * thread, or from the thread that terminates the stream, with the driver's
 * lock held: it must not call back into the driver. The PA pins are the
 * radio driver's, which sets this function at its initialization.
 *
 * @param paKey: function keying the PA on or off.
 */
void C6000symtx_setPaControl(void (*paKey)(const bool on));

/**
 * Read the transmit counters and state: the tx fields and paOn of the
 * modem statistics.
 *
 * @param stats: statistics to fill.
 */
void C6000symtx_stats(struct chipModemStats *stats);

/**
 * Set how symbols are written into the TX RAM, from the next slot.
 *
 * @param map: dibits of the symbols, enum chipDibits.
 * @param idle: idle pattern, enum chipIdle.
 */
void C6000symtx_setFormat(const uint8_t map, const uint8_t idle);

/**
 * Set the time without a timeslot interrupt that ends a session.
 *
 * @param ms: timeout, in ms.
 */
void C6000symtx_setTimeout(const uint32_t ms);

/**
 * Driver task: serves the timeslot interrupt. To be called every 1 ms from
 * the HR_C6000 audio thread.
 */
void C6000symtx_task();

#ifdef __cplusplus
}
#endif

#endif // C6000_SYMTX_H
