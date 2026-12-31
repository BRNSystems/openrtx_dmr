/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "peripherals/uid.h"
#include "core/sha256.h"
#include "core/utils.h"
#include "stm32f4xx.h"

#define UID_BYTES 12 ///< RM0090 39.1, unique device ID register.

uint32_t uid_get(void)
{
    uint8_t digest[SHA256_BYTES];
    struct sha256 ctx;

    // Chips of one wafer differ in few bits: all of them count
    sha256_init(&ctx);
    sha256_update(&ctx, (const void *)UID_BASE, UID_BYTES);
    sha256_final(&ctx, digest);
    return getLe32(digest);
}
