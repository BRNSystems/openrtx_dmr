/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef EVENT_H
#define EVENT_H

#include <stdint.h>

/**
 * This enum describes the event message type:
 * - EVENT_KBD is used to send a keypress
 * - EVENT_STATUS is used to send a status change notification
 * - EVENT_HOST tells the UI the host link changed the radio state: the UI
 *   pushes the new configuration to the rtx thread
 */
enum eventType_t
{
    EVENT_KBD    = 0,
    EVENT_STATUS = 1,
    EVENT_HOST   = 2,
};

/**
 * Payload of EVENT_HOST: the feature the host link asks something of in
 * bits 0-7, that feature's request in bits 8-29. HOST_EVENT_SYNC, payload
 * 0, only asks for an rtx sync.
 */
enum hostEventGroup
{
    HOST_EVENT_SYNC = 0, ///< The radio state changed.
    HOST_EVENT_SCAN = 1, ///< enum scanRequest, core/scan.h.
    HOST_EVENT_SETTINGS = 2, ///< Settings read again: apply them.
    HOST_EVENT_SAVE = 4,     ///< Save the settings and the VFO now.
    HOST_EVENT_CHANNEL = 5,  ///< Tune the memory channel of this index.
    HOST_EVENT_CODEPLUG = 3, ///< Codeplug imported: reload the channel.
};

#define HOST_EVENT_GROUP(payload)   ((payload) & 0xFF)
#define HOST_EVENT_REQUEST(payload) ((payload) >> 8)
#define HOST_EVENT(group, request)  ((group) | ((request) << 8))

/**
 * The event message is constrained to 32 bits size
 * This is necessary to send event messages in uC OS/III Queues
 * That accept a void * type message, which is 32-bits wide on
 * ARM cortex-M MCUs
 * uC OS/III Queues are meant to send pointer to allocated data
 * But if we keep the size under 32 bits, we can sent the
 * entire message, casting it to a void * pointer.
 */
typedef union
{
    struct
    {
        uint32_t type    : 2,
                 payload : 30;
    };

    uint32_t value;
}event_t;

#endif /* EVENT_H */
