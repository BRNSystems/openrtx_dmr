/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GATEWAY_H
#define GATEWAY_H

#include "hwconfig.h"
#include "protocols/data/sms_history.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Text gateway, docs/specs/gateway.md: a message received in one mode is sent
 * on in another (setting gateway).
 */

#define GATEWAY_CONTACT "Relay" ///< Name of the contacts it sends to.
#define GATEWAY_MEMORY 8        ///< Texts kept for the loop protection.

/**
 * The texts sent on lately.
 */
struct gatewayMemory {
    struct {
        char text[SMS_HISTORY_TEXT_SIZE]; ///< As received; "": unused.
        char from[10];                    ///< Address of the sender.
        uint32_t at;                      ///< When, tick in ms.
    } sent[GATEWAY_MEMORY];
    uint8_t next;                         ///< Written next.
};

/**
 * Whether a text comes from a gateway.
 *
 * @param text: the text.
 * @return true if it begins with '>', an address and a space.
 */
bool gateway_isMarked(const char *text);

/**
 * Whether a text went through this gateway before.
 *
 * @param mem: the texts sent on.
 * @param text: the text received.
 * @param from: address of its sender.
 * @param now: tick, ms.
 * @return true if it must not be sent on.
 */
bool gateway_isRepeat(const struct gatewayMemory *mem, const char *text,
                      const char *from, const uint32_t now);

/**
 * Hand over a message received. Any thread; it only copies.
 *
 * @param entry: the message.
 * @param now: tick, ms.
 */
void gateway_received(const struct sms_history_entry *entry,
                      const uint32_t now);

/**
 * Turn a gateway set to end with the power off. Called once at boot, with the
 * settings loaded, before the threads run.
 */
void gateway_init(void);

/**
 * Whether the gateway tuned the radio to its other channel for a moment, so
 * that state.channel is not the one of the user. The caller holds state_mutex.
 *
 * @return true until it is back.
 */
bool gateway_isAway(void);

#ifdef CONFIG_PARROT
/**
 * Give the channel back at once, if the gateway is away: before anybody else
 * uses, saves or changes state.channel. A transmission of the gateway ends.
 * The UI is told. The caller holds state_mutex.
 */
void gateway_comeBack(void);
#else
static inline void gateway_comeBack(void)
{
}
#endif

/**
 * Do the work, every few ms: host link thread.
 *
 * @param now: tick, ms.
 */
void gateway_run(const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // GATEWAY_H
