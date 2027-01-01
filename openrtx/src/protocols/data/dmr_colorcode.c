/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/dmr_colorcode.h"

#include <string.h>

void dmrColorCode_reset(struct dmrColorCodes *codes)
{
    memset(codes->heard, 0xFF, sizeof(codes->heard));
    codes->next = 0;
}

bool dmrColorCode_heard(struct dmrColorCodes *codes, const uint8_t cc)
{
    uint8_t votes = 0;

    codes->heard[codes->next] = cc;
    codes->next = (codes->next + 1) % DMR_CC_SLOTS;
    for (uint8_t i = 0; i < DMR_CC_SLOTS; i++) {
        if (codes->heard[i] == cc)
            votes++;
    }

    return votes >= DMR_CC_VOTES;
}
