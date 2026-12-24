/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef C6000_FMRX_H
#define C6000_FMRX_H

#include "interfaces/audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Input driver for SOURCE_RTX on stock MD-UV3x0 radios. An 8 kHz stream
 * delivers the HR_C6000's own FM demodulator output (0-2.75 kHz, flat),
 * read from the chip's FM copy RAM; any other stream is passed to the ADC
 * driver, whose instance and configuration are the device's. The buffer
 * size is a multiple of 512 samples. Single instance. Design in
 * docs/specs/hrc6000-fm-copy.md.
 */
extern const struct audioDriver C6000_fmrx_audio_driver;

/**
 * Driver task: serves the FM copy events. To be called every 1 ms from the
 * HR_C6000 audio thread.
 */
void C6000fmrx_task();

#ifdef __cplusplus
}
#endif

#endif // C6000_FMRX_H
