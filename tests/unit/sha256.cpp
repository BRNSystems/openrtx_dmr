/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <string>

#include "core/sha256.h"

static std::string hex(const uint8_t *data, const size_t len)
{
    static const char digits[] = "0123456789abcdef";
    std::string text;

    for (size_t i = 0; i < len; i++) {
        text += digits[data[i] >> 4];
        text += digits[data[i] & 0x0F];
    }
    return text;
}

/// Digest of a text handed over in pieces of a size.
static std::string digest(const std::string &text, const size_t piece)
{
    struct sha256 ctx;
    uint8_t out[SHA256_BYTES];

    sha256_init(&ctx);
    for (size_t i = 0; i < text.size(); i += piece) {
        const std::string part = text.substr(i, piece);
        sha256_update(&ctx, part.data(), part.size());
    }
    sha256_final(&ctx, out);
    return hex(out, sizeof(out));
}

static std::string mac(const std::string &key, const std::string &text)
{
    struct hmacSha256 ctx;
    uint8_t out[SHA256_BYTES];

    hmacSha256_init(&ctx, key.data(), key.size());
    hmacSha256_update(&ctx, text.data(), text.size());
    hmacSha256_final(&ctx, out);
    return hex(out, sizeof(out));
}

TEST_CASE("SHA-256 of the examples of FIPS 180-4", "[sha256]")
{
    for (const size_t piece : { 1, 7, 64, 1000 }) {
        REQUIRE(digest("", piece)
                == "e3b0c44298fc1c149afbf4c8996fb924"
                   "27ae41e4649b934ca495991b7852b855");
        REQUIRE(digest("abc", piece)
                == "ba7816bf8f01cfea414140de5dae2223"
                   "b00361a396177a9cb410ff61f20015ad");
        REQUIRE(digest("abcdbcdecdefdefgefghfghighijhijk"
                       "ijkljklmklmnlmnomnopnopq",
                       piece)
                == "248d6a61d20638b8e5c026930c3e6039"
                   "a33ce45964ff2167f6ecedd419db06c1");
        REQUIRE(digest(std::string(1000000, 'a'), piece)
                == "cdc76e5c9914fb9281a1c7e284d73e67"
                   "f1809a48a497200e046d39ccc7112cd0");
    }
}

TEST_CASE("HMAC-SHA-256 of the test cases of RFC 4231", "[sha256]")
{
    REQUIRE(mac(std::string(20, '\x0b'), "Hi There")
            == "b0344c61d8db38535ca8afceaf0bf12b"
               "881dc200c9833da726e9376c2e32cff7");
    REQUIRE(mac("Jefe", "what do ya want for nothing?")
            == "5bdcc146bf60754e6a042426089575c7"
               "5a003f089d2739839dec58b964ec3843");
    REQUIRE(mac(std::string(20, '\xaa'), std::string(50, '\xdd'))
            == "773ea91e36800e46854db8ebd09181a7"
               "2959098b3ef8c122d9635514ced565fe");
    REQUIRE(mac(std::string(131, '\xaa'),
                "Test Using Larger Than Block-Size Key - Hash Key First")
            == "60e431591ee0b67f0d8a26aacbf5b77f"
               "8e0bc6213728c5140546040f0ee37f54");
}

TEST_CASE("Secrets are compared whole", "[sha256]")
{
    REQUIRE(sha256_same("abcdef", "abcdef", 6));
    REQUIRE(sha256_same("abcdef", "abcdeg", 5));
    REQUIRE_FALSE(sha256_same("abcdef", "abcdeg", 6));
    REQUIRE_FALSE(sha256_same("abcdef", "bbcdef", 6));
}
