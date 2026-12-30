/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/mdc_tx.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <memory>
#include <new>

#include "protocols/data/MskModulator.hpp"
#include "protocols/data/mdc1200.h"

#define SAMPLES_MS 8        ///< Audio samples of a ms.
#define PREAMBLE_BYTES 6    ///< Bytes of 0x55 before the sync word, 40 ms.
#define SYNC_BYTES (MDC1200_SYNC_BITS / 8)
#define RELEASE_DELAY_MS 20 ///< The end of the voice and the ID apart.
#define END_MS 60           ///< Silence after it: what the output buffers.

/*
 * The burst being sent.
 */
struct burst {
    std::array<uint8_t, PREAMBLE_BYTES + SYNC_BYTES + MDC1200_BYTES> bits;
    MskModulator modulator;
    size_t before; ///< Samples of silence left before it.
    size_t after;  ///< ... and after it.

    burst()
        : modulator(bits.data(), bits.size() * 8)
        , before(0)
        , after(END_MS * SAMPLES_MS)
    {
    }
};

static std::unique_ptr<struct burst> tx;

bool mdcTx_sendsAt(const uint8_t when, const bool release)
{
    if (when == MDC_TX_AT_BOTH)
        return true;

    return when == (release ? MDC_TX_AT_RELEASE : MDC_TX_AT_PRESS);
}

int mdcTx_start(const char *id, const bool release, const uint8_t delay)
{
    struct mdc1200Packet packet = { 0, MDC1200_OP_PTT_ID, 0x80 };

    for (size_t i = 0; i < MDC_ID_DIGITS; i++) {
        if ((id[i] < '0') || (id[i] > '9'))
            return -EINVAL;
        packet.unit = (packet.unit << 4) | (id[i] - '0');
    }
    if (packet.unit == 0)
        return -EINVAL;
    if (release)
        packet.arg = 0x00;

    tx.reset(new (std::nothrow) struct burst);
    if (tx == nullptr)
        return -ENOMEM;

    memset(tx->bits.data(), 0x55, PREAMBLE_BYTES);
    for (size_t i = 0; i < SYNC_BYTES; i++)
        tx->bits[PREAMBLE_BYTES + i] = MDC1200_SYNC
                                    >> (8 * (SYNC_BYTES - 1 - i));
    mdc1200_encode(&packet, tx->bits.data() + PREAMBLE_BYTES + SYNC_BYTES);

    const size_t ms = release ? RELEASE_DELAY_MS : (100U << (delay & 3));
    tx->before = ms * SAMPLES_MS;
    return 0;
}

bool mdcTx_samples(int16_t *samples, size_t count)
{
    if ((tx == nullptr) || (tx->after == 0))
        return false;

    const size_t before = std::min(count, tx->before);
    memset(samples, 0, before * sizeof(int16_t));
    tx->before -= before;
    samples += before;
    count -= before;

    const size_t sent = tx->modulator.read(samples, count);
    samples += sent;
    count -= sent;

    memset(samples, 0, count * sizeof(int16_t));
    tx->after -= std::min(count, tx->after);
    return true;
}

void mdcTx_stop(void)
{
    tx.reset();
}
