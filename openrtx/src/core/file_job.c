/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/file_job.h"
#include "core/memory_profiling.h"
#include "core/threads.h"

/*
 * Heap left to the others when a job starts: the buffers of the file work
 * itself (1.5 KB) and what a DMR transmission takes, the most of all at once
 * (13.6 KB: codec thread and microphone buffer, core/dmr_codec.c).
 */
#define HEAP_RESERVE 15360U

static void *jobThread(void *arg)
{
    struct fileJob *job = arg;

    memprof_registerThread(job->name);
    job->work();
    memprof_finishThread();
    __atomic_store_n(&job->done, true, __ATOMIC_RELEASE);
    return NULL;
}

bool fileJob_start(struct fileJob *job, const char *name, void (*work)(void),
                   const size_t stackSize)
{
    // 0 where the heap is not measured
    const size_t freeHeap = getCurrentFreeHeap();
    pthread_attr_t attr;

    if ((freeHeap != 0) && (freeHeap < (stackSize + HEAP_RESERVE)))
        return false;

    job->name = name;
    job->work = work;
    job->done = false;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stackSize);
#ifdef _MIOSIX
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_LOW;
    pthread_attr_setschedparam(&attr, &param);
#endif
    job->active = pthread_create(&job->thread, &attr, jobThread, job) == 0;
    pthread_attr_destroy(&attr);

    return job->active;
}

bool fileJob_isDone(const struct fileJob *job)
{
    return job->active && __atomic_load_n(&job->done, __ATOMIC_ACQUIRE);
}

void fileJob_join(struct fileJob *job)
{
    if (job->active == false)
        return;

    pthread_join(job->thread, NULL);
    job->active = false;
}
