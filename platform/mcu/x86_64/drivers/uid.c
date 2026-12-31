/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "peripherals/uid.h"

uint32_t uid_get(void)
{
    // There is one emulator
    return 0x4C696E78;
}
