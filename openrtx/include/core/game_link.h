/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GAME_LINK_H
#define GAME_LINK_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "core/base64.h"
#include "core/game_session.h"
#include "protocols/data/ax25.h"
#include "protocols/data/dmr_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The game between two radios on the current channel, docs/specs/games.md:
 * core/game_session.h between the UI thread, which plays, and the rtx
 * thread, which carries its packets in AX.25 frames in the APRS mode, in
 * text messages in the M17 mode, and in UDP datagrams in the DMR mode.
 *
 * Nothing is sent without gameLink_host() or gameLink_join().
 */

#define GAME_LINK_UDP_PORT 50710 ///< Of the private range, RFC 6335.
/// A packet as text, with the NUL.
#define GAME_LINK_TEXT_SIZE (2 + BASE64_SIZE(GAME_PACKET_MAX))

/**
 * What the screen shows of the link.
 */
struct gameLinkStatus {
    struct gameOffer offer;
    int16_t error;             ///< Why it ended, 0 if the other left.
    char peer[GAME_PEER_SIZE]; ///< The other radio.
    uint8_t state;             ///< enum gameSessionState.
    uint8_t tries;             ///< Times the last packet was sent.
    bool host;
    bool busy;                 ///< The channel has not been quiet lately.
    bool waiting;              ///< A message is not acknowledged yet.
};

/**
 * Whether the channel and the settings allow a game. The caller holds the
 * state mutex.
 *
 * @return 0, -ENOTSUP for a mode that cannot carry one, -EPERM with TX off
 * or no games over radio in the settings, -EADDRNOTAVAIL without a callsign
 * or DMR ID.
 */
int gameLink_check(void);

/**
 * Invite to a game. Transmits.
 *
 * @param offer: the game.
 * @param now: time in ms.
 * @return 0 or -ENOMEM.
 */
int gameLink_host(const struct gameOffer *offer, const uint32_t now);

/**
 * Wait for an invitation, silent.
 *
 * @param now: time in ms.
 * @return 0 or -ENOMEM.
 */
int gameLink_listen(const uint32_t now);

/**
 * Take the invitation. Transmits.
 *
 * @param now: time in ms.
 */
void gameLink_join(const uint32_t now);

/**
 * Leave the game; the other radio is told, if one plays.
 */
void gameLink_leave(void);

/**
 * @param status: receives how the game stands.
 */
void gameLink_status(struct gameLinkStatus *status);

/**
 * Send a message of the game, see gameSession_send().
 */
int gameLink_send(const uint8_t *data, const size_t len, const uint32_t now);

/**
 * Take a message of the other side, see gameSession_take().
 */
bool gameLink_take(uint8_t *data, size_t *len);

/**
 * UI thread, again and again: the next packet, once the channel is quiet.
 *
 * @param now: time in ms.
 */
void gameLink_poll(const uint32_t now);

/**
 * rtx thread, APRS mode: a frame came.
 *
 * @param destination: its destination.
 * @param source: its source.
 * @param information: its information field.
 * @param len: bytes of it.
 */
void gameLink_rxAx25(const struct ax25_address *destination,
                     const struct ax25_address *source,
                     const uint8_t *information, const size_t len);

/**
 * rtx thread, APRS mode: take the frame to send.
 *
 * @param destination: receives its destination.
 * @param information: receives its information field.
 * @param capacity: bytes there.
 * @return bytes of it, 0 for none.
 */
size_t gameLink_takeAx25(struct ax25_address *destination, uint8_t *information,
                         const size_t capacity);

/**
 * rtx thread, M17 mode: a text message came.
 *
 * @param source: callsign of the sender.
 * @param text: the message.
 * @return true if it belongs to the games, not to the messenger.
 */
bool gameLink_rxText(const char *source, const char *text);

/**
 * rtx thread, M17 mode: @return true if a text waits.
 */
bool gameLink_textPending(void);

/**
 * rtx thread, M17 mode: take the text message to send.
 *
 * @param destination: receives the callsign, "" for all.
 * @param text: receives the message, GAME_LINK_TEXT_SIZE bytes.
 * @return true if there was one.
 */
bool gameLink_takeText(char destination[GAME_PEER_SIZE], char *text);

/**
 * rtx thread, DMR mode: a packet came.
 *
 * @param pkt: the packet, of any service.
 * @param ownId: DMR ID of this radio.
 */
void gameLink_rxDmr(const struct dmrDataPacket *pkt, const uint32_t ownId);

/**
 * rtx thread, DMR mode: take the packet to send.
 *
 * @param pkt: receives it.
 * @param ownId: DMR ID of this radio.
 * @param contact: the channel's contact, for invitations.
 * @param isPrivate: that is a radio, else a talkgroup.
 * @return true if there was one.
 */
bool gameLink_takeDmr(struct dmrDataPacket *pkt, const uint32_t ownId,
                      const uint32_t contact, const bool isPrivate);

#ifdef __cplusplus
}
#endif

#endif // GAME_LINK_H
