/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef STM32_I2S_H
#define STM32_I2S_H

#include "interfaces/audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Audio input from an external I2S master, on I2S3 in slave receive mode,
 * 16 bit samples in 32 bit frames, Philips standard. Only the left channel
 * is kept. The sample rate is set by the master: the stream sample rate is
 * not used.
 *
 * Peripherals: SPI3/I2S3, DMA1 stream 0 channel 0. Pins: WS on PA15, CK on
 * PC10, SD on PC12.
 */
extern const struct audioDriver stm32_i2s_audio_driver;

#ifdef __cplusplus
}
#endif

#endif // STM32_I2S_H
