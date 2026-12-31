/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <string>
#include <vector>

#include "core/qr.h"
#include "core/reed_solomon.h"

/*
 * A reader for one block, as versions 1 to 3 have with the levels L and M. It
 * is written from the reading side of the standard: positions first.
 */
static constexpr int FORMAT_MASK = 0x5412;

static int formatBits(const struct qrCode &qr)
{
    int bits = 0;

    // Row 8 from the left, then column 8 upwards, the highest bit first
    for (int x : { 0, 1, 2, 3, 4, 5, 7, 8 })
        bits = (bits << 1) | (qr_isDark(&qr, x, 8) ? 1 : 0);
    for (int y : { 7, 5, 4, 3, 2, 1, 0 })
        bits = (bits << 1) | (qr_isDark(&qr, 8, y) ? 1 : 0);

    return bits ^ FORMAT_MASK;
}

static bool isData(const int size, const int x, const int y)
{
    const bool corner = ((x < 9) && (y < 9)) || ((x > (size - 9)) && (y < 9))
                     || ((x < 9) && (y > (size - 9)));
    const bool align = (size > 21) && (x >= (size - 9)) && (x <= (size - 5))
                    && (y >= (size - 9)) && (y <= (size - 5));

    return !corner && !align && (x != 6) && (y != 6);
}

static bool mask(const int number, const int i, const int j)
{
    switch (number) {
        case 0:
            return (i + j) % 2 == 0;
        case 1:
            return i % 2 == 0;
        case 2:
            return j % 3 == 0;
        case 3:
            return (i + j) % 3 == 0;
        case 4:
            return (i / 2 + j / 3) % 2 == 0;
        case 5:
            return i * j % 2 + i * j % 3 == 0;
        case 6:
            return (i * j % 2 + i * j % 3) % 2 == 0;
        default:
            return ((i + j) % 2 + i * j % 3) % 2 == 0;
    }
}

static std::vector<uint8_t> readWords(const struct qrCode &qr)
{
    const int number = (formatBits(qr) >> 10) & 7;
    std::vector<uint8_t> words;
    int bits = 0;
    int value = 0;
    int pair = 0;

    for (int right = qr.size - 1; right > 0; right -= 2, pair++) {
        if (right == 6)
            right = 5;
        for (int step = 0; step < qr.size; step++) {
            const int y = (pair % 2 == 0) ? (qr.size - 1 - step) : step;
            for (int x = right; x > (right - 2); x--) {
                if (!isData(qr.size, x, y))
                    continue;
                const bool dark = qr_isDark(&qr, x, y) != mask(number, y, x);
                value = (value << 1) | (dark ? 1 : 0);
                if (++bits % 8 == 0)
                    words.push_back((uint8_t)value);
            }
        }
    }

    return words;
}

TEST_CASE("A QR code reads back", "[qr]")
{
    // Error correction codewords of the versions 1 to 3 in the levels L, M
    static const uint8_t ECC[3][2] = { { 7, 10 }, { 10, 16 }, { 15, 26 } };
    struct qrCode qr;
    size_t read = 0;

    for (size_t len = 1; len <= 53; len++) {
        std::string text;
        for (size_t i = 0; i < len; i++)
            text += (char)('!' + ((i * 7 + len) % 90));
        INFO(text);
        REQUIRE(qr_encode(&qr, text.c_str()) == 0);

        const int version = (qr.size - 17) / 4;
        const int level = (formatBits(qr) >> 13) ^ 1; // 01 is L, 00 is M
        REQUIRE(version <= 3);
        if (level > 1)
            continue;

        std::vector<uint8_t> words = readWords(qr);
        REQUIRE(words.size()
                == ((version == 1) ? 26U :
                    (version == 2) ? 44U :
                                     70U));
        REQUIRE(
            rs_decode(words.data(), words.size(), ECC[version - 1][level], 0, 0)
            == 0);
        REQUIRE((words[0] >> 4) == 4);
        REQUIRE((((words[0] & 15) << 4) | (words[1] >> 4)) == (int)len);
        for (size_t i = 0; i < len; i++) {
            const int c = ((words[i + 1] & 15) << 4) | (words[i + 2] >> 4);
            REQUIRE(c == text[i]);
        }
        read++;
    }

    REQUIRE(read > 30);
}

TEST_CASE("The size of a QR code follows the text", "[qr]")
{
    struct qrCode qr;

    REQUIRE(qr_encode(&qr, "") == -EMSGSIZE);
    REQUIRE(qr_encode(&qr, std::string(135, 'a').c_str()) == -EMSGSIZE);

    REQUIRE(qr_encode(&qr, "OK1ABC") == 0);
    REQUIRE(qr.size == 21);
    REQUIRE(qr.level == QR_LEVEL_H);
    REQUIRE(qr_encode(&qr, std::string(17, 'a').c_str()) == 0);
    REQUIRE(qr.size == 21);
    REQUIRE(qr.level == QR_LEVEL_L);
    REQUIRE(qr_encode(&qr, std::string(134, 'a').c_str()) == 0);
    REQUIRE(qr.size == QR_SIZE_MAX);

    // Nothing is dark around it
    REQUIRE_FALSE(qr_isDark(&qr, -1, 0));
    REQUIRE_FALSE(qr_isDark(&qr, 0, QR_SIZE_MAX));
    REQUIRE(qr_isDark(&qr, 0, 0));
}
