/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/pocsag_rx.h"
#include "core/csv.h"
#include "core/utils.h"
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define LINE_SIZE 64U ///< Longest line of the RIC file, with NUL.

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
    if ((*end != '\0') || (n > POCSAG_MAX_RIC))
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
    pages = malloc(POCSAG_RX_LOG_SIZE * sizeof(*pages));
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

void pocsagRx_logPage(const struct pocsagPage *page)
{
    if (pages == NULL)
        return;

    pthread_mutex_lock(&mutex);
    pages[pageNext] = *page;
    pageNext = (pageNext + 1U) % POCSAG_RX_LOG_SIZE;
    if (pageCount < POCSAG_RX_LOG_SIZE)
        pageCount++;
    pthread_mutex_unlock(&mutex);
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
