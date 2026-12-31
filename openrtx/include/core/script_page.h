/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCRIPT_PAGE_H
#define SCRIPT_PAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/http.h"
#include "core/script.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Scripts that write a web page, docs/specs/net-services.md, Page scripts:
 * the engine of core/script.h apart from the scripts of core/script_run.h,
 * with other permissions. ECHO writes the page; $form.NAME reads a value of
 * the request. Commands pass core/net_guard.h, so none transmits, whatever
 * the settings of the scripts allow. On the host link thread only.
 */

#define SCRIPT_PAGE_MS 10000    ///< Longest time a page may take to make.
#define SCRIPT_PAGE_BYTES 16384 ///< Longest page.
#define SCRIPT_PAGE_HEAP 12288  ///< Heap that must be free to start.

struct scriptPage;

/**
 * The request a page is made for.
 */
struct scriptPageRequest {
    const char *form;  ///< Query or form, encoded, copied.
    const char *token; ///< $form.token, for the forms of the page; kept.
    size_t len;        ///< Bytes of form.
    bool changes;      ///< It may run commands.
};

/**
 * Compile a script and prepare to run it.
 *
 * @param page: set to it, NULL on failure.
 * @param path: file of the script.
 * @param request: the request.
 * @param now: tick, ms.
 * @param error: filled for an error in the script.
 * @return 0, -EINVAL or -EFBIG for an error in the script, -ENOMEM, or the
 * error of the file system.
 */
int scriptPage_start(struct scriptPage **page, const char *path,
                     const struct scriptPageRequest *request,
                     const uint32_t now, struct scriptError *error);

/**
 * Let the script go on, as long as what it writes fits. An error ends the
 * page with a line that names it.
 *
 * @param page: the page.
 * @param t: where to.
 * @param now: tick, ms.
 * @return true when the page is over.
 */
bool scriptPage_fill(struct scriptPage *page, struct httpText *t,
                     const uint32_t now);

/**
 * End a script and free its memory.
 *
 * @param page: the page, or NULL.
 */
void scriptPage_free(struct scriptPage *page);

#ifdef __cplusplus
}
#endif

#endif // SCRIPT_PAGE_H
