/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef POCSAG_RX_H
#define POCSAG_RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/datetime.h"
#include "core/text_file.h"
#include "protocols/data/flex.h"
#include "protocols/data/pocsag.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What POCSAG receive keeps: the RICs to accept, from a CSV file on the
 * flash file system, and the last pages received, in RAM.
 *
 * The RIC file holds one RIC per line, decimal, and an optional name shown
 * instead of the number. The number may be the capcode of a FLEX pager:
 *
 *     ric,name
 *     1234567,Club
 *     8,Test
 *
 * A line starting with # and the header line are skipped; a line that is
 * not a RIC is skipped and logged with its number.
 */

#define POCSAG_RICS_FILE "/pocsag/rics.csv" ///< RICs of the Listed filter.
#define POCSAG_RICS_MAX 32U                 ///< RICs read, at most.
#define POCSAG_RIC_NAME_SIZE 12U            ///< Name of a RIC, with NUL.
#define POCSAG_RX_LOG_SIZE 10U              ///< Pages kept.
#define POCSAG_PAGES_DIR "/pocsag"          ///< Directory of the files.
#define POCSAG_PAGES_FILE "/pocsag/pages.csv" ///< Received pages, appended.

/**
 * Pages that receive accepts, setting pocsagRicFilter.
 */
enum pocsagRicFilter {
    POCSAG_RIC_FILTER_ALL = 0, ///< Own RIC only if set, else every RIC.
    POCSAG_RIC_FILTER_LISTED,  ///< Own RIC and the RICs of the file.
    POCSAG_RIC_FILTERS,        ///< Number of choices, not a choice.
};

/**
 * For how long the same page is taken as a copy, setting pocsag_copies.
 */
enum pocsagCopies {
    POCSAG_COPIES_ALL = 0, ///< Every copy is a page of its own.
    POCSAG_COPIES_30S,
    POCSAG_COPIES_2M,
    POCSAG_COPIES_5M,
    POCSAG_COPIES_15M,
    POCSAG_COPIES_NUM, ///< Number of choices, not a choice.
};

/**
 * What a received page is, pocsagRx_logPage().
 */
enum pocsagCopy {
    POCSAG_COPY_NEW = 0, ///< Not heard before.
    POCSAG_COPY_BETTER,  ///< Heard before, now with a better text.
    POCSAG_COPY_AGAIN,   ///< Heard before, as good or better.
};

/**
 * A RIC of the file.
 */
struct pocsagRic {
    uint32_t ric;                    ///< RIC or capcode.
    char name[POCSAG_RIC_NAME_SIZE]; ///< Name, empty for none.
};

/**
 * A received page.
 */
struct pocsagPage {
    uint32_t ric;                              ///< Capcode it went to.
    uint32_t heardAt;                          ///< Tick of the last copy, ms.
    datetime_t time;                           ///< When, UTC.
    uint8_t function;                          ///< Function bits, 0 to 3, or
                                               ///< the enum flexType.
    uint8_t wrong;                             ///< Wrong bits corrected.
    uint8_t copies;                            ///< How often it was heard.
    bool cut;                                  ///< Its end is missing.
    bool unsaved;                              ///< Not in the file yet.
    bool flex;                                 ///< Page of a FLEX pager.
    char text[POCSAG_MAX_MESSAGE_LENGTH + 1U]; ///< Text, NUL terminated.
};

/**
 * Parse one line of the RIC file.
 *
 * @param line: NUL terminated line, changed in place.
 * @param ric: filled with the RIC and its name.
 * @return 0 for a RIC, 1 for a comment, an empty or the header line,
 * -EINVAL for a line that is not a RIC.
 */
int pocsagRx_parseRicLine(char *line, struct pocsagRic *ric);

/**
 * Decide whether a page is kept.
 *
 * @param filter: an enum pocsagRicFilter value.
 * @param ownRic: setting pocsag_own_ric, 0 for none.
 * @param list: RICs of the file.
 * @param count: number of them.
 * @param ric: RIC of the page.
 * @return true to keep the page. With the Listed filter and neither an own
 * RIC nor a listed one, every page is kept, as with All.
 */
bool pocsagRx_accept(const uint8_t filter, const uint32_t ownRic,
                     const struct pocsagRic *list, const size_t count,
                     const uint32_t ric);

/**
 * Allocate the page log. Called once at boot.
 *
 * @return 0, -ENOMEM (no page is then kept).
 */
int pocsagRx_init(void);

/**
 * Read the RIC file, replacing the RICs held.
 *
 * @param report: lines taken and skipped, may be NULL.
 * @return 0, -ENOENT without the file (no RIC is then held), or the file
 * system's error.
 */
int pocsagRx_loadRics(struct textReport *report);

/**
 * pocsagRx_accept() with the RICs of the file, from any thread.
 */
bool pocsagRx_filter(const uint8_t filter, const uint32_t ownRic,
                     const uint32_t ric);

/**
 * Name of a RIC from the file.
 *
 * @param ric: the RIC.
 * @param name: receives its name, empty if it has none.
 * @param size: bytes of name.
 */
void pocsagRx_ricName(const uint32_t ric, char *name, const size_t size);

/**
 * Keep a received page, the oldest dropped when the log is full. A copy of
 * one in the log takes no place of its own: the better text stays, with the
 * time of the first (docs/specs/pocsag-copies.md).
 *
 * @param page: copied. All but copies and unsaved filled in.
 * @param copies: enum pocsagCopies, of the setting.
 * @return enum pocsagCopy.
 */
uint8_t pocsagRx_logPage(const struct pocsagPage *page, const uint8_t copies);

/**
 * @return number of pages kept.
 */
size_t pocsagRx_pageCount(void);

/**
 * Get a kept page.
 *
 * @param index: 0 for the newest.
 * @param page: filled with a copy.
 * @return true if there is a page at index.
 */
bool pocsagRx_getPage(const size_t index, struct pocsagPage *page);

/**
 * Append the pages received since the last call to POCSAG_PAGES_FILE, a
 * header first in a new file: date,time,ric,name,function,text, UTC. A
 * better copy of a page saved before is one more line. A page that left the log before it was saved is lost. Quick when there is
 * nothing to save; not from the rtx thread, it writes flash.
 *
 * @return 0, -ENODEV without a volume, or the file system's error (the
 * pages are then dropped, not tried again).
 */
int pocsagRx_savePages(void);

#ifdef __cplusplus
}
#endif

#endif // POCSAG_RX_H
