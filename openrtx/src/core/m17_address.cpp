/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/m17_address.h"
#include "protocols/M17/Callsign.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>

static bool validChar(const char c)
{
    return ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9'))
        || (c == '-') || (c == '/') || (c == '.') || (c == ' ');
}

int m17addr_encode(const char *call, uint8_t *address)
{
    const size_t len = strnlen(call, M17_ADDRESS_CALL_MAX + 1);
    char upper[M17_ADDRESS_CALL_MAX + 1] = { 0 };

    if ((len == 0) || (len > M17_ADDRESS_CALL_MAX) || (call[0] == ' ')
        || (call[len - 1] == ' '))
        return -EINVAL;

    for (size_t i = 0; i < len; i++) {
        const bool lower = (call[i] >= 'a') && (call[i] <= 'z');
        upper[i] = lower ? (char)(call[i] - 'a' + 'A') : call[i];
        if (!validChar(upper[i]))
            return -EINVAL;
    }

    const M17::call_t encoded = M17::Callsign(upper);
    // "INVALID" is the name of the address that is not one
    if (std::all_of(encoded.begin(), encoded.end(),
                    [](const uint8_t b) { return b == 0; }))
        return -EINVAL;

    std::copy(encoded.begin(), encoded.end(), address);
    return 0;
}

int m17addr_decode(const uint8_t *address, char *call)
{
    M17::call_t encoded;
    std::copy(address, address + M17_ADDRESS_SIZE, encoded.begin());

    memset(call, 0, M17_ADDRESS_CALL_MAX + 1);
    if (std::all_of(encoded.begin(), encoded.end(),
                    [](const uint8_t b) { return b == 0; }))
        return -EINVAL;

    const M17::Callsign decoded(encoded);
    strncpy(call, static_cast<const char *>(decoded), M17_ADDRESS_CALL_MAX);
    return 0;
}
