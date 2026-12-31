/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FILE_JOB_H
#define FILE_JOB_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Long file work off the UI thread (docs/specs/config-files.md): a thread
 * that exists only for the work, so that its stack is on the heap only then.
 * It has the lowest priority, as the host link: waiting for the flash keeps
 * the processor busy, and above it the host link would stop meanwhile.
 */

/**
 * One piece of work. All zero, it is idle.
 */
struct fileJob {
    pthread_t thread;   ///< Valid while active.
    void (*work)(void); ///< What it does.
    const char *name;   ///< In the stack report, a string that stays.
    bool active;        ///< Started and not yet joined.
    bool done;          ///< The work ended; set by the thread.
};

/**
 * Start the work in a thread of its own.
 *
 * @param job: an idle job.
 * @param name: name of the thread, a string that outlives it.
 * @param work: the work.
 * @param stackSize: bytes of stack.
 * @return false when the heap has no room for the stack and a reserve for
 * the others: nothing was started, the caller may do the work itself.
 */
bool fileJob_start(struct fileJob *job, const char *name, void (*work)(void),
                   const size_t stackSize);

/**
 * @param job: a job.
 * @return true once the work of a started job ended: fileJob_join() then
 * does not wait.
 */
bool fileJob_isDone(const struct fileJob *job);

/**
 * Wait for the end of a job and free its thread; the job is idle again. Does
 * nothing for an idle one.
 *
 * @param job: a job.
 */
void fileJob_join(struct fileJob *job);

#ifdef __cplusplus
}
#endif

#endif // FILE_JOB_H
