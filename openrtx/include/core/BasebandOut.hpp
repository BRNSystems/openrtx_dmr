/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BASEBAND_OUT_H
#define BASEBAND_OUT_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "core/low_shelf.hpp"
#include "hwconfig.h"
#include "protocols/M17/PwmCompensator.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>

/**
 * Baseband of the FM transmitter at 48 kHz, written sample by sample as the
 * frequency wanted, with the corrections of the output of the target.
 */
class BasebandOut
{
public:
    static constexpr uint32_t SAMPLE_RATE = 48000; ///< Hz.

    /**
     * Constructor.
     */
    BasebandOut();

    /**
     * Destructor.
     */
    ~BasebandOut();

    /**
     * Allocate the buffer and open the path to the transmitter.
     *
     * @param invert: true for a transmitter that inverts the baseband.
     * @return 0 on success, -ENOMEM without memory, -EBUSY without the path.
     */
    int start(const bool invert);

    /**
     * Send a sample, waiting while the buffer is full.
     *
     * @param hz: deviation, Hz.
     */
    void write(const float hz);

    /**
     * Send what was written, wait for its end, and free the buffer.
     */
    void stop();

    /**
     * Free the buffer without waiting.
     */
    void terminate();

private:
    /**
     * Give a full block to the stream and wait for the next one.
     */
    void swap();

    static constexpr size_t BLOCK_SAMPLES = SAMPLE_RATE / 25;

    /**
     * Sample per Hz of deviation. The M17 modulator, measured on the air,
     * makes its outer symbols of 2400 Hz with 23000 times 3 times the 0.316
     * its shaping filter has at steady state.
     */
    static constexpr float UNITS_PER_HZ = 23000.0f * 3.0f * 0.3162f / 2400.0f;

    std::unique_ptr<int16_t[]> buffer; ///< Two blocks, while sending.
    stream_sample_t *idle;             ///< Block being filled.
    size_t used;                       ///< Samples in it.
    streamId stream;                   ///< Output stream.
    pathId path;                       ///< MCU to radio path.
    float scale;                       ///< Units per Hz, with the sign.
#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    PwmCompensator pwmComp;            ///< Of the PWM output.
#endif
#ifdef CONFIG_TX_LOW_SHELF
    LowShelf lowShelf{ CONFIG_TX_LOW_SHELF_EXCESS, CONFIG_TX_LOW_SHELF_HZ,
                       SAMPLE_RATE }; ///< Of the transmitter.
#endif
};

#endif // BASEBAND_OUT_H
