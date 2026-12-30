/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/ook_presets.h"
#include "core/csv.h"
#include "core/fs.h"
#include "core/scope.h"
#include "core/utils.h"
#include "interfaces/platform.h"
#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TMP_PATH OOK_PRESETS_FILE ".tmp"
#define GROW_STEP 8U    ///< Presets added to the array at a time.
#define NUMBER_SIZE 16U ///< Longest number or trit string, with NUL.
#define HEADER "name,protocol,code,argument,extra,pulse_us,repeats,freq_hz"

/**
 * Columns of a line.
 */
enum column {
    COL_NAME = 0,
    COL_PROTOCOL,
    COL_CODE,
    COL_ARGUMENT,
    COL_EXTRA,
    COL_PULSE,
    COL_REPEATS,
    COL_FREQ,
    COL_COUNT,
};

/**
 * What a read of the file builds.
 */
struct loader {
    struct ookPresets *list;   ///< Presets read.
    struct textReport *report; ///< Lines counted.
    int ret;                   ///< First error that stops the read.
};

static const char *protocolNames[OOK_PROTOCOL_COUNT] = {
    [OOK_PROTOCOL_PT2262] = "PT2262",
    [OOK_PROTOCOL_EV1527] = "EV1527",
    [OOK_PROTOCOL_RCSWITCH] = "rc-switch",
    [OOK_PROTOCOL_INTERTECHNO] = "Intertechno",
    [OOK_PROTOCOL_MANCHESTER] = "Manchester",
};

static pthread_mutex_t activeMutex = PTHREAD_MUTEX_INITIALIZER;
static struct ookPreset active;
static bool activeSet;

const char *ookPresets_protocolName(const uint8_t protocol)
{
    if (protocol >= OOK_PROTOCOL_COUNT)
        return "Invalid";

    return protocolNames[protocol];
}

bool ookPresets_frequencyValid(const freq_t frequency)
{
    return (frequency == 0) || scope_inBand(frequency, platform_getHwInfo());
}

bool ookPresets_valid(const struct ookPreset *preset)
{
    const struct ook_remote_profile *r = &preset->remote;

    // OpMode_OOK allocates OOK_MAX_PULSES_PER_FRAME pulses per repeat
    return (r->name[0] != '\0') && (r->repeats <= OOK_MAX_REPEATS)
        && ookPresets_frequencyValid(preset->frequency)
        && ook_validate((enum ook_protocol)r->protocol, r->code, r->argument,
                        r->extra, r->pulse_us, r->repeats);
}

static bool sameText(const char *a, const char *b)
{
    while ((*a != '\0')
           && (tolower((unsigned char)*a) == tolower((unsigned char)*b))) {
        a++;
        b++;
    }

    return (*a == '\0') && (*b == '\0');
}

/*
 * Decimal, or hex after 0x; empty is 0.
 */
static int parseNumber(const char *text, const uint32_t max, uint32_t *value)
{
    int base = 10;
    char *end;

    if (text[0] == '\0') {
        *value = 0U;
        return 0;
    }
    if ((text[0] == '0') && ((text[1] == 'x') || (text[1] == 'X'))) {
        base = 16;
        text += 2;
    }
    if (!isxdigit((unsigned char)text[0]))
        return -EINVAL;

    const unsigned long long n = strtoull(text, &end, base);
    if ((*end != '\0') || (n > max))
        return -EINVAL;

    *value = (uint32_t)n;
    return 0;
}

static int parseProtocol(const char *text, uint8_t *protocol)
{
    for (size_t i = 0; i < ARRAY_SIZE(protocolNames); i++) {
        if (sameText(text, protocolNames[i])) {
            *protocol = (uint8_t)i;
            return 0;
        }
    }

    uint32_t n;
    if ((text[0] == '\0')
        || (parseNumber(text, OOK_PROTOCOL_COUNT - 1, &n) < 0))
        return -EINVAL;

    *protocol = (uint8_t)n;
    return 0;
}

/*
 * Trits typed as 0, 1 and F (or 2), into the code and the trit count.
 */
static int parseTrits(const char *text, struct ook_remote_profile *preset)
{
    char trits[OOK_PT2262_MAX_TRITS + 1];
    const size_t len = strlen(text);

    if (len >= sizeof(trits))
        return -EINVAL;
    for (size_t i = 0; i <= len; i++)
        trits[i] = ((text[i] == 'F') || (text[i] == 'f')) ? '2' : text[i];

    preset->argument = ook_parseTrits(trits, &preset->code);
    return (preset->argument != 0U) ? 0 : -EINVAL;
}

static int parseFields(char **field, struct ook_remote_profile *preset)
{
    uint32_t n;

    if ((field[COL_NAME][0] == '\0')
        || (strlen(field[COL_NAME]) >= sizeof(preset->name)))
        return -EINVAL;
    strcpy(preset->name, field[COL_NAME]);

    if (parseProtocol(field[COL_PROTOCOL], &preset->protocol) < 0)
        return -EINVAL;

    if (preset->protocol == OOK_PROTOCOL_PT2262) {
        if (parseTrits(field[COL_CODE], preset) < 0)
            return -EINVAL;
    } else {
        if (parseNumber(field[COL_CODE], UINT32_MAX, &preset->code) < 0)
            return -EINVAL;
        if (parseNumber(field[COL_ARGUMENT], UINT8_MAX, &n) < 0)
            return -EINVAL;
        preset->argument = (uint8_t)n;
    }

    if (parseNumber(field[COL_EXTRA], UINT8_MAX, &n) < 0)
        return -EINVAL;
    preset->extra = (uint8_t)n;
    if (parseNumber(field[COL_PULSE], OOK_PULSE_MAX_US, &preset->pulse_us) < 0)
        return -EINVAL;
    if (parseNumber(field[COL_REPEATS], OOK_MAX_REPEATS, &n) < 0)
        return -EINVAL;
    preset->repeats = (uint16_t)n;

    return 0;
}

int ookPresets_parseLine(char *line, struct ookPreset *preset)
{
    char *field[COL_COUNT];

    while (*line == ' ')
        line++;
    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;

    const int count = csv_split(line, field, ARRAY_SIZE(field));
    if (count < 0)
        return -EINVAL;
    if (sameText(field[COL_NAME], "name"))
        return 1;
    if (count < COL_FREQ)
        return -EINVAL;

    memset(preset, 0, sizeof(*preset));
    if (parseFields(field, &preset->remote) < 0)
        return -EINVAL;
    // Files from before the column have no field here
    if ((count > COL_FREQ)
        && (parseNumber(field[COL_FREQ], UINT32_MAX, &preset->frequency) < 0))
        return -EINVAL;
    preset->remote.configured = true;

    return ookPresets_valid(preset) ? 0 : -EINVAL;
}

static int appendNumber(char *line, const size_t size, const unsigned long n)
{
    char text[NUMBER_SIZE];

    snprintf(text, sizeof(text), "%lu", n);
    return csv_append(line, size, text);
}

int ookPresets_formatLine(const struct ookPreset *preset, char *line,
                          const size_t size)
{
    const struct ook_remote_profile *r = &preset->remote;
    const bool pt2262 = (r->protocol == OOK_PROTOCOL_PT2262);
    char text[NUMBER_SIZE];
    int ret = 0;

    line[0] = '\0';
    ret |= csv_append(line, size, r->name);
    ret |= csv_append(line, size, ookPresets_protocolName(r->protocol));
    if (pt2262) {
        ook_tritsToString(text, sizeof(text), r->code, r->argument);
        ret |= csv_append(line, size, text);
    } else {
        ret |= appendNumber(line, size, r->code);
    }
    ret |= appendNumber(line, size, r->argument);
    ret |= appendNumber(line, size, r->extra);
    ret |= appendNumber(line, size, r->pulse_us);
    ret |= appendNumber(line, size, r->repeats);
    if (preset->frequency != 0)
        ret |= appendNumber(line, size, preset->frequency);

    return (ret != 0) ? -ENOSPC : 0;
}

void ookPresets_free(struct ookPresets *list)
{
    free(list->preset);
    list->preset = NULL;
    list->count = 0U;
}

int ookPresets_append(struct ookPresets *list, const struct ookPreset *preset)
{
    if (list->count >= OOK_PRESETS_MAX)
        return -ENOSPC;

    if ((list->count % GROW_STEP) == 0U) {
        const size_t room = list->count + GROW_STEP;
        void *grown = realloc(list->preset, room * sizeof(*list->preset));
        if (grown == NULL)
            return -ENOMEM;
        list->preset = grown;
    }

    list->preset[list->count] = *preset;
    list->count++;
    return 0;
}

void ookPresets_remove(struct ookPresets *list, const size_t index)
{
    memmove(&list->preset[index], &list->preset[index + 1U],
            (list->count - index - 1U) * sizeof(*list->preset));
    list->count--;
}

static void onLine(void *ctx, char *line, uint16_t lineNo)
{
    struct loader *ld = ctx;
    struct ookPreset preset;

    int ret = (line != NULL) ? ookPresets_parseLine(line, &preset) : -E2BIG;
    if (ret == 0) {
        ret = ookPresets_append(ld->list, &preset);
        if ((ret == -ENOMEM) && (ld->ret == 0))
            ld->ret = ret;
    }

    textFile_count(ld->report, ret, OOK_PRESETS_FILE, lineNo);
}

int ookPresets_load(struct ookPresets *list, struct textReport *report)
{
    struct textReport local = { 0 };
    char line[OOK_PRESETS_LINE_SIZE];
    struct loader ld = {
        .list = list,
        .report = (report != NULL) ? report : &local,
        .ret = 0,
    };

    ookPresets_free(list);
    memset(ld.report, 0, sizeof(*ld.report));
    int ret = textFile_read(OOK_PRESETS_FILE, line, sizeof(line), onLine, &ld);
    if (ret == 0)
        ret = ld.ret;
    if (ret < 0)
        ookPresets_free(list);
    list->skipped = ld.report->skipped;
    // Not read, but there: a save must not take its place
    if ((ret < 0) && (ret != -ENOENT))
        list->skipped++;

    return ret;
}

static int writeAll(struct fsFile *file, const struct ookPreset *preset,
                    const size_t count)
{
    char line[OOK_PRESETS_LINE_SIZE];

    int ret = textFile_put(file, HEADER "\n");
    for (size_t i = 0; (i < count) && (ret == 0); i++) {
        ookPresets_formatLine(&preset[i], line, sizeof(line));
        ret = textFile_put(file, line);
        if (ret == 0)
            ret = textFile_put(file, "\n");
    }

    return ret;
}

static int writeFile(const struct ookPreset *preset, const size_t count,
                     uint16_t *skipped)
{
    struct fsFile *file;

    int ret = textFile_create(&file, OOK_PRESETS_DIR, TMP_PATH);
    if (ret < 0)
        return ret;

    ret = writeAll(file, preset, count);
    return textFile_commitKeep(file, TMP_PATH, OOK_PRESETS_FILE, ret, skipped);
}

int ookPresets_save(struct ookPresets *list)
{
    return writeFile(list->preset, list->count, &list->skipped);
}

int ookPresets_migrate(settings_t *settings)
{
    struct ook_remote_profile remote;
    struct ookPreset old[OOK_REMOTE_PROFILE_COUNT] = { 0 };
    struct fsInfo info;
    size_t count = 0;

    if (fs_stat(OOK_PRESETS_FILE, &info) == 0)
        return 1;

    // settings_t is packed: copy the profiles out before reading them
    for (size_t i = 0; i < OOK_REMOTE_PROFILE_COUNT; i++) {
        const size_t offset = offsetof(settings_t, ook_profiles)
                            + (i * sizeof(remote));
        memcpy(&remote, (const uint8_t *)settings + offset, sizeof(remote));
        old[count].remote = remote;
        if (remote.configured && ookPresets_valid(&old[count]))
            count++;
    }

    uint16_t skipped = 0;
    const int ret = writeFile(old, count, &skipped);
    if (ret < 0)
        return ret;

    for (size_t i = 0; i < OOK_REMOTE_PROFILE_COUNT; i++)
        settings->ook_profiles[i].configured = false;

    return 0;
}

void ookPresets_setActive(const struct ookPreset *preset)
{
    pthread_mutex_lock(&activeMutex);
    activeSet = (preset != NULL);
    if (activeSet)
        active = *preset;
    pthread_mutex_unlock(&activeMutex);
}

bool ookPresets_getActive(struct ookPreset *preset)
{
    pthread_mutex_lock(&activeMutex);
    const bool set = activeSet;
    if (set)
        *preset = active;
    pthread_mutex_unlock(&activeMutex);

    return set;
}

int ookPresets_activate(const size_t index)
{
    struct ookPresets list = { 0 };

    const int ret = ookPresets_load(&list, NULL);
    ookPresets_setActive((index < list.count) ? &list.preset[index] : NULL);
    ookPresets_free(&list);

    return ret;
}
