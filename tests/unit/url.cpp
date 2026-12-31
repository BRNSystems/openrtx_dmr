/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/url.h"

static std::string resolve(const char *base, const std::string &ref)
{
    char out[URL_SIZE];
    const int ret = url_resolve(out, base, ref.c_str());
    return (ret == 0) ? out : std::to_string(ret);
}

static std::string error(const int code)
{
    return std::to_string(-code);
}

TEST_CASE("Typed addresses", "[url]")
{
    const auto typed = [](const std::string &text) {
        return resolve(nullptr, text);
    };

    REQUIRE(typed("example.org") == "http://example.org/");
    REQUIRE(typed("Example.ORG/A/b?C#d") == "http://example.org/A/b?C");
    REQUIRE(typed("example.org?x") == "http://example.org/?x");
    REQUIRE(typed("example.org:8080") == "http://example.org:8080/");
    REQUIRE(typed("example.org:80/x") == "http://example.org/x");
    REQUIRE(typed("HTTP://10.184.255.253/radio/")
            == "http://10.184.255.253/radio/");
    REQUIRE(typed("2308094/radio/") == "http://2308094/radio/");
    REQUIRE(typed("a/../../b/./c/..") == "http://a/b/");
    REQUIRE(typed("a/b\r\nHost: x") == "http://a/b%0D%0AHost:%20x");
    REQUIRE(typed("a/\xC4\x8D") == "http://a/%C4%8D");
    REQUIRE(typed("file:/www/a.html") == "file:/www/a.html");
    REQUIRE(typed("file:///www/../../a") == "file:/a");

    REQUIRE(typed("https://example.org/") == error(EPROTONOSUPPORT));
    REQUIRE(typed("mailto:x@y") == error(EPROTONOSUPPORT));
    for (const char *bad : { "", "/x", "http:///x", "a:0", "a:70000", "a:x",
                             "a b/", "u@a/", "a:123456", "[::1]/" }) {
        INFO(bad);
        REQUIRE(typed(bad).substr(0, 1) == "-");
    }
    REQUIRE(typed(std::string(64, 'a')) == error(EINVAL));
    REQUIRE(typed("a/" + std::string(150, 'x')).size() == 159);
    REQUIRE(typed("a/" + std::string(151, 'x')) == error(ENAMETOOLONG));
}

TEST_CASE("Links", "[url]")
{
    // RFC 3986, 5.4, those that apply to http, without the ";" segments
    static const char base[] = "http://a/b/c/d?q";
    static const char *const links[][2] = {
        { "g", "http://a/b/c/g" },
        { "./g", "http://a/b/c/g" },
        { "g/", "http://a/b/c/g/" },
        { "/g", "http://a/g" },
        { "g//", "http://a/b/c/g//" },
        { "/g//h//", "http://a/g//h//" },
        { "/g/..//", "http://a//" },
        { "//g", "http://g/" },
        { "?y", "http://a/b/c/d?y" },
        { "g?y", "http://a/b/c/g?y" },
        { "#s", "http://a/b/c/d?q" },
        { "g#s", "http://a/b/c/g" },
        { "g?y#s", "http://a/b/c/g?y" },
        { "", "http://a/b/c/d?q" },
        { ".", "http://a/b/c/" },
        { "./", "http://a/b/c/" },
        { "..", "http://a/b/" },
        { "../", "http://a/b/" },
        { "../g", "http://a/b/g" },
        { "../..", "http://a/" },
        { "../../g", "http://a/g" },
        { "../../../g", "http://a/g" },
        { "/./g", "http://a/g" },
        { "/../g", "http://a/g" },
        { "g.", "http://a/b/c/g." },
        { "..g", "http://a/b/c/..g" },
        { "./../g", "http://a/b/g" },
        { "g/./h", "http://a/b/c/g/h" },
        { "g/../h", "http://a/b/c/h" },
        { "g?y/../x", "http://a/b/c/g?y/../x" },
        { "http://other:81/x", "http://other:81/x" },
    };

    for (const auto &link : links) {
        INFO(link[0]);
        REQUIRE(resolve(base, link[0]) == link[1]);
    }
    REQUIRE(resolve("file:/www/a.html", "b.html") == "file:/www/b.html");
    REQUIRE(resolve("file:/www/a.html", "file:/x") == "file:/x");
    // The network does not send the user to the radio's files
    REQUIRE(resolve(base, "file:/config/x") == error(EPERM));
    REQUIRE(resolve(base, "javascript:alert(1)") == error(EPROTONOSUPPORT));
}

TEST_CASE("Addresses taken apart", "[url]")
{
    char host[URL_HOST_SIZE];
    uint16_t port;

    REQUIRE(std::string(url_split("http://a.b:81/c?d", host, &port)) == "/c?d");
    REQUIRE(std::string(host) == "a.b");
    REQUIRE(port == 81);
    REQUIRE(std::string(url_split("http://a.b/", host, &port)) == "/");
    REQUIRE(port == 80);
    REQUIRE(url_split("file:/x", host, &port) == nullptr);
    REQUIRE(std::string(url_file("file:/x")) == "/x");
    REQUIRE(url_file("http://x/") == nullptr);
}

TEST_CASE("Nonsense gives clean addresses or none", "[url]")
{
    static const char alphabet[] = "ab/.:?#%@\r\n \xFF";
    char out[URL_SIZE];
    char host[URL_HOST_SIZE];
    uint16_t port;

    srand(5);
    for (int i = 0; i < 300000; i++) {
        std::string text;
        for (int k = rand() % 200; k > 0; k--)
            text += alphabet[rand() % (sizeof(alphabet) - 1)];
        text.insert(0, (rand() % 2) ? "http://a" : "");
        if (url_resolve(out, (rand() % 2) ? "http://a/b/c" : nullptr,
                        text.c_str())
            != 0)
            continue;
        REQUIRE(strspn(out, "abc/.:?%@htpfile0123456789ABCDEF") == strlen(out));
        REQUIRE(url_split(out, host, &port)[0] == '/');
    }
}
