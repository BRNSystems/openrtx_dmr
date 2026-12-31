/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CALLSIGN_ID_H
#define CALLSIGN_ID_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The DMR ID of a callsign, for modes that address stations by number
 * (docs/specs/mesh-messaging.md, Callsigns).
 *
 * Asked in this order: the messenger's contacts for mesh and DMR, the private
 * DMR contacts of the codeplug, the user database. A contact counts when its
 * name is the callsign, alone or before a space. The first source that knows
 * the callsign answers.
 *
 * Reads files and the codeplug: never from the rtx thread, and it may take
 * seconds. The caller holds the state mutex, as for every codeplug access.
 *
 * @param callsign: the callsign, upper or lower case.
 * @param id: set to the ID on success.
 * @return 0, -ENOENT when nobody knows it, -EEXIST when the source has
 * several IDs for it, -EINVAL for an empty callsign, -ENOMEM.
 */
int callsignId_find(const char *callsign, uint32_t *id);

#ifdef __cplusplus
}
#endif

#endif // CALLSIGN_ID_H
