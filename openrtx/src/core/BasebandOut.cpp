/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/BasebandOut.hpp"
#include <algorithm>
#include <cerrno>
#include <new>

BasebandOut::BasebandOut()
    : idle(nullptr), used(0), stream(-1), path(-1), scale(UNITS_PER_HZ)
{
}

BasebandOut::~BasebandOut()
{
    terminate();
}

int BasebandOut::start(const bool invert)
{
    buffer.reset(new (std::nothrow) int16_t[2 * BLOCK_SAMPLES]());
    if (!buffer)
        return -ENOMEM;

    path = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (path >= 0)
        stream = audioStream_start(path, buffer.get(), 2 * BLOCK_SAMPLES,
                                   SAMPLE_RATE,
                                   STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (stream < 0) {
        terminate();
        return -EBUSY;
    }

    scale = invert ? -UNITS_PER_HZ : UNITS_PER_HZ;
    idle = outputStream_getIdleBuffer(stream);
    used = 0;
#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
#endif
#ifdef CONFIG_TX_LOW_SHELF
    lowShelf.reset();
#endif
    return 0;
}

void BasebandOut::write(const float hz)
{
    if (idle == nullptr)
        return;

    float out = hz * scale;
#ifdef CONFIG_TX_LOW_SHELF
    out = lowShelf(out);
#endif
#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    out = pwmComp(out);
#endif
    out = std::min<float>(std::max<float>(out, INT16_MIN), INT16_MAX);

    idle[used] = static_cast<int16_t>(out);
    used++;
    if (used == BLOCK_SAMPLES)
        swap();
}

void BasebandOut::stop()
{
    if (stream >= 0) {
        while (used != 0)
            write(0.0f);
        audioStream_stop(stream);
        stream = -1;
    }

    terminate();
}

void BasebandOut::terminate()
{
    if (stream >= 0)
        audioStream_terminate(stream);
    audioPath_release(path);
    stream = -1;
    path = -1;
    idle = nullptr;
    buffer.reset();
}

void BasebandOut::swap()
{
    used = 0;
    // A lost path stops the stream: without the wait nothing is sent
    if (audioPath_getStatus(path) != PATH_OPEN)
        return;

    outputStream_sync(stream, true);
    idle = outputStream_getIdleBuffer(stream);
}
