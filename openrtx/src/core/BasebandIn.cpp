/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/BasebandIn.hpp"
#include "interfaces/delays.h"
#include <cerrno>
#include <new>

BasebandIn::BasebandIn() : stream(-1), path(-1)
{
}

BasebandIn::~BasebandIn()
{
    stop();
}

int BasebandIn::start()
{
    buffer.reset(new (std::nothrow) int16_t[2 * BLOCK_SAMPLES]);
    if (!buffer)
        return -ENOMEM;

    path = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    stream = audioStream_start(path, buffer.get(), 2 * BLOCK_SAMPLES,
                               SAMPLE_RATE, STREAM_INPUT | BUF_CIRC_DOUBLE);
    return 0;
}

void BasebandIn::stop()
{
    if (stream >= 0)
        audioStream_terminate(stream);
    audioPath_release(path);
    stream = -1;
    path = -1;
    buffer.reset();
}

dataBlock_t BasebandIn::read()
{
    dataBlock_t block = { NULL, 0 };

    if ((stream >= 0) && (audioPath_getStatus(path) == PATH_OPEN))
        block = inputStream_getData(stream);
    if (block.data == NULL)
        sleepFor(0u, 5u);

    return block;
}
