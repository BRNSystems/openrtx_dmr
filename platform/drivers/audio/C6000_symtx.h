/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef C6000_SYMTX_H
#define C6000_SYMTX_H

#include <stdbool.h>
#include "interfaces/audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Output driver for SINK_RTX on stock MD-UV3x0 radios. A stream at a symbol
 * rate (4800 or 2400 symbols/s) carries one 4FSK symbol per sample, -3, -1,
 * +1, +3 or 0 for idle, and is sent through the HR_C6000 physical layer
 * mode; any other stream is passed to the PWM driver, whose configuration
 * is the device's config field. Circular double buffer only, each half a
 * whole number of 144-symbol slots. Single instance. Design in
 * docs/specs/hrc6000-symbol-tx.md.
 */
extern const struct audioDriver C6000_symtx_audio_driver;

/**
 * Tell whether the power amplifier may be on: from the second timeslot of a
 * symbol transmission until its end. Before, the modulator is not yet on
 * its idle level (modem-hrc6000.md 10.3).
 *
 * @return true if the PA may be on.
 */
bool C6000symtx_paAllowed();

/**
 * Driver task: serves the timeslot interrupt. To be called every 1 ms from
 * the HR_C6000 audio thread.
 */
void C6000symtx_task();

#ifdef __cplusplus
}
#endif

#endif // C6000_SYMTX_H
