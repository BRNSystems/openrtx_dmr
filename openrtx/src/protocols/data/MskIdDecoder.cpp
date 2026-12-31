/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/MskIdDecoder.hpp"

#include <cstdio>

#include "protocols/data/fleetsync.h"
#include "protocols/data/mdc1200.h"

MskIdDecoder::MskIdDecoder(const bool mdc1200, const bool fleetsync)
    : mdcSync(MDC1200_SYNC, MDC1200_SYNC_BITS, MDC1200_BITS)
    , fleetSync(FLEETSYNC_SYNC_LINE, FLEETSYNC_SYNC_BITS, FLEETSYNC_BITS)
    , lastId{}
    , emergency(false)
    , mdcOn(mdc1200)
    , fleetOn(fleetsync)
{
}

MskIdDecoder::~MskIdDecoder()
{
}

bool MskIdDecoder::takeMdc1200()
{
    struct mdc1200Packet packet;

    if (mdc1200_decode(mdcSync.data().data(), &packet) == false)
        return false;

    // In the others the ID may be that of the radio called
    if ((packet.op != MDC1200_OP_PTT_ID) && (packet.op != MDC1200_OP_EMERGENCY))
        return false;

    emergency = (packet.op == MDC1200_OP_EMERGENCY);
    sniprintf(lastId.data(), lastId.size(), "%04X%s", (unsigned)packet.unit,
              emergency ? " EMERG" : "");
    return true;
}

bool MskIdDecoder::takeFleetsync()
{
    struct fleetsyncPacket packet;
    uint8_t bits[FLEETSYNC_BYTES];

    fleetsync_fromLine(fleetSync.data().data(), bits);
    if ((fleetsync_decode(bits, &packet) == false) || (packet.unit == 0))
        return false;

    emergency = false;
    sniprintf(lastId.data(), lastId.size(), "%u-%u", (unsigned)packet.fleet,
              (unsigned)packet.unit);
    return true;
}

bool MskIdDecoder::update(const int16_t *samples, const size_t count)
{
    bool found = false;

    for (size_t i = 0; i < count; i++) {
        demodulator.update(samples[i]);
        if (mdcOn && mdcSync.update(demodulator))
            found |= takeMdc1200();
        if (fleetOn && fleetSync.update(demodulator))
            found |= takeFleetsync();
    }

    return found;
}
