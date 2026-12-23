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
 * What an I2S input carries, passed as the audio device config, cast to
 * `const void *`.
 */
enum stm32I2sMode {
    STM32_I2S_MIC = 0, ///< Microphone samples.
    STM32_I2S_RX_TAP,  ///< FM receive audio, CONFIG_RX_TAP_I2S only.
};

/**
 * Audio input from an external I2S master, on I2S3 in slave receive mode,
 * 16 bit samples in 32 bit frames, Philips standard. Only the left channel
 * is kept. The sample rate, 8 kHz, is set by the master.
 *
 * The microphone mode ignores the stream sample rate. The RX tap mode takes
 * 8 kHz or 24 kHz, the 8 kHz stream upsampled by 3; the buffer size must
 * then be a multiple of 3, of 6 in circular double mode, or start fails with
 * -EINVAL. After a tap start finds no I2S clock (-ETIMEDOUT), tap starts
 * fail at once with -ETIMEDOUT for 1 s.
 *
 * Peripherals: SPI3/I2S3, DMA1 stream 0 channel 0. Pins: WS on PA15, CK on
 * PC10, SD on PC12.
 */
extern const struct audioDriver stm32_i2s_audio_driver;

#ifdef __cplusplus
}
#endif

#endif // STM32_I2S_H
