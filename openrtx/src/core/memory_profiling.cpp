/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/memory_profiling.h"
#include <string.h>

#ifdef _MIOSIX

#include <miosix.h>
#include <pthread.h>

/*
 * Eleven threads register today (ui, main, rtx, hostlink, log, MTP, the
 * codec2 and AMBE encoders and decoders, SSTV RX); the host link report has
 * room for 16 (STACKS_MAX in core/hostlink.c), 12 bytes each.
 */
#define MAX_THREADS 16

struct registeredStack {
    const char *name;
    const unsigned int *bottom;
    uint32_t size;
    uint32_t minFree;
};

static struct registeredStack stacks[MAX_THREADS];
static size_t stackCount;
static pthread_mutex_t stacksMutex = PTHREAD_MUTEX_INITIALIZER;

/*
 * Provide a C-callable wrapper for the corresponding miosix functions.
 */

unsigned int getStackSize()
{
    return miosix::MemoryProfiling::getStackSize();
}

unsigned int getAbsoluteFreeStack()
{
    return miosix::MemoryProfiling::getAbsoluteFreeStack();
}

unsigned int getCurrentFreeStack()
{
    return miosix::MemoryProfiling::getCurrentFreeStack();
}

unsigned int getHeapSize()
{
    return miosix::MemoryProfiling::getHeapSize();
}

unsigned int getAbsoluteFreeHeap()
{
    return miosix::MemoryProfiling::getAbsoluteFreeHeap();
}

unsigned int getCurrentFreeHeap()
{
    return miosix::MemoryProfiling::getCurrentFreeHeap();
}

void memprof_registerThread(const char *name)
{
    pthread_mutex_lock(&stacksMutex);

    size_t i = 0;
    while ((i < stackCount) && (strcmp(stacks[i].name, name) != 0))
        i++;

    if (i < MAX_THREADS) {
        stacks[i].name = name;
        stacks[i].bottom = miosix::Thread::getStackBottom();
        stacks[i].size = miosix::Thread::getStackSize();
        if (i == stackCount)
            stackCount++;
    }

    pthread_mutex_unlock(&stacksMutex);
}

/*
 * Bytes at the bottom of a stack still holding the fill pattern, less the
 * context the kernel may save there, as MemoryProfiling counts it.
 */
static uint32_t untouched(const struct registeredStack *stack)
{
    const unsigned int *walk = stack->bottom;
    uint32_t count = 0;

    while ((count < stack->size) && (*walk == miosix::STACK_FILL)) {
        walk++;
        count += sizeof(*walk);
    }

    if (count <= miosix::CTXSAVE_ON_STACK)
        return 0;

    return count - miosix::CTXSAVE_ON_STACK;
}

void memprof_finishThread()
{
    const unsigned int *bottom = miosix::Thread::getStackBottom();
    pthread_mutex_lock(&stacksMutex);

    for (size_t i = 0; i < stackCount; i++) {
        if (stacks[i].bottom == bottom) {
            stacks[i].minFree = untouched(&stacks[i]);
            stacks[i].bottom = nullptr;
            break;
        }
    }

    pthread_mutex_unlock(&stacksMutex);
}

size_t memprof_threadStacks(struct threadStack *out, size_t max)
{
    pthread_mutex_lock(&stacksMutex);

    size_t n = 0;
    for (; (n < stackCount) && (n < max); n++) {
        out[n].name = stacks[n].name;
        out[n].size = stacks[n].size;
        out[n].minFree = stacks[n].bottom ? untouched(&stacks[n]) :
                                            stacks[n].minFree;
    }

    pthread_mutex_unlock(&stacksMutex);
    return n;
}

#else

/*
 * No memory profiling is possible on x86/64 machines, thus all the functions
 * return 0.
 */

unsigned int getStackSize()
{
    return 0;
}

unsigned int getAbsoluteFreeStack()
{
    return 0;
}

unsigned int getCurrentFreeStack()
{
    return 0;
}

unsigned int getHeapSize()
{
    return 0;
}

unsigned int getAbsoluteFreeHeap()
{
    return 0;
}

unsigned int getCurrentFreeHeap()
{
    return 0;
}

void memprof_registerThread(const char *name)
{
    (void) name;
}

void memprof_finishThread()
{
}

size_t memprof_threadStacks(struct threadStack *out, size_t max)
{
    (void) out;
    (void) max;
    return 0;
}

#endif
