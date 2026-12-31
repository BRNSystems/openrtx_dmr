/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_CHANNEL_TOOLS

#include <stdio.h>
#include <string.h>
#include "core/channel_digits.h"
#include "core/input.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"

/**
 * The number typed on the memory screen, and the channel it names.
 */
static struct {
    struct channelDigits digits;
    char name[CPS_STR_SIZE + 1]; ///< Of the channel, empty if there is none.
} typed;

/*
 * Position of the channel typed in the codeplug, negative if there is none.
 */
static int position(void)
{
    const uint16_t number = typed.digits.number;
    bankHdr_t zone;

    if (number == 0)
        return -1;
    if (!state.bank_enabled)
        return number - 1;
    if ((cps_readBankHeader(&zone, state.bank) < 0) || (number > zone.ch_count))
        return -1;

    return cps_readBankData(state.bank, number - 1U);
}

uint8_t _ui_channelDigitsCount(void)
{
    return typed.digits.count;
}

static void lookUp(void)
{
    const int pos = position();
    channel_t channel;

    typed.name[0] = '\0';
    if ((pos >= 0) && (cps_readChannel(&channel, (uint16_t)pos) == 0))
        snprintf(typed.name, sizeof(typed.name), "%.*s", CPS_STR_SIZE,
                 channel.name);
}

static void cancel(void)
{
    typed.digits.count = 0;
    typed.digits.number = 0;
}

/*
 * Done typing: the index to go to, -1 for a channel that is not there.
 */
static int32_t take(void)
{
    const int32_t index = (typed.name[0] != '\0') ? (typed.digits.number - 1) :
                                                    -1;
    cancel();
    return index;
}

bool _ui_channelDigitsKey(const kbd_msg_t msg, int32_t *index)
{
    const bool active = typed.digits.count > 0;

    *index = -1;
    if ((msg.keys == 0) || msg.long_press
        || (state.settings.channelDigits >= CHANNEL_DIGITS_OFF))
        return false;

    if (input_isCharPressed(msg) && (input_getPressedChar(msg) <= 9)) {
        channelDigits_type(&typed.digits, input_getPressedChar(msg), getTick());
        lookUp();
        return true;
    }

    if (!active)
        return false;

    if (msg.keys & KEY_HASH) {
        channelDigits_delete(&typed.digits, getTick());
        lookUp();
        return true;
    }

    if (msg.keys & KEY_ENTER) {
        *index = take();
        return true;
    }

    // Any other key does what it always does
    cancel();
    return (msg.keys & KEY_ESC) != 0;
}

bool _ui_channelDigitsTick(const bool cancelled, int32_t *index)
{
    *index = -1;
    if (typed.digits.count == 0)
        return false;

    if (cancelled || (state.ui_screen != MAIN_MEM)) {
        cancel();
        return true;
    }
    if (!channelDigits_due(&typed.digits, state.settings.channelDigits,
                           getTick()))
        return false;

    *index = take();
    return true;
}

bool _ui_channelDigitsText(char *buf, const size_t size)
{
    if (typed.digits.count == 0)
        return false;

    snprintf(buf, size, "%0*u_ %s", typed.digits.count, typed.digits.number,
             (typed.name[0] != '\0') ? typed.name : "?");
    return true;
}

#endif // CONFIG_CHANNEL_TOOLS
