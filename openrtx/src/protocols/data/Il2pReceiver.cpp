/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/Il2pReceiver.hpp"

Il2pReceiver::Il2pReceiver()
    : slicer(syncword(), MAX_WRONG), bits(0), wanted(0), frameLength(0)
{
}

Il2pReceiver::~Il2pReceiver()
{
}

std::array<int8_t, Il2pReceiver::SYNC_BITS> Il2pReceiver::syncword()
{
    std::array<int8_t, SYNC_BITS> symbols;

    for (size_t i = 0; i < SYNC_BITS; i++)
        symbols[i] = ((IL2P_SYNC >> (SYNC_BITS - 1 - i)) & 1) ? 1 : -1;

    return symbols;
}

bool Il2pReceiver::takeBit(const bool bit)
{
    uint8_t &byte = packet[bits / 8];
    byte = static_cast<uint8_t>((byte << 1) | (bit ? 1 : 0));
    bits++;
    if (bits < wanted)
        return false;

    if (bits == (IL2P_HEADER_BYTES * 8)) {
        const int length = il2p_packetLength(packet.data());
        if (length > 0) {
            wanted = static_cast<size_t>(length) * 8;
            return false;
        }
    }

    slicer.release();
    const int length = il2p_decode(packet.data(), bits / 8, frame.data(),
                                   frame.size());
    if (length <= 0)
        return false;

    frameLength = static_cast<size_t>(length);
    return true;
}

bool Il2pReceiver::update(const int16_t *samples, const size_t count)
{
    using Event = decltype(slicer)::Event;
    bool ready = false;

    for (size_t i = 0; i < count; i++) {
        const Event event = slicer.update(samples[i]);
        if (event == Event::NONE)
            continue;

        if (event == Event::SYNC) {
            bits = 0;
            wanted = IL2P_HEADER_BYTES * 8;
        } else if (takeBit(event == Event::ONE)) {
            ready = true;
        }
    }

    return ready;
}
