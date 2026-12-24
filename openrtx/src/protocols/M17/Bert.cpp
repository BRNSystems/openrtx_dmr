/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/Bert.hpp"
#include "protocols/M17/Utils.hpp"

using namespace M17;

Bert::Bert()
{
    reset();
}

Bert::~Bert()
{
}

void Bert::reset()
{
    tx.reset();
    rx.reset();
    bitCount = 0;
    errorCount = 0;
    correctedCount = 0;
    frameCount = 0;
    rxLocked = false;
}

void Bert::generate(bert_t &frame)
{
    frame.fill(0);
    for (size_t i = 0; i < BITS; i++)
        setBit(frame, i, tx.generateBit());
}

void Bert::check(const bert_t &frame, const uint16_t corrected)
{
    size_t checked = 0;
    size_t wrong = 0;

    frameCount++;
    for (size_t i = 0; i < BITS; i++) {
        const bool bit = getBit(frame, i);

        // The bit that completes the lock is part of it, not checked
        if (!rxLocked) {
            rxLocked = rx.syncronize(bit);
            continue;
        }

        checked++;
        if (!rx.validateBit(bit))
            wrong++;
    }

    if (wrong > RESYNC_ERRORS) {
        rx.reset();
        rxLocked = false;
        return;
    }

    bitCount += checked;
    errorCount += wrong;
    if (checked > 0)
        correctedCount += corrected;
}
