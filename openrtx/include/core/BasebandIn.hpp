/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BASEBAND_IN_H
#define BASEBAND_IN_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include <cstddef>
#include <cstdint>
#include <memory>

/**
 * Baseband of the receiver as blocks of 40 ms at 24 kHz, for the software
 * modems.
 */
class BasebandIn
{
public:
    static constexpr uint32_t SAMPLE_RATE = 24000; ///< Hz.

    /**
     * Constructor.
     */
    BasebandIn();

    /**
     * Destructor.
     */
    ~BasebandIn();

    /**
     * Allocate the buffer and start sampling.
     *
     * @return 0 on success, -ENOMEM without memory for the buffer.
     */
    int start();

    /**
     * Stop sampling and free the buffer.
     */
    void stop();

    /**
     * Wait for the next block.
     *
     * @return the samples, no data after a wait of 5 ms if the path is not
     * open.
     */
    dataBlock_t read();

private:
    static constexpr size_t BLOCK_SAMPLES = SAMPLE_RATE / 25;

    std::unique_ptr<int16_t[]> buffer; ///< Two blocks, while sampling.
    streamId stream;                   ///< Input stream.
    pathId path;                       ///< Radio to MCU path.
};

#endif // BASEBAND_IN_H
