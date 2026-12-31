/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tune_target.h"
#include "core/channel_text.h"
#include "interfaces/cps_io.h"
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MHZ_DIGITS 4U ///< Before the point, at most.
#define HZ_DIGITS 6U  ///< After it.
#define NUMBER_MARK '#'
#define DECIMAL 10

/*
 * The channel number after the mark, or 0 if there is none.
 */
static uint32_t parseNumber(const char *text)
{
    char *end;

    if (!isdigit((unsigned char)text[0]))
        return 0;

    const unsigned long number = strtoul(text, &end, DECIMAL);
    if ((*end != '\0') || (number > UINT16_MAX))
        return 0;

    return (uint32_t)number;
}

/*
 * A frequency in MHz, which has a point: "2 m" is a name. Returns what
 * follows it, or NULL if the text does not start with one.
 */
static const char *parseFrequency(const char *text, uint32_t *hz)
{
    uint32_t value = 0;
    size_t digits = 0;

    for (; isdigit((unsigned char)*text); text++, digits++) {
        if (digits >= MHZ_DIGITS)
            return NULL;
        value = (value * DECIMAL) + (uint32_t)(*text - '0');
    }
    if ((digits == 0) || (*text != '.'))
        return NULL;

    text++;
    for (digits = 0; isdigit((unsigned char)*text); text++, digits++) {
        if (digits >= HZ_DIGITS)
            return NULL;
        value = (value * DECIMAL) + (uint32_t)(*text - '0');
    }
    if ((digits == 0) || ((*text != '\0') && (*text != ' ')))
        return NULL;

    for (; digits < HZ_DIGITS; digits++)
        value *= DECIMAL;

    while (*text == ' ')
        text++;
    *hz = value;
    return text;
}

/*
 * A channel on a frequency. False if the text is something else.
 */
static bool makeSimplex(const char *text, const uint32_t power,
                        channel_t *channel)
{
    uint32_t hz;
    const char *mode = parseFrequency(text, &hz);

    if ((mode == NULL) || (hz == 0))
        return false;

    *channel = cps_getDefaultChannel();
    if ((mode[0] != '\0')
        && (chtext_parse(channel, chtext_find("mode", 4), mode, strlen(mode))
            < 0))
        return false;

    channel->rx_frequency = hz;
    channel->tx_frequency = hz;
    channel->power = power;
    return true;
}

static int findName(const char *name, channel_t *channel, int32_t *position)
{
    struct cpsSlots slots;

    if (cps_slots(&slots) < 0)
        return -ENOENT;

    for (uint16_t i = 0; i < slots.channels; i++) {
        // An empty slot is an error, or has no name
        if ((cps_readChannel(channel, i) == 0)
            && (strncasecmp(channel->name, name, CPS_STR_SIZE) == 0)) {
            *position = i;
            return 0;
        }
    }

    return -ENOENT;
}

int tuneTarget_check(const char *text)
{
    if ((text[0] == '\0') || (strlen(text) >= TUNE_TARGET_SIZE))
        return -EINVAL;
    if ((text[0] == NUMBER_MARK) && (parseNumber(text + 1) == 0))
        return -EINVAL;

    return 0;
}

int tuneTarget_find(const char *text, const uint32_t power, channel_t *channel,
                    int32_t *position)
{
    int ret = tuneTarget_check(text);

    if (ret < 0)
        return ret;

    *position = -1;
    if (makeSimplex(text, power, channel))
        return 0;

    if (text[0] == NUMBER_MARK) {
        *position = (int32_t)parseNumber(text + 1) - 1;
        if ((cps_readChannel(channel, (uint16_t)*position) != 0)
            || (channel->name[0] == '\0'))
            ret = -ENOENT;
    } else {
        ret = findName(text, channel, position);
    }

    if (ret == 0)
        cps_checkTones(channel);
    return ret;
}
