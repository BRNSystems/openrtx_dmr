/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

namespace miosix
{
constexpr unsigned int STACK_FILL = 0xbbbbbbbb;
constexpr unsigned int CTXSAVE_ON_STACK = 8;

class Thread
{
public:
    static const unsigned int *getStackBottom();
    static int getStackSize();
};

class MemoryProfiling
{
public:
    static unsigned int getStackSize()
    {
        return 0;
    }
    static unsigned int getAbsoluteFreeStack()
    {
        return 0;
    }
    static unsigned int getCurrentFreeStack()
    {
        return 0;
    }
    static unsigned int getHeapSize()
    {
        return 0;
    }
    static unsigned int getAbsoluteFreeHeap()
    {
        return 0;
    }
    static unsigned int getCurrentFreeHeap()
    {
        return 0;
    }
};
}
