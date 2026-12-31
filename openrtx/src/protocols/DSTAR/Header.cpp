/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/DSTAR/Coding.hpp"
#include "protocols/DSTAR/Header.hpp"
#include <cstring>

using namespace DSTAR;

/*
 * Places in the header, 4.1.1 of STD7.0.
 */
static constexpr size_t RPT2_AT = 3;
static constexpr size_t RPT1_AT = 11;
static constexpr size_t UR_AT = 19;
static constexpr size_t MY_AT = 27;
static constexpr size_t SUFFIX_AT = 35;
static constexpr size_t CHECK_AT = 39;

static void readText(char *text, const uint8_t *bytes, const size_t length)
{
    size_t end = 0;

    for (size_t i = 0; i < length; i++) {
        const bool printable = (bytes[i] >= 0x20) && (bytes[i] < 0x7F);
        text[i] = printable ? static_cast<char>(bytes[i]) : ' ';
        if (text[i] != ' ')
            end = i + 1;
    }
    text[end] = '\0';
}

static void writeText(uint8_t *bytes, const char *text, const size_t length)
{
    const size_t used = strnlen(text, length);

    memset(bytes, ' ', length);
    memcpy(bytes, text, used);
}

void Header::parse(const header_t &bytes)
{
    flags = bytes[0];
    readText(rpt2, &bytes[RPT2_AT], CALL_LENGTH);
    readText(rpt1, &bytes[RPT1_AT], CALL_LENGTH);
    readText(ur, &bytes[UR_AT], CALL_LENGTH);
    readText(my, &bytes[MY_AT], CALL_LENGTH);
    readText(suffix, &bytes[SUFFIX_AT], SUFFIX_LENGTH);
}

void Header::build(header_t &bytes) const
{
    bytes[0] = flags;
    bytes[1] = 0;
    bytes[2] = 0;
    writeText(&bytes[RPT2_AT], rpt2, CALL_LENGTH);
    writeText(&bytes[RPT1_AT], rpt1, CALL_LENGTH);
    writeText(&bytes[UR_AT], ur, CALL_LENGTH);
    writeText(&bytes[MY_AT], my, CALL_LENGTH);
    writeText(&bytes[SUFFIX_AT], suffix, SUFFIX_LENGTH);

    const uint16_t check = Coding::check(bytes.data(), CHECK_AT);
    bytes[CHECK_AT] = check & 0xFF;
    bytes[CHECK_AT + 1] = check >> 8;
}
