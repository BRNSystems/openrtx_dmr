/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "core/sha1.h"
#include "core/totp.h"

static constexpr uint32_t UNIX_2000 = 946684800;

static std::string hex(const uint8_t *data, const size_t size)
{
    std::string text;
    char byte[3];

    for (size_t i = 0; i < size; i++) {
        std::snprintf(byte, sizeof(byte), "%02x", data[i]);
        text += byte;
    }
    return text;
}

static std::string digest(const std::string &text)
{
    struct sha1 ctx;
    uint8_t out[SHA1_SIZE];

    sha1_init(&ctx);
    sha1_update(&ctx, (const uint8_t *)text.data(), text.size());
    sha1_final(&ctx, out);
    return hex(out, sizeof(out));
}

static std::string hmac(const std::string &key, const std::string &text)
{
    uint8_t out[SHA1_SIZE];

    sha1_hmac((const uint8_t *)key.data(), key.size(),
              (const uint8_t *)text.data(), text.size(), out);
    return hex(out, sizeof(out));
}

TEST_CASE("SHA-1 of the published messages", "[sha1]")
{
    // FIPS 180 examples, RFC 3174
    REQUIRE(digest("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
    REQUIRE(digest("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")
            == "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    REQUIRE(digest(std::string(1000000, 'a'))
            == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    REQUIRE(digest("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
}

TEST_CASE("HMAC-SHA-1 of RFC 2202", "[sha1]")
{
    REQUIRE(hmac(std::string(20, '\x0b'), "Hi There")
            == "b617318655057264e28bc0b6fb378c8ef146be00");
    REQUIRE(hmac("Jefe", "what do ya want for nothing?")
            == "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79");
    REQUIRE(hmac(std::string(20, '\xaa'), std::string(50, '\xdd'))
            == "125d7342b9ac11cd91a39af48aa17b4f63f175d3");
    REQUIRE(hmac(std::string(80, '\xaa'),
                 "Test Using Larger Than Block-Size Key - Hash Key First")
            == "aa4ae5e15272d00e95705637ce8a3b55ed402112");
}

static struct totpEntry rfcEntry(const uint8_t digits)
{
    struct totpEntry entry = {};

    std::memcpy(entry.key, "12345678901234567890", 20);
    entry.keyLength = 20;
    entry.digits = digits;
    entry.period = TOTP_PERIOD;
    return entry;
}

TEST_CASE("Codes of RFC 4226, by a counter", "[totp]")
{
    static const char *const CODES[] = {
        "755224", "287082", "359152", "969429", "338314",
        "254676", "287922", "162583", "399871", "520489",
    };
    const struct totpEntry entry = rfcEntry(6);
    char code[TOTP_CODE_SIZE];

    for (uint64_t i = 0; i < 10; i++) {
        totp_hotp(&entry, i, code);
        REQUIRE(std::string(code) == CODES[i]);
    }
}

TEST_CASE("Codes of RFC 6238, by the time", "[totp]")
{
    // Appendix B, the SHA-1 rows; the first one is before 2000
    static const struct {
        uint64_t time;
        const char *code;
    } CODES[] = {
        { 1111111109, "07081804" },
        { 1111111111, "14050471" },
        { 1234567890, "89005924" },
        { 2000000000, "69279037" },
    };
    const struct totpEntry entry = rfcEntry(8);
    char code[TOTP_CODE_SIZE];

    totp_hotp(&entry, 59 / 30, code);
    REQUIRE(std::string(code) == "94287082");
    totp_hotp(&entry, 20000000000ULL / 30, code);
    REQUIRE(std::string(code) == "65353130");

    for (const auto &c : CODES) {
        const uint32_t left = totp_code(&entry, (uint32_t)(c.time - UNIX_2000),
                                        code);
        REQUIRE(std::string(code) == c.code);
        REQUIRE(left == 30 - (c.time % 30));
    }
}

TEST_CASE("Base32 of RFC 4648", "[totp]")
{
    static const struct {
        const char *text;
        const char *data;
    } CASES[] = {
        { "", "" },
        { "MY======", "f" },
        { "MZXQ====", "fo" },
        { "MZXW6===", "foo" },
        { "MZXW6YQ=", "foob" },
        { "MZXW6YTB", "fooba" },
        { "MZXW6YTBOI======", "foobar" },
        { "mzxw 6ytb-oi", "foobar" },
    };
    uint8_t data[8];

    for (const auto &c : CASES) {
        const int length = totp_base32(c.text, data, sizeof(data));
        REQUIRE(length == (int)std::strlen(c.data));
        REQUIRE(std::memcmp(data, c.data, (size_t)length) == 0);
    }

    REQUIRE(totp_base32("MZXW1", data, sizeof(data)) == -EINVAL);
    REQUIRE(totp_base32("MZXW6YTBMZXW6YTB", data, sizeof(data)) == -EINVAL);
}

static int parse(const std::string &text, struct totpEntry *entry)
{
    char line[160];

    std::snprintf(line, sizeof(line), "%s", text.c_str());
    return totp_parseLine(line, entry);
}

TEST_CASE("Lines of the key file", "[totp]")
{
    struct totpEntry entry;

    REQUIRE(parse("", &entry) == 1);
    REQUIRE(parse("# a comment", &entry) == 1);

    REQUIRE(parse("Mail,MZXW6YTB", &entry) == 0);
    REQUIRE(std::string(entry.name) == "Mail");
    REQUIRE(entry.keyLength == 5);
    REQUIRE(entry.digits == 6);
    REQUIRE(entry.period == 30);

    REQUIRE(parse("A name far too long for it,MZXW6YTB,8,60", &entry) == 0);
    REQUIRE(std::string(entry.name) == "A name far too long");
    REQUIRE(entry.digits == 8);
    REQUIRE(entry.period == 60);

    for (const char *bad :
         { "Mail", ",MZXW6YTB", "Mail,", "Mail,M1", "Mail,MZXW6YTB,5",
           "Mail,MZXW6YTB,6,0", "Mail,MZXW6YTB,x" })
        REQUIRE(parse(bad, &entry) == -EINVAL);
}
