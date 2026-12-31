/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_shell.h"
#include "core/http.h"
#include "core/sha256.h"

#include <string.h>

void netShell_answer(const char *password, const char *challenge, char *answer)
{
    static const char label[] = "OpenRTX shell ";
    struct hmacSha256 ctx;
    uint8_t mac[SHA256_BYTES];

    hmacSha256_init(&ctx, password, strlen(password));
    hmacSha256_update(&ctx, label, sizeof(label) - 1);
    hmacSha256_update(&ctx, challenge, NET_SHELL_DIGITS);
    hmacSha256_final(&ctx, mac);
    http_hex(answer, mac, NET_SHELL_DIGITS / 2);
}
