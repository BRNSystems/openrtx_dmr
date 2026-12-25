/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <sys/mman.h>
#include <unistd.h>

#include "core/memory_profiling.h"
#include "miosix.h"

static unsigned int *currentStack;
static int currentSize;

const unsigned int *miosix::Thread::getStackBottom()
{
    return currentStack;
}

int miosix::Thread::getStackSize()
{
    return currentSize;
}

TEST_CASE("Stack reports retain a finished run without scanning it",
          "[memprof]")
{
    const size_t pageSize = sysconf(_SC_PAGESIZE);
    auto *stack = static_cast<unsigned int *>(
        mmap(nullptr, pageSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    REQUIRE(stack != MAP_FAILED);
    std::fill_n(stack, pageSize / sizeof(*stack), miosix::STACK_FILL);
    stack[12] = 0;
    currentStack = stack;
    currentSize = pageSize;
    memprof_registerThread("sstv rx");

    struct threadStack report;
    REQUIRE(memprof_threadStacks(&report, 1) == 1);
    REQUIRE(report.size == pageSize);
    REQUIRE(report.minFree == 12 * sizeof(*stack) - miosix::CTXSAVE_ON_STACK);

    stack[8] = 0;
    memprof_finishThread();
    REQUIRE(munmap(stack, pageSize) == 0);
    REQUIRE(memprof_threadStacks(&report, 1) == 1);
    REQUIRE(report.minFree == 8 * sizeof(*stack) - miosix::CTXSAVE_ON_STACK);

    unsigned int next[16];
    std::fill_n(next, 16, miosix::STACK_FILL);
    next[4] = 0;
    currentStack = next;
    currentSize = sizeof(next);
    memprof_registerThread("sstv rx");
    REQUIRE(memprof_threadStacks(&report, 1) == 1);
    REQUIRE(report.size == sizeof(next));
    REQUIRE(report.minFree == 4 * sizeof(*next) - miosix::CTXSAVE_ON_STACK);

    currentStack = stack;
    memprof_finishThread();
    REQUIRE(memprof_threadStacks(&report, 1) == 1);
    REQUIRE(report.minFree == 4 * sizeof(*next) - miosix::CTXSAVE_ON_STACK);
    currentStack = next;
    memprof_finishThread();
}
