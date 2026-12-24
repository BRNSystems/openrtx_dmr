/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/SymbolStream.hpp"
#include "hwconfig.h"
#include <algorithm>
#include <cstring>

/*
 * Half of the stream, in symbols. Targets whose modem takes symbols in
 * blocks set it to a multiple of the block; 40 ms otherwise.
 */
#ifndef CONFIG_SYMBOL_TX_HALF
#define CONFIG_SYMBOL_TX_HALF 192
#endif

static constexpr size_t HALF = CONFIG_SYMBOL_TX_HALF;
static constexpr uint32_t SYMBOL_RATE = 4800;

SymbolStream::SymbolStream()
    : idle(nullptr)
    , fill(0)
    , outStream(-1)
    , outPath(-1)
    , pathOpen(false)
    , streaming(false)
{
}

SymbolStream::~SymbolStream()
{
    terminate();
}

void SymbolStream::init()
{
    buffer = std::make_unique<stream_sample_t[]>(2 * HALF);
    idle = buffer.get();
    fill = 0;
}

void SymbolStream::terminate()
{
    if (streaming)
        audioStream_terminate(outStream);

    if (pathOpen)
        release();

    buffer.reset();
    idle = nullptr;
}

bool SymbolStream::start()
{
    if (pathOpen)
        return true;

    outPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (outPath < 0)
        return false;

    pathOpen = true;
    streaming = false;
    idle = buffer.get();
    fill = 0;
    return true;
}

void SymbolStream::write(const int8_t *symbols, const size_t count)
{
    size_t done = 0;

    while (pathOpen && (done < count)) {
        size_t n = std::min(count - done, HALF - fill);

        for (size_t i = 0; i < n; i++)
            idle[fill + i] = symbols[done + i];

        fill += n;
        done += n;

        if (fill == HALF)
            nextHalf();
    }
}

void SymbolStream::stop()
{
    if (pathOpen == false)
        return;

    bool pending = (fill > 0);
    if (pending)
        memset(&idle[fill], 0, (HALF - fill) * sizeof(stream_sample_t));

    if (streaming == false) {
        // Half 0 full and half 1 begun, or half 0 begun only
        bool second = (idle != buffer.get());

        if ((second == false) && (pending == false)) {
            release();
            return;
        }

        if (startStream() == false)
            return;

        if (second)
            outputStream_sync(outStream, true);
    } else if (pending) {
        outputStream_sync(outStream, true);
    }

    audioStream_stop(outStream);
    release();
}

void SymbolStream::nextHalf()
{
    fill = 0;

    if (streaming == false) {
        if (idle == buffer.get()) {
            idle += HALF;
            return;
        }

        if (startStream() == false)
            return;
    }

    if (audioPath_getStatus(outPath) != PATH_OPEN)
        return;

    // Wait for the half being sent, then fill it next
    outputStream_sync(outStream, true);
    stream_sample_t *next = outputStream_getIdleBuffer(outStream);
    if (next == nullptr) {
        release();
        return;
    }

    idle = next;
}

bool SymbolStream::startStream()
{
    outStream = audioStream_start(outPath, buffer.get(), 2 * HALF, SYMBOL_RATE,
                                  STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (outStream < 0) {
        release();
        return false;
    }

    streaming = true;
    return true;
}

void SymbolStream::release()
{
    audioPath_release(outPath);
    outPath = -1;
    outStream = -1;
    pathOpen = false;
    streaming = false;
    idle = buffer.get();
    fill = 0;
}
