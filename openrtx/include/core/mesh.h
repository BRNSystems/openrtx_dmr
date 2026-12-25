/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MESH_H
#define MESH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Flood-routing text messages over any data mode, docs/specs/mesh-messaging.md
 */

#define MESH_VERSION 1U
#define MESH_TEXT_MAX 48U
#define MESH_HEADER_SIZE 11U
#define MESH_FRAME_MAX (MESH_HEADER_SIZE + MESH_TEXT_MAX + 2U)
#define MESH_BROADCAST 0xFFFFFFU
#define MESH_ID_MAX 0xFFFFFFU
#define MESH_TTL_MAX 7U
#define MESH_TTL_DEFAULT 3U
#define MESH_SEEN_SIZE 16U
#define MESH_PENDING_SIZE 4U
#define MESH_BACKOFF_MIN_MS 500U
#define MESH_BACKOFF_WINDOW_MS 2000U
#define MESH_RELAY_TRIES 3U

/*
 * Wrapping of a frame as printable text, for a mode that carries text only
 * (the M17 text message holds 64 characters): "~M" and the frame in base64
 * without padding. A wrapped frame is at most MESH_WRAP_FRAME_MAX bytes, so
 * a text of at most MESH_WRAP_TEXT_MAX bytes.
 */
#define MESH_WRAP_PREFIX "~M"
#define MESH_WRAP_FRAME_MAX 45U
#define MESH_WRAP_TEXT_MAX (MESH_WRAP_FRAME_MAX - MESH_HEADER_SIZE - 2U)
#define MESH_WRAP_SIZE 64U ///< Characters of a wrapped frame, with the NUL.

enum mesh_flags {
    MESH_FLAG_ACK_REQ = 1U << 0, ///< The destination should acknowledge.
    MESH_FLAG_ACK = 1U << 1,     ///< This frame is an acknowledgement.
};

struct mesh_frame {
    uint32_t source;
    uint32_t destination; ///< MESH_BROADCAST for everybody.
    uint16_t sequence;
    uint8_t flags;        ///< enum mesh_flags.
    uint8_t ttl;          ///< Hops it may still make.
    uint8_t hops;         ///< Hops it made.
    uint8_t length;       ///< Text length.
    uint8_t text[MESH_TEXT_MAX];
};

/**
 * Services a data mode provides to the layer.
 */
struct mesh_ops {
    /** Transmit a frame: 0, or a negative errno value. */
    int (*send)(void *context, const uint8_t *data, size_t length);
    /** A random number, for the relay backoff. */
    uint32_t (*random)(void *context);
    /** False while transmitting is not allowed: txDisable, busy channel. */
    bool (*tx_allowed)(void *context);
    /** A message or an acknowledgement for this station arrived. */
    void (*deliver)(void *context, const struct mesh_frame *frame);
};

struct mesh_config {
    uint32_t own_id; ///< 24-bit id of this station.
    bool relay;      ///< Rebroadcast frames of others (transmits).
    bool ack;        ///< Answer acknowledgement requests (transmits).
    uint8_t ttl;     ///< Hop limit of own messages, 1 to MESH_TTL_MAX.
};

struct mesh_seen {
    uint32_t source;
    uint16_t sequence;
    bool valid;
};

struct mesh_pending {
    uint32_t due;   ///< ms, wrap safe.
    uint8_t length; ///< 0: free slot.
    uint8_t tries;
    uint8_t data[MESH_FRAME_MAX];
};

struct mesh {
    const struct mesh_ops *ops;
    void *context;
    struct mesh_config config;
    uint16_t sequence;
    uint8_t seen_next;
    struct mesh_seen seen[MESH_SEEN_SIZE];
    struct mesh_pending pending[MESH_PENDING_SIZE];
};

/**
 * Encode a frame.
 *
 * @param frame: frame to encode.
 * @param out: destination, MESH_FRAME_MAX bytes.
 * @return bytes written, or -EINVAL for a field out of range.
 */
int mesh_encode(const struct mesh_frame *frame, uint8_t *out);

/**
 * Decode and verify a frame.
 *
 * @param data: received bytes.
 * @param length: number of bytes.
 * @param frame: filled on success.
 * @return 0, or -EINVAL for a bad version, length, field or CRC.
 */
int mesh_decode(const uint8_t *data, size_t length, struct mesh_frame *frame);

/**
 * Wrap an encoded frame as printable text.
 *
 * @param data: encoded frame.
 * @param length: its size, at most MESH_WRAP_FRAME_MAX.
 * @param out: destination, MESH_WRAP_SIZE bytes, NUL terminated.
 * @return characters written, or -EINVAL for a frame too long.
 */
int mesh_wrap(const uint8_t *data, size_t length, char *out);

/**
 * Unwrap a text made by mesh_wrap().
 *
 * @param text: NUL terminated text.
 * @param out: destination, MESH_WRAP_FRAME_MAX bytes.
 * @return bytes written, or -EINVAL when the text is no wrapped frame.
 */
int mesh_unwrap(const char *text, uint8_t *out);

/** Initialize a mesh instance, the configuration is copied. */
void mesh_init(struct mesh *mesh, const struct mesh_ops *ops, void *context,
               const struct mesh_config *config);

/**
 * Change the configuration, e.g. after a settings change. Switching relay
 * and ACK both off drops the frames queued.
 */
void mesh_configure(struct mesh *mesh, const struct mesh_config *config);

/**
 * Send an own message at once.
 *
 * @param mesh: instance.
 * @param destination: station id, or MESH_BROADCAST.
 * @param text: message text.
 * @param length: text length, at most MESH_TEXT_MAX.
 * @param want_ack: ask the destination to acknowledge.
 * @return 0, -EINVAL, -EBUSY while ops->tx_allowed refuses, or the error of
 * ops->send.
 */
int mesh_send(struct mesh *mesh, uint32_t destination, const char *text,
              size_t length, bool want_ack);

/**
 * Handle a frame received from the mode: dedupe, deliver, queue a relay
 * or an acknowledgement.
 *
 * @param mesh: instance.
 * @param data: received bytes.
 * @param length: number of bytes.
 * @param now_ms: time, ms, any origin, may wrap.
 * @return 0 when handled, -EINVAL for a bad frame, -EEXIST for a duplicate
 * or our own echo.
 */
int mesh_receive(struct mesh *mesh, const uint8_t *data, size_t length,
                 uint32_t now_ms);

/**
 * Send one queued frame whose time has come. Call about every 100 ms.
 *
 * @return the number of frames sent, 0 or 1.
 */
int mesh_poll(struct mesh *mesh, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif // MESH_H
