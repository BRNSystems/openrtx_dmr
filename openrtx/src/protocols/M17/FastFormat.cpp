/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/FastFormat.hpp"
#include "core/utils.h"

using namespace M17;

/*
 * At 4800 symbols/s the symbols are where M17 has them. The faster pulses do
 * not fit between those of the sync words without disturbing them, so there
 * are 15 samples of distance, one and a half symbols, at both ends.
 * With rate 3/4 and four bits of tail, symbols * bits * 3 / 4 - 4 bits remain,
 * in whole bytes, one of them the counter.
 */
static const FastFormat formats[] = {
    { 4800, 184, 2, 33, 80 },  { 4800, 184, 3, 50, 80 },
    { 9600, 364, 2, 66, 85 },  { 12000, 455, 2, 83, 85 },
    { 9600, 364, 3, 100, 85 }, { 12000, 455, 3, 126, 85 },
};

static_assert(ARRAY_SIZE(formats) == (M17_SPEED_NUM - 1),
              "A format for every speed but the normal one");

const FastFormat *FastFormat::get(const enum m17Speed speed)
{
    if ((speed == M17_SPEED_NORMAL) || (speed >= M17_SPEED_NUM))
        return nullptr;

    return &formats[speed - 1];
}
