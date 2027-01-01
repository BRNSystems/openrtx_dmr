/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/pocsag_rx.h"
#include "core/csv.h"
#include "core/fs.h"
#include "core/utils.h"
#include <ctype.h>
#include <stdio.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define LINE_SIZE 64U ///< Longest line of the RIC file, with NUL.
#define PAGE_LINE_SIZE 160U ///< A line of the pages file, quoted text.
#define WRONG_SHARE 8U ///< One wrong character in so many is still a copy.
#define PAGES_HEADER "date,time,ric,name,function,text\n"

/**
 * Columns of the RIC file.
 */
enum column {
    COL_RIC = 0,
    COL_NAME,
    COL_COUNT,
};

/**
 * A read of the RIC file.
 */
struct loader {
    struct pocsagRic *list;    ///< RICs read.
    size_t count;              ///< Number of them.
    struct textReport *report; ///< Lines counted.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct pocsagRic *rics;
static size_t ricCount;
static struct pocsagPage *pages;
static size_t pageCount;
static size_t pageNext;
static volatile bool pageWaits; ///< A page is not saved yet.

int pocsagRx_parseRicLine(char *line, struct pocsagRic *ric)
{
    char *field[COL_COUNT];
    char *end;

    while (*line == ' ')
        line++;
    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;

    const int count = csv_split(line, field, ARRAY_SIZE(field));
    if (count < 0)
        return -EINVAL;
    if (strcmp(field[COL_RIC], "ric") == 0)
        return 1;
    if (!isdigit((unsigned char)field[COL_RIC][0]))
        return -EINVAL;

    const unsigned long n = strtoul(field[COL_RIC], &end, 10);
    if ((*end != '\0') || (n > FLEX_CAPCODE_MAX))
        return -EINVAL;

    memset(ric, 0, sizeof(*ric));
    ric->ric = (uint32_t)n;
    if (count > COL_NAME) {
        if (strlen(field[COL_NAME]) >= sizeof(ric->name))
            return -EINVAL;
        strcpy(ric->name, field[COL_NAME]);
    }

    return 0;
}

bool pocsagRx_accept(const uint8_t filter, const uint32_t ownRic,
                     const struct pocsagRic *list, const size_t count,
                     const uint32_t ric)
{
    const bool own = (ownRic != 0U) && (ownRic != POCSAG_ANY_RIC);

    if (own && (ric == ownRic))
        return true;
    if ((filter != POCSAG_RIC_FILTER_LISTED) || (count == 0U))
        return !own;

    for (size_t i = 0; i < count; i++) {
        if (list[i].ric == ric)
            return true;
    }

    return false;
}

int pocsagRx_init(void)
{
    // Empty: no page from before is listed or saved
    free(pages);
    pages = calloc(POCSAG_RX_LOG_SIZE, sizeof(*pages));
    pageCount = 0;
    pageNext = 0;
    pageWaits = false;
    return (pages != NULL) ? 0 : -ENOMEM;
}

static void onLine(void *ctx, char *line, uint16_t lineNo)
{
    struct loader *ld = ctx;
    struct pocsagRic ric;

    int ret = (line != NULL) ? pocsagRx_parseRicLine(line, &ric) : -E2BIG;
    if ((ret == 0) && (ld->count >= POCSAG_RICS_MAX))
        ret = -ENOSPC;
    if (ret == 0) {
        ld->list[ld->count] = ric;
        ld->count++;
    }

    textFile_count(ld->report, ret, POCSAG_RICS_FILE, lineNo);
}

int pocsagRx_loadRics(struct textReport *report)
{
    struct textReport local = { 0 };
    char line[LINE_SIZE];
    struct loader ld = {
        .list = malloc(POCSAG_RICS_MAX * sizeof(struct pocsagRic)),
        .count = 0,
        .report = (report != NULL) ? report : &local,
    };

    if (ld.list == NULL)
        return -ENOMEM;

    memset(ld.report, 0, sizeof(*ld.report));
    const int ret = textFile_read(POCSAG_RICS_FILE, line, sizeof(line), onLine,
                                  &ld);
    if ((ret < 0) || (ld.count == 0U)) {
        free(ld.list);
        ld.list = NULL;
        ld.count = 0U;
    }

    pthread_mutex_lock(&mutex);
    struct pocsagRic *old = rics;
    rics = ld.list;
    ricCount = ld.count;
    pthread_mutex_unlock(&mutex);
    free(old);

    return ret;
}

bool pocsagRx_filter(const uint8_t filter, const uint32_t ownRic,
                     const uint32_t ric)
{
    pthread_mutex_lock(&mutex);
    const bool keep = pocsagRx_accept(filter, ownRic, rics, ricCount, ric);
    pthread_mutex_unlock(&mutex);

    return keep;
}

void pocsagRx_ricName(const uint32_t ric, char *name, const size_t size)
{
    name[0] = '\0';
    pthread_mutex_lock(&mutex);
    for (size_t i = 0; i < ricCount; i++) {
        if (rics[i].ric == ric) {
            strncpy(name, rics[i].name, size - 1U);
            name[size - 1U] = '\0';
            break;
        }
    }
    pthread_mutex_unlock(&mutex);
}

/*
 * Whether two texts are the same page. Where both are right to the last bit,
 * another character is another page: a telephone number, a room.
 */
static bool isCopy(const struct pocsagPage *a, const struct pocsagPage *b)
{
    if ((a->ric != b->ric) || (a->function != b->function)
        || (a->flex != b->flex))
        return false;

    const size_t lenA = strlen(a->text);
    const size_t lenB = strlen(b->text);
    const size_t common = (lenA < lenB) ? lenA : lenB;
    if ((lenA != lenB) && !((lenA < lenB) ? a->cut : b->cut))
        return false;

    size_t differ = 0;
    for (size_t i = 0; i < common; i++)
        differ += (a->text[i] != b->text[i]) ? 1 : 0;

    // Too many wrong bits in a codeword are "corrected" to something else
    return (differ == 0)
        || (((a->wrong != 0) || (b->wrong != 0))
            && ((differ * WRONG_SHARE) <= common));
}

static bool isBetter(const struct pocsagPage *page,
                     const struct pocsagPage *than)
{
    const size_t len = strlen(page->text);
    const size_t thanLen = strlen(than->text);

    if (len != thanLen)
        return len > thanLen;
    return page->wrong < than->wrong;
}

/*
 * The page in the log that this one is a copy of, or NULL.
 */
static struct pocsagPage *findCopy(const struct pocsagPage *page,
                                   const uint8_t copies)
{
    static const uint16_t seconds[POCSAG_COPIES_NUM] = { 0, 30, 120, 300, 900 };
    const uint32_t longest = seconds[copies % POCSAG_COPIES_NUM] * 1000U;

    for (size_t i = 0; (longest != 0U) && (i < pageCount); i++) {
        if (((page->heardAt - pages[i].heardAt) < longest)
            && isCopy(page, &pages[i]))
            return &pages[i];
    }

    return NULL;
}

/*
 * Take what the copy has better, and count it.
 */
static uint8_t addCopy(struct pocsagPage *known, const struct pocsagPage *page)
{
    uint8_t result = POCSAG_COPY_AGAIN;

    known->heardAt = page->heardAt;
    if (known->copies < UINT8_MAX)
        known->copies++;
    if (isBetter(page, known)) {
        if (strcmp(known->text, page->text) != 0) {
            result = POCSAG_COPY_BETTER;
            known->unsaved = true;
            pageWaits = true;
        }
        memcpy(known->text, page->text, sizeof(known->text));
        known->wrong = page->wrong;
        known->cut = page->cut;
    }

    return result;
}

uint8_t pocsagRx_logPage(const struct pocsagPage *page, const uint8_t copies)
{
    uint8_t result = POCSAG_COPY_NEW;

    if (pages == NULL)
        return result;

    pthread_mutex_lock(&mutex);
    struct pocsagPage *known = findCopy(page, copies);
    if (known != NULL) {
        result = addCopy(known, page);
    } else {
        pages[pageNext] = *page;
        pages[pageNext].copies = 1;
        pages[pageNext].unsaved = true;
        pageNext = (pageNext + 1U) % POCSAG_RX_LOG_SIZE;
        if (pageCount < POCSAG_RX_LOG_SIZE)
            pageCount++;
        pageWaits = true;
    }
    pthread_mutex_unlock(&mutex);

    return result;
}

size_t pocsagRx_pageCount(void)
{
    return pageCount;
}

bool pocsagRx_getPage(const size_t index, struct pocsagPage *page)
{
    bool found = false;

    pthread_mutex_lock(&mutex);
    if (index < pageCount) {
        const size_t slot = (pageNext + POCSAG_RX_LOG_SIZE - 1U - index)
                          % POCSAG_RX_LOG_SIZE;
        *page = pages[slot];
        found = true;
    }
    pthread_mutex_unlock(&mutex);

    return found;
}

/*
 * The oldest page not saved yet, marked as saved.
 */
static bool takeUnsaved(struct pocsagPage *page)
{
    bool found = false;

    pthread_mutex_lock(&mutex);
    pageWaits = false;
    for (size_t age = pageCount; age > 0; age--) {
        struct pocsagPage *p = &pages[(pageNext + POCSAG_RX_LOG_SIZE - age)
                                      % POCSAG_RX_LOG_SIZE];
        if (p->unsaved == false)
            continue;
        if (found) {
            pageWaits = true;
            break;
        }
        p->unsaved = false;
        *page = *p;
        found = true;
    }
    pthread_mutex_unlock(&mutex);

    return found;
}

/*
 * One line of the pages file.
 */
static void pageLine(const struct pocsagPage *page, char *line)
{
    char name[POCSAG_RIC_NAME_SIZE];
    const datetime_t *t = &page->time;

    pocsagRx_ricName(page->ric, name, sizeof(name));
    snprintf(line, PAGE_LINE_SIZE, "20%02u-%02u-%02u,%02u:%02u:%02u,%lu",
             (unsigned)t->year, (unsigned)t->month, (unsigned)t->date,
             (unsigned)t->hour, (unsigned)t->minute, (unsigned)t->second,
             (unsigned long)page->ric);
    csv_append(line, PAGE_LINE_SIZE, name);
    const char function[2] = { (char)('0' + (page->function & 7U)), '\0' };
    csv_append(line, PAGE_LINE_SIZE, page->flex ? "flex" : function);
    csv_append(line, PAGE_LINE_SIZE, page->text);
    strncat(line, "\n", PAGE_LINE_SIZE - strlen(line) - 1U);
}

static int writeAll(struct fsFile *file, const char *text)
{
    const size_t len = strlen(text);
    const int ret = fs_write(file, text, len);

    if (ret < 0)
        return ret;
    return ((size_t)ret == len) ? 0 : -ENOSPC;
}

int pocsagRx_savePages(void)
{
    // Read without the lock: a page logged meanwhile waits for next time
    if (pageWaits == false)
        return 0;
    if (!fs_isMounted())
        return -ENODEV;

    struct fsFile *file = NULL;
    const int dir = fs_mkdir(POCSAG_PAGES_DIR);
    int ret = ((dir == 0) || (dir == -EEXIST)) ?
                  fs_open(&file, POCSAG_PAGES_FILE,
                          FS_O_WRITE | FS_O_CREATE | FS_O_APPEND) :
                  dir;
    const bool opened = (ret >= 0);

    if (opened && (fs_size(file) == 0))
        ret = writeAll(file, PAGES_HEADER);

    // After an error they are dropped, not tried again
    char line[PAGE_LINE_SIZE];
    struct pocsagPage page;
    while (takeUnsaved(&page)) {
        if (ret < 0)
            continue;
        pageLine(&page, line);
        ret = writeAll(file, line);
    }

    const int closed = opened ? fs_close(file) : 0;
    return (ret < 0) ? ret : closed;
}
