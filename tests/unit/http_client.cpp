/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/http_client.h"

struct Reader {
    struct httpReply r;
    std::string body;

    Reader()
    {
        httpReply_init(&r);
    }

    /// Feed in pieces, each in memory of its own size.
    void feed(const std::string &text, const size_t piece)
    {
        for (size_t i = 0; i < text.size(); i += piece) {
            const std::string part = text.substr(i, piece);
            std::vector<uint8_t> bytes(part.begin(), part.end());
            const size_t len = httpReply_take(&r, bytes.data(), bytes.size());
            REQUIRE(len <= bytes.size());
            body.append((char *)bytes.data(), len);
        }
    }
};

TEST_CASE("HTTP replies", "[http_client]")
{
    const size_t piece = GENERATE(1, 7, 1000);
    Reader t;

    SECTION("With a length")
    {
        t.feed("HTTP/1.1 200 OK\r\ncontent-type: text/html; charset=utf-8\r\n"
               "Content-Length: 5\r\n\r\nhelloXXX",
               piece);
        REQUIRE(t.r.status == 200);
        REQUIRE(t.r.content == HTTP_CONTENT_HTML);
        REQUIRE(t.r.done);
        REQUIRE(t.body == "hello");
    }
    SECTION("Up to the end")
    {
        t.feed("HTTP/1.0 404 Not Found\nContent-Type: text/plain\n\nno", piece);
        REQUIRE(t.r.status == 404);
        REQUIRE(t.r.content == HTTP_CONTENT_TEXT);
        REQUIRE(t.r.done == false);
        httpReply_end(&t.r);
        REQUIRE(t.r.done);
        REQUIRE(t.body == "no");
    }
    SECTION("In chunks, after a word that it goes on")
    {
        t.feed("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\n"
               "Transfer-Encoding: chunked\r\n\r\n4\r\nwiki\r\n"
               "6;x=y\r\npedia \r\nE\r\nin \r\n\r\nchunks.\r\n"
               "0\r\nTrailer: x\r\n\r\nXX",
               piece);
        REQUIRE(t.r.done);
        REQUIRE(t.r.content == HTTP_CONTENT_OTHER);
        REQUIRE(t.body == "wikipedia in \r\n\r\nchunks.");
    }
    SECTION("Cut off")
    {
        t.feed("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhel", piece);
        httpReply_end(&t.r);
        REQUIRE(t.r.done == false);
    }
    SECTION("Elsewhere")
    {
        t.feed("HTTP/1.1 302 Found\r\nLocation: /there \r\n"
               "Content-Length: 0\r\n\r\n",
               piece);
        REQUIRE(t.r.done);
        REQUIRE(std::string(t.r.location) == "/there");
    }
    SECTION("Not HTTP")
    {
        const char *bad = GENERATE("SSH-2.0-x\r\n", "HTTP/1.1 xx\r\n",
                                   "HTTP/1.1 200 OK\r\nContent-Length: -1\r\n",
                                   "HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip"
                                   "\r\n",
                                   "HTTP/1.1 200 OK\r\nTransfer-Encoding: "
                                   "chunked\r\n\r\nxyz\r\n",
                                   "HTTP/1.1 200 OK\r\nTransfer-Encoding: "
                                   "chunked\r\n\r\n1\r\nabc\r\n");
        t.feed(bad, piece);
        REQUIRE(t.r.broken);
    }
}

TEST_CASE("HTTP challenges", "[http_client]")
{
    Reader t;
    const std::string start = "HTTP/1.1 401 Unauthorized\r\n";
    const std::string good = "WWW-Authenticate: Digest realm=\"a b\", "
                             "qop=\"auth, auth-int\", algorithm=SHA-256, "
                             "nonce=\"xyz\", opaque=\"o\", stale=true\r\n";

    SECTION("SHA-256 among others")
    {
        t.feed(start + "WWW-Authenticate: Basic realm=\"x\"\r\n" + good
                   + "WWW-Authenticate: Digest realm=\"x\", qop=\"auth\", "
                     "algorithm=MD5, nonce=\"n\"\r\n\r\n",
               9);
        REQUIRE(t.r.challenge.scheme == HTTP_SCHEME_DIGEST);
        REQUIRE(std::string(t.r.challenge.realm) == "a b");
        REQUIRE(std::string(t.r.challenge.nonce) == "xyz");
        REQUIRE(std::string(t.r.challenge.opaque) == "o");
        REQUIRE(t.r.challenge.stale);
    }
    SECTION("Those not taken")
    {
        const std::string bad = GENERATE(
            as<std::string>{}, "Basic realm=\"x\"", "Bearer",
            "Digest realm=\"x\", nonce=\"n\", qop=\"auth\"",
            "Digest realm=\"x\", nonce=\"n\", algorithm=SHA-256",
            "Digest realm=\"x\", qop=\"auth\", algorithm=SHA-256",
            "Digest realm=\"x\", nonce=\"n\", qop=\"auth\", algorithm=MD5",
            "Digest nonce=\"" + std::string(80, 'n')
                + "\", qop=\"auth\", algorithm=SHA-256");
        t.feed(start + "WWW-Authenticate: " + bad + "\r\n\r\n", 9);
        REQUIRE(t.r.challenge.scheme == HTTP_SCHEME_OTHER);
    }
    SECTION("A CR inside does not get out again")
    {
        t.feed(start
                   + "WWW-Authenticate: Digest realm=\"a\rb\", qop=\"auth\", "
                     "algorithm=SHA-256, nonce=\"n\"\r\n\r\n",
               9);
        REQUIRE(std::string(t.r.challenge.realm) == "a b");
    }
}

TEST_CASE("HTTP requests", "[http_client]")
{
    char out[800];
    const uint32_t random[4] = { 1, 2, 3, 4 };

    size_t len = httpClient_request(out, sizeof(out), "http://a.b:81/c?d=e",
                                    nullptr, nullptr, nullptr, random);
    REQUIRE(std::string(out, len)
            == "GET /c?d=e HTTP/1.1\r\nHost: a.b:81\r\nUser-Agent: OpenRTX\r\n"
               "Accept: text/*\r\nConnection: close\r\n\r\n");
    len = httpClient_request(out, sizeof(out), "http://a/", "x=1", nullptr,
                             nullptr, random);
    const std::string post(out, len);
    REQUIRE(post.find("POST / HTTP/1.1\r\nHost: a\r\n") == 0);
    REQUIRE(post.find("Content-Length: 3\r\n\r\nx=1") == (post.size() - 24));

    REQUIRE(httpClient_request(out, 50, "http://a/", nullptr, nullptr, nullptr,
                               random)
            == 0);
    REQUIRE(httpClient_request(out, sizeof(out), "file:/x", nullptr, nullptr,
                               nullptr, random)
            == 0);
}

TEST_CASE("HTTP credentials are what the server takes", "[http_client]")
{
    char out[800];
    struct httpAuth auth;
    struct httpLogin login = {};
    struct httpChallenge c = {};
    const uint32_t random[4] = { 1, 2, 3, 4 };

    httpAuth_init(&auth, []() { return (uint32_t)5; });
    httpAuth_nonce(&auth, 100, c.nonce);
    strcpy(c.realm, HTTP_REALM);
    strcpy(login.user, "radio");
    strcpy(login.password, "secret");

    const auto check = [&]() {
        const size_t len = httpClient_request(out, sizeof(out), "http://a/x?y",
                                              nullptr, &login, &c, random);
        const std::string text(out, len);
        const size_t start = text.find("Authorization: ") + 15;
        std::string value = text.substr(start, text.find('\r', start) - start);
        return httpAuth_check(&auth, "secret", "GET", "/x?y", &value[0], 200);
    };
    REQUIRE(check() == HTTP_AUTH_OK);
    // The same nonce again, counted
    REQUIRE(check() == HTTP_AUTH_OK);
    REQUIRE(c.count == 2);
    strcpy(login.password, "Secret");
    REQUIRE(check() == HTTP_AUTH_WRONG);
}

TEST_CASE("HTTP replies of nonsense", "[http_client]")
{
    static const char *const words[] = {
        "HTTP/1.1 200 OK",
        "\r\n",
        "\r\n\r\n",
        "Content-Length: ",
        "12",
        "Transfer-Encoding: chunked",
        "WWW-Authenticate: Digest ",
        "nonce=\"",
        "a=",
        "\"",
        ",",
        "Location: ",
        "FFFFFFFFFFFFFFFF",
        "7",
        ";",
        "\n",
        "\x01",
        "HTTP/1.1 100 C\r\n\r\n",
        "algorithm=SHA-256,qop=\"auth\",",
    };

    srand(2);
    for (int i = 0; i < 100000; i++) {
        Reader t;
        std::string text = (i % 4) ? "HTTP/1.1 401 X\r\n" : "";
        for (int k = rand() % 40; k > 0; k--)
            text += words[rand() % (sizeof(words) / sizeof(*words))];
        t.feed(text, 1 + (rand() % 99));
        REQUIRE(t.body.size() <= text.size());
    }
}
