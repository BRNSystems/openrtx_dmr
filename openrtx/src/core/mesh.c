/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/mesh.h"
#include "core/crc.h"
#include <errno.h>
#include <string.h>

enum {
    VERSION_SHIFT = 4,
    FIELD_MASK = 0x0F,
    ACK_TEXT_SIZE = 2,
};

static void put24(uint8_t *out, uint32_t value)
{
    out[0] = value >> 16;
    out[1] = value >> 8;
    out[2] = value;
}

static uint32_t get24(const uint8_t *in)
{
    return ((uint32_t)in[0] << 16) | ((uint32_t)in[1] << 8) | in[2];
}

int mesh_encode(const struct mesh_frame *frame, uint8_t *out)
{
    if ((frame->length > MESH_TEXT_MAX) || (frame->ttl > MESH_TTL_MAX)
        || (frame->hops > MESH_TTL_MAX) || (frame->source > MESH_ID_MAX)
        || (frame->destination > MESH_ID_MAX)
        || ((frame->flags & ~(MESH_FLAG_ACK_REQ | MESH_FLAG_ACK)) != 0))
        return -EINVAL;

    out[0] = (MESH_VERSION << VERSION_SHIFT) | frame->flags;
    out[1] = (frame->ttl << 4) | frame->hops;
    put24(out + 2, frame->source);
    put24(out + 5, frame->destination);
    out[8] = frame->sequence >> 8;
    out[9] = frame->sequence;
    out[10] = frame->length;
    memcpy(out + MESH_HEADER_SIZE, frame->text, frame->length);

    const size_t body = MESH_HEADER_SIZE + frame->length;
    const uint16_t crc = crc_ccitt(out, body);
    out[body] = crc >> 8;
    out[body + 1] = crc;
    return body + 2;
}

int mesh_decode(const uint8_t *data, size_t length, struct mesh_frame *frame)
{
    if ((length < MESH_HEADER_SIZE + 2U) || (length > MESH_FRAME_MAX))
        return -EINVAL;
    if ((data[0] >> VERSION_SHIFT) != MESH_VERSION)
        return -EINVAL;

    const size_t text = data[10];
    if ((text > MESH_TEXT_MAX) || (length != MESH_HEADER_SIZE + text + 2U))
        return -EINVAL;

    const size_t body = MESH_HEADER_SIZE + text;
    const uint16_t crc = ((uint16_t)data[body] << 8) | data[body + 1];
    if (crc != crc_ccitt(data, body))
        return -EINVAL;

    frame->flags = data[0] & FIELD_MASK;
    frame->ttl = data[1] >> 4;
    frame->hops = data[1] & FIELD_MASK;
    frame->source = get24(data + 2);
    frame->destination = get24(data + 5);
    frame->sequence = ((uint16_t)data[8] << 8) | data[9];
    frame->length = text;
    memcpy(frame->text, data + MESH_HEADER_SIZE, text);

    if ((frame->ttl > MESH_TTL_MAX) || (frame->hops > MESH_TTL_MAX))
        return -EINVAL;
    return 0;
}

static const char B64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int mesh_wrap(const uint8_t *data, size_t length, char *out)
{
    if (length > MESH_WRAP_FRAME_MAX)
        return -EINVAL;

    size_t n = 0;
    memcpy(out, MESH_WRAP_PREFIX, 2);
    n = 2;

    for (size_t i = 0; i < length; i += 3) {
        const size_t left = length - i;
        uint32_t v = (uint32_t)data[i] << 16;
        if (left > 1)
            v |= (uint32_t)data[i + 1] << 8;
        if (left > 2)
            v |= data[i + 2];

        out[n++] = B64[(v >> 18) & 0x3F];
        out[n++] = B64[(v >> 12) & 0x3F];
        if (left > 1)
            out[n++] = B64[(v >> 6) & 0x3F];
        if (left > 2)
            out[n++] = B64[v & 0x3F];
    }

    out[n] = '\0';
    return n;
}

int mesh_unwrap(const char *text, uint8_t *out)
{
    if (strncmp(text, MESH_WRAP_PREFIX, 2) != 0)
        return -EINVAL;

    uint32_t v = 0;
    size_t bits = 0;
    size_t n = 0;

    for (const char *c = text + 2; *c != '\0'; c++) {
        const char *p = memchr(B64, *c, sizeof(B64) - 1U);
        if (p == NULL)
            return -EINVAL;

        v = (v << 6) | (uint32_t)(p - B64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n >= MESH_WRAP_FRAME_MAX)
                return -EINVAL;
            out[n++] = v >> bits;
            v &= (1U << bits) - 1U;
        }
    }

    // Leftover bits of a valid text are zero and under one symbol
    return ((bits < 6) && (v == 0U)) ? (int)n : -EINVAL;
}

static bool seen_find(const struct mesh *mesh, uint32_t source,
                      uint16_t sequence)
{
    for (size_t i = 0; i < MESH_SEEN_SIZE; i++) {
        const struct mesh_seen *entry = &mesh->seen[i];
        if (entry->valid && (entry->source == source)
            && (entry->sequence == sequence))
            return true;
    }
    return false;
}

static void seen_add(struct mesh *mesh, uint32_t source, uint16_t sequence)
{
    mesh->seen[mesh->seen_next] = (struct mesh_seen){
        .source = source,
        .sequence = sequence,
        .valid = true,
    };
    mesh->seen_next = (mesh->seen_next + 1U) % MESH_SEEN_SIZE;
}

static uint32_t backoff(struct mesh *mesh)
{
    return MESH_BACKOFF_MIN_MS
         + (mesh->ops->random(mesh->context) % MESH_BACKOFF_WINDOW_MS);
}

/* Queue an encoded frame; false when the queue is full. */
static bool queue(struct mesh *mesh, const struct mesh_frame *frame,
                  uint32_t due)
{
    for (size_t i = 0; i < MESH_PENDING_SIZE; i++) {
        struct mesh_pending *slot = &mesh->pending[i];
        if (slot->length != 0U)
            continue;

        slot->length = mesh_encode(frame, slot->data);
        slot->due = due;
        slot->tries = 0;
        return true;
    }
    return false;
}

/* Drop a queued relay of the message: another station sent it already. */
static void cancel(struct mesh *mesh, uint32_t source, uint16_t sequence)
{
    for (size_t i = 0; i < MESH_PENDING_SIZE; i++) {
        struct mesh_pending *slot = &mesh->pending[i];
        struct mesh_frame frame;

        if ((slot->length != 0U)
            && (mesh_decode(slot->data, slot->length, &frame) == 0)
            && (frame.source == source) && (frame.sequence == sequence))
            slot->length = 0;
    }
}

void mesh_init(struct mesh *mesh, const struct mesh_ops *ops, void *context,
               const struct mesh_config *config)
{
    memset(mesh, 0, sizeof(*mesh));
    mesh->ops = ops;
    mesh->context = context;
    mesh_configure(mesh, config);
}

void mesh_configure(struct mesh *mesh, const struct mesh_config *config)
{
    mesh->config = *config;
    if ((mesh->config.ttl < 1U) || (mesh->config.ttl > MESH_TTL_MAX))
        mesh->config.ttl = MESH_TTL_DEFAULT;

    if (!mesh->config.relay && !mesh->config.ack) {
        for (size_t i = 0; i < MESH_PENDING_SIZE; i++)
            mesh->pending[i].length = 0;
    }
}

int mesh_send(struct mesh *mesh, uint32_t destination, const char *text,
              size_t length, bool want_ack)
{
    struct mesh_frame frame = {
        .source = mesh->config.own_id,
        .destination = destination,
        .sequence = mesh->sequence,
        .flags = want_ack ? MESH_FLAG_ACK_REQ : 0,
        .ttl = mesh->config.ttl,
        .length = length,
    };
    uint8_t data[MESH_FRAME_MAX];

    if (length > MESH_TEXT_MAX)
        return -EINVAL;
    memcpy(frame.text, text, length);

    const int size = mesh_encode(&frame, data);
    if (size < 0)
        return size;
    if (!mesh->ops->tx_allowed(mesh->context))
        return -EBUSY;

    const int ret = mesh->ops->send(mesh->context, data, size);
    if (ret < 0)
        return ret;

    seen_add(mesh, frame.source, frame.sequence);
    mesh->sequence++;
    return 0;
}

static void queue_ack(struct mesh *mesh, const struct mesh_frame *rx,
                      uint32_t now_ms)
{
    struct mesh_frame ack = {
        .source = mesh->config.own_id,
        .destination = rx->source,
        .sequence = mesh->sequence,
        .flags = MESH_FLAG_ACK,
        .ttl = mesh->config.ttl,
        .length = ACK_TEXT_SIZE,
    };

    ack.text[0] = rx->sequence >> 8;
    ack.text[1] = rx->sequence;
    if (queue(mesh, &ack, now_ms + backoff(mesh))) {
        seen_add(mesh, ack.source, ack.sequence);
        mesh->sequence++;
    }
}

int mesh_receive(struct mesh *mesh, const uint8_t *data, size_t length,
                 uint32_t now_ms)
{
    struct mesh_frame frame;

    if (mesh_decode(data, length, &frame) != 0)
        return -EINVAL;
    if (frame.source == mesh->config.own_id)
        return -EEXIST;
    if (seen_find(mesh, frame.source, frame.sequence)) {
        cancel(mesh, frame.source, frame.sequence);
        return -EEXIST;
    }

    seen_add(mesh, frame.source, frame.sequence);

    const bool mine = frame.destination == mesh->config.own_id;
    const bool broadcast = frame.destination == MESH_BROADCAST;

    if (mine || broadcast) {
        mesh->ops->deliver(mesh->context, &frame);
        if (mine && mesh->config.ack && (frame.flags & MESH_FLAG_ACK_REQ)
            && !(frame.flags & MESH_FLAG_ACK))
            queue_ack(mesh, &frame, now_ms);
    }

    if (mine || !mesh->config.relay || (frame.ttl == 0U))
        return 0;

    frame.ttl--;
    frame.hops++;
    queue(mesh, &frame, now_ms + backoff(mesh));
    return 0;
}

int mesh_poll(struct mesh *mesh, uint32_t now_ms)
{
    for (size_t i = 0; i < MESH_PENDING_SIZE; i++) {
        struct mesh_pending *slot = &mesh->pending[i];

        if ((slot->length == 0U) || ((int32_t)(now_ms - slot->due) < 0))
            continue;

        if (mesh->ops->tx_allowed(mesh->context)
            && (mesh->ops->send(mesh->context, slot->data, slot->length)
                == 0)) {
            slot->length = 0;
            return 1;
        }

        if (++slot->tries >= MESH_RELAY_TRIES)
            slot->length = 0;
        else
            slot->due = now_ms + backoff(mesh);
        return 0;
    }
    return 0;
}
