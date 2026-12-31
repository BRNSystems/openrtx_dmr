/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/callsign_id.h"
#include "core/mesh.h"
#include "core/msg_contacts.h"
#include "core/userdb.h"
#include "interfaces/cps_io.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/*
 * Whether a contact's name is the callsign, alone or before a space.
 */
static bool isNamed(const char *name, const char *callsign)
{
    const size_t len = strlen(callsign);

    return (strncasecmp(name, callsign, len) == 0)
        && ((name[len] == '\0') || (name[len] == ' '));
}

/*
 * One more ID for the callsign.
 *
 * @param id: the ID found so far, 0 for none.
 * @return false when there are two.
 */
static bool take(uint32_t *id, const uint32_t found)
{
    if ((found == 0) || (found >= MESH_BROADCAST))
        return true;
    if ((*id != 0) && (*id != found))
        return false;

    *id = found;
    return true;
}

static int inMessenger(const char *callsign, uint32_t *id)
{
    struct msgContacts list;
    int ret = 0;

    // A list that could not be read has its memory all the same
    if (msgContacts_load(&list, NULL) != 0)
        list.count = 0;
    for (size_t i = 0; (ret == 0) && (i < list.count); i++) {
        const struct msgContact *c = &list.contact[i];
        const bool hasId = (c->transport == SMS_TRANSPORT_MESH)
                        || (sms_history_dmrFormat(c->transport) >= 0);

        if (hasId && isNamed(c->name, callsign)
            && !take(id, strtoul(c->address, NULL, 10)))
            ret = -EEXIST;
    }
    msgContacts_free(&list);

    return ret;
}

static int inCodeplug(const char *callsign, uint32_t *id)
{
    contact_t contact;

    for (uint16_t i = 0; cps_readContact(&contact, i) == 0; i++) {
        if (rtx_isDmrMode(contact.mode)
            && (contact.info.dmr.contactType == PRIVATE)
            && isNamed(contact.name, callsign)
            && !take(id, contact.info.dmr.id))
            return -EEXIST;
    }

    return 0;
}

int callsignId_find(const char *callsign, uint32_t *id)
{
    *id = 0;
    if (callsign[0] == '\0')
        return -EINVAL;

    int ret = inMessenger(callsign, id);
    if ((ret == 0) && (*id == 0))
        ret = inCodeplug(callsign, id);
#ifdef CONFIG_USER_DB
    if ((ret == 0) && (*id == 0))
        ret = userdb_findCallsign(callsign, id);
#endif
    if (ret != 0)
        return (ret == -EEXIST) || (ret == -ENOMEM) ? ret : -ENOENT;

    return (*id != 0) ? 0 : -ENOENT;
}
