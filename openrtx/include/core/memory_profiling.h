/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MEMORY_PROFILING_H
#define MEMORY_PROFILING_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \return stack size of the caller thread.
 */
unsigned int getStackSize();

/**
 * \return absolute free stack of current thread.
 * Absolute free stack is the minimum free stack since the thread was
 * created.
 */
unsigned int getAbsoluteFreeStack();

/**
 * \return current free stack of current thread.
 * Current free stack is the free stack at the moment when the this
 * function is called.
 */
unsigned int getCurrentFreeStack();

/**
 * \return heap size which is defined in the linker script The heap is
 * shared among all threads, therefore this function returns the same value
 * regardless which thread is called in.
 */
unsigned int getHeapSize();

/**
 * \return absolute (not current) free heap.
 * Absolute free heap is the minimum free heap since the program started.
 * The heap is shared among all threads, therefore this function returns
 * the same value regardless which thread is called in.
 */
unsigned int getAbsoluteFreeHeap();

/**
 * \return current free heap.
 * Current free heap is the free heap at the moment when the this
 * function is called.
 * The heap is shared among all threads, therefore this function returns
 * the same value regardless which thread is called in.
 */
unsigned int getCurrentFreeHeap();

/**
 * Stack use of one thread, as memprof_threadStacks() reports it.
 */
struct threadStack {
    const char *name; ///< Name given at registration.
    uint32_t size;    ///< Stack size, in bytes.
    uint32_t minFree; ///< Lowest free stack since the thread started.
};

/**
 * Record the calling thread's stack, so that memprof_threadStacks() can
 * report it from any thread. Call it once at the start of the thread; a
 * thread started again under the same name replaces its entry. Does nothing
 * where stacks cannot be profiled, and when the table is full.
 *
 * @param name: name of the thread, a string that outlives it.
 */
void memprof_registerThread(const char *name);

/**
 * Snapshot the calling thread's registered stack and stop scanning it. Call
 * immediately before the thread returns, while its stack is still valid.
 * The snapshot excludes stack use after this call. Does nothing if this
 * thread is not registered, or where stacks cannot be profiled.
 */
void memprof_finishThread(void);

/**
 * Stack use of the registered threads, worst case since each started: the
 * stack is scanned for the fill pattern the kernel writes at thread creation.
 * A thread calling memprof_finishThread() retains its last snapshot until
 * registration under the same name replaces it. Threads must call it before
 * exiting to avoid leaving an invalid stack pointer in the table.
 *
 * @param out: destination.
 * @param max: entries out can hold.
 * @return the number of entries written.
 */
size_t memprof_threadStacks(struct threadStack *out, size_t max);

#ifdef __cplusplus
}
#endif

#endif /* MEMORY_PROFILING_H */
