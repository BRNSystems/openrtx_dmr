/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <string>

#include "core/http.h"
#include "core/sha256.h"

static uint32_t testRandom(void)
{
    static uint32_t value = 7;
    return value *= 2654435761U;
}

/// What a function writes, in a buffer of a size.
template <typename F>
static std::string written(F put, const size_t size = 400)
{
    std::string buf(size, '\0');
    struct httpText t = { &buf[0], size, 0, false, 0 };
    put(&t);
    REQUIRE(t.len <= size);
    if (t.full)
        return "full";
    return buf.substr(0, t.len);
}

TEST_CASE("Texts from anywhere stay texts", "[http]")
{
    const char evil[] = "<script>\"a\" & 'b'\r\n</script>";

    REQUIRE(written([&](struct httpText *t) { http_putEscaped(t, evil); })
            == "&#60;script&#62;&#34;a&#34; &#38; &#39;b&#39;  "
               "&#60;/script&#62;");
    REQUIRE(written([&](struct httpText *t) { http_putJson(t, "a\"\\<\n\xC3"); })
            == "a\\u0022\\u005c\\u003c\\u000a\\u00c3");
    REQUIRE(written([&](struct httpText *t) { http_putUrl(t, "a b/\"?#%&"); })
            == "a%20b/%22%3F%23%25%26");
}

static std::string cleaned(const std::string &text, const size_t max = 40)
{
    std::string buf = text + '\0';
    const size_t len = http_clean(&buf[0], max);
    REQUIRE(len == strlen(buf.c_str()));
    return buf.c_str();
}

TEST_CASE("Texts of strangers are made fit to be kept", "[http]")
{
    REQUIRE(cleaned("  Hello,  you \n") == "Hello,  you");
    REQUIRE(cleaned("\x1B[2J\x07 a\x7F\r\nb") == "[2J ab");
    REQUIRE(cleaned("\u017Elu\u0165 \u20AC \U0001F600")
            == "\u017Elu\u0165 \u20AC \U0001F600");
    // C1 controls, as terminals take them; hidden and turning characters
    REQUIRE(cleaned("a\u009Bb\u202Ec\u200Bd\uFEFF\u2066e") == "abcde");
    // Broken, overlong, surrogate, past the end
    REQUIRE(cleaned("a\xC3") == "a");
    REQUIRE(cleaned("a\xE2\x82z") == "az");
    REQUIRE(cleaned("a\x9Bz\xFF") == "az");
    REQUIRE(cleaned("\xC0\xBC\xE0\x80\xBC\xED\xA0\x80\xF4\x90\x80\x80.") == ".");
    // Cut at a character
    REQUIRE(cleaned("abcd", 3) == "abc");
    REQUIRE(cleaned("ab\u20ACd", 4) == "ab");
    REQUIRE(cleaned("ab c", 3) == "ab");
    REQUIRE(cleaned("", 3) == "");
}

TEST_CASE("A long text is sent in parts", "[http]")
{
    std::string all;
    for (int i = 0; i < 1000; i++)
        all += 'a' + (i % 26);

    std::string sent;
    for (int block = 0; block < 20; block++) {
        std::string buf(300, '\0');
        struct httpText t = { &buf[0], buf.size(), 0, false, sent.size() };
        http_put(&t, all.c_str());
        sent += buf.substr(0, t.len);
        if (t.full == false)
            break;
        REQUIRE(t.len > 0);
    }
    REQUIRE(sent == all);
}

TEST_CASE("A page never runs over its buffer", "[http]")
{
    for (size_t size = 1; size < 20; size++) {
        written([](struct httpText *t) { http_put(t, "0123456789"); }, size);
        written([](struct httpText *t) { http_putEscaped(t, "<<<<<"); }, size);
        written([](struct httpText *t) { http_printf(t, "%d", 123456); }, size);
    }
    REQUIRE(written([](struct httpText *t) { http_put(t, "0123456789"); }, 10)
            == "0123456789");
    REQUIRE(written([](struct httpText *t) { http_put(t, "0123456789"); }, 9)
            == "full");
    // Nothing after what did not fit
    REQUIRE(written(
                [](struct httpText *t) {
                    http_put(t, "0123456789");
                    http_put(t, "0");
                },
                9)
            == "full");
}

static int decode(const std::string &in, std::string &out,
                  const bool form = false, const size_t size = 20)
{
    std::string buf(size, 'x');
    const int ret = http_decode(&buf[0], size, in.data(), in.size(), form);
    out = (ret >= 0) ? buf.substr(0, ret) : "";
    return ret;
}

TEST_CASE("Percent encoding", "[http]")
{
    std::string out;

    REQUIRE(decode("/a%20b%2Fc+d", out) == 8);
    REQUIRE(out == "/a b/c+d");
    REQUIRE(decode("a+b%0Ac", out, true) == 5);
    REQUIRE(out == "a b c");
    for (const char *bad : { "%", "%4", "%zz", "%00", "%0a", "a%1fb", "%7f",
                             "12345678901234567890" })
        REQUIRE(decode(bad, out) == -EINVAL);
    REQUIRE(decode("1234567890123456789", out) == 19);
}

TEST_CASE("Values of a form", "[http]")
{
    const std::string form = "a=1&name=J%C3%B6rg+K&empty=&aa=2&a=3&x";
    char out[12];
    const auto value = [&](const char *name) {
        return http_formValue(form.data(), form.size(), name, out, sizeof(out));
    };

    REQUIRE(value("a") == 1);
    REQUIRE(std::string(out) == "1");
    REQUIRE(value("name") == 7);
    REQUIRE(std::string(out) == "J\xC3\xB6rg K");
    REQUIRE(value("empty") == 0);
    REQUIRE(value("aa") == 1);
    REQUIRE(value("x") == -ENOENT);
    REQUIRE(value("nam") == -ENOENT);
    REQUIRE(value("") == -ENOENT);
    REQUIRE(out[0] == '\0');
    REQUIRE(http_formValue("v=1234567890ab", 14, "v", out, sizeof(out))
            == -EINVAL);
    REQUIRE(out[0] == '\0');
}

TEST_CASE("Header lines", "[http]")
{
    char line[] = "HOST: \t 12.255.255.1  \r";
    REQUIRE(http_header(line, "Hos") == nullptr);
    REQUIRE(http_header(line, "Host:") == nullptr);
    REQUIRE(std::string(http_header(line, "host")) == "12.255.255.1");
    char empty[] = "Host:";
    REQUIRE(std::string(http_header(empty, "Host")) == "");
}

static std::string hash(const std::string &text)
{
    struct sha256 ctx;
    uint8_t d[SHA256_BYTES];
    std::string out;
    char digits[3];

    sha256_init(&ctx);
    sha256_update(&ctx, text.data(), text.size());
    sha256_final(&ctx, d);
    for (const uint8_t byte : d) {
        snprintf(digits, sizeof(digits), "%02x", byte);
        out += digits;
    }
    return out;
}

struct Browser {
    struct httpAuth auth;
    uint32_t now = 0xFFFFFF00;
    std::string nonce;
    std::string password = "correct horse";
    std::string readPassword; ///< Of the radio.
    std::string uri = "/radio/files/?n=2";
    std::string method = "GET";
    std::string extra;

    Browser()
    {
        httpAuth_init(&auth, testRandom);
        ask();
    }

    void ask()
    {
        char out[HTTP_NONCE_SIZE];
        httpAuth_nonce(&auth, now, out);
        REQUIRE(strlen(out) == (HTTP_NONCE_SIZE - 1));
        nonce = out;
    }

    std::string header(const uint32_t count) const
    {
        char nc[9];
        snprintf(nc, sizeof(nc), "%08x", count);
        const std::string response =
            hash(hash("me:OpenRTX:" + password) + ":" + nonce + ":" + nc
                 + ":0a4f:auth:" + hash(method + ":" + uri));
        return "Digest username=\"me\", realm=\"OpenRTX\", nonce=\"" + nonce
             + "\", uri=\"" + uri + "\", algorithm=SHA-256, response=\""
             + response + "\", qop=auth, nc=" + nc + ", cnonce=\"0a4f\""
             + extra;
    }

    uint8_t check(std::string value, const char *target = "/radio/files/?n=2",
                  const char *as = "GET")
    {
        const struct netPasswords passwords = { "correct horse",
                                                readPassword.c_str() };
        return httpAuth_check(&auth, &passwords, as, target, &value[0], now);
    }
};

TEST_CASE("Digest of the example of RFC 7616", "[http]")
{
    // 3.9.1, with its realm, so by the formula alone
    REQUIRE(hash(hash("Mufasa:http-auth@example.org:Circle of Life")
                 + ":7ypf/xlj9XXwfDPEoM4URrv/xwf94BcCAzFZH4GiTo0v:00000001:"
                   "f2/wE4q74E6zIJEtWaHKaf5wv/H5QzzpXusqGemxURZJ:auth:"
                 + hash("GET:/dir/index.html"))
            == "753927fa0e85d155564e2e272a28d1802ca10daf4496794697cf8db5856cb6"
               "c1");
}

TEST_CASE("Digest authentication", "[http]")
{
    Browser b;

    REQUIRE(b.check(b.header(1)) == HTTP_AUTH_OK);

    SECTION("Each count is taken once, in any order")
    {
        REQUIRE(b.check(b.header(1)) == HTTP_AUTH_STALE);
        REQUIRE(b.check(b.header(5)) == HTTP_AUTH_OK);
        REQUIRE(b.check(b.header(3)) == HTTP_AUTH_OK);
        REQUIRE(b.check(b.header(3)) == HTTP_AUTH_STALE);
        REQUIRE(b.check(b.header(2)) == HTTP_AUTH_OK);
        REQUIRE(b.check(b.header(1)) == HTTP_AUTH_STALE);
        REQUIRE(b.check(b.header(100)) == HTTP_AUTH_OK);
        REQUIRE(b.check(b.header(4)) == HTTP_AUTH_STALE);
        REQUIRE(b.check(b.header(0)) == HTTP_AUTH_STALE);
    }
    SECTION("For this request only")
    {
        REQUIRE(b.check(b.header(2), "/radio/config") == HTTP_AUTH_NONE);
        REQUIRE(b.check(b.header(2), b.uri.c_str(), "POST") == HTTP_AUTH_WRONG);
    }
    SECTION("A nonce gets too old")
    {
        b.now += 599999;
        REQUIRE(b.check(b.header(2)) == HTTP_AUTH_OK);
        b.now += 1;
        REQUIRE(b.check(b.header(3)) == HTTP_AUTH_STALE);
        b.ask();
        REQUIRE(b.check(b.header(1)) == HTTP_AUTH_OK);
    }
    SECTION("A nonce not ours")
    {
        for (const size_t i : { 0, 9, 20, 31 }) {
            const std::string good = b.nonce;
            b.nonce[i] = (b.nonce[i] == '1') ? '2' : '1';
            REQUIRE(b.check(b.header(2)) == HTTP_AUTH_STALE);
            b.nonce = good;
        }
        b.nonce = "short";
        REQUIRE(b.check(b.header(2)) == HTTP_AUTH_NONE);
    }
    SECTION("More nonces than places")
    {
        const std::string first = b.nonce;
        for (int i = 0; i < HTTP_NONCES; i++) {
            b.ask();
            REQUIRE(b.check(b.header(1)) == HTTP_AUTH_OK);
        }
        b.nonce = first;
        REQUIRE(b.check(b.header(1)) == HTTP_AUTH_STALE);
        REQUIRE(b.check(b.header(2)) == HTTP_AUTH_STALE);
    }
    SECTION("Wrong passwords have to wait, but not who is in")
    {
        Browser other;
        other.auth = b.auth;
        const std::string proven = b.nonce;
        for (int i = 0; i < 3; i++) {
            b.ask();
            b.password = "wrong";
            REQUIRE(b.check(b.header(1)) == HTTP_AUTH_WRONG);
        }
        b.password = "correct horse";
        b.ask();
        REQUIRE(b.check(b.header(1)) == HTTP_AUTH_WAIT);
        b.nonce = proven;
        REQUIRE(b.check(b.header(2)) == HTTP_AUTH_OK);
    }
    SECTION("A made up nonce does not save the wait")
    {
        // Only its number is that of the one proven before
        b.nonce.replace(16, std::string::npos, 16, '0');
        b.password = "wrong";
        for (int i = 0; i < 3; i++)
            b.check(b.header(2));
        REQUIRE(b.check(b.header(2)) == HTTP_AUTH_WAIT);
        b.password = "correct horse";
        REQUIRE(b.check(b.header(2)) == HTTP_AUTH_WAIT);
    }
    SECTION("Credentials that make no sense")
    {
        const std::string good = b.header(2);
        for (size_t i = 0; i < good.size(); i++)
            REQUIRE(b.check(good.substr(0, i)) != HTTP_AUTH_OK);
        REQUIRE(b.check("Basic bWU6cGFzc3dvcmQ=") == HTTP_AUTH_NONE);
        std::string other = good;
        other.replace(other.find("SHA-256"), 7, "MD5    ");
        REQUIRE(b.check(other) == HTTP_AUTH_NONE);
        other = good;
        other.replace(other.find("OpenRTX"), 7, "openrtx");
        REQUIRE(b.check(other) == HTTP_AUTH_NONE);
        REQUIRE(b.check(good + ", opaque=\"a\\\"b\"") == HTTP_AUTH_OK);
    }
}

TEST_CASE("The password that only reads", "[http]")
{
    Browser b;

    b.password = "only look";
    REQUIRE(b.check(b.header(1)) == HTTP_AUTH_WRONG);
    b.readPassword = "only look";
    REQUIRE(b.check(b.header(2)) == HTTP_AUTH_READ);
    b.password = "correct horse";
    REQUIRE(b.check(b.header(3)) == HTTP_AUTH_OK);
}

TEST_CASE("A text too long for a buffer goes on in the next one", "[http]")
{
    const auto put = [](struct httpText *t) {
        http_put(t, "<b>");
        http_putEscaped(t, "a<b>&\"long text\"");
        http_printf(t, "%d", 12345);
        http_put(t, "</b>");
    };
    const std::string whole = written(put);

    for (size_t size = 6; size < whole.size() + 2; size++) {
        std::string all;
        for (int i = 0; i < 40; i++) {
            char buf[80];
            struct httpText t = { buf, size, 0, false, all.size() };
            put(&t);
            all.append(buf, t.len);
            if (t.full == false)
                break;
            REQUIRE(t.len > 0);
        }
        REQUIRE(all == whole);
    }
}
