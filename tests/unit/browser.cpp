/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "core/browser.h"
#include "core/net_board.h"

#include "far_station.hpp"

struct Browser {
    FarStation far;
    const bool air;

    Browser(const bool byAir, const uint32_t loss)
        : far(byAir, loss), air(byAir)
    {
        REQUIRE(browser_open(byAir ? NET_LINK_AIR : NET_LINK_USB) == 0);
    }

    ~Browser()
    {
        browser_close();
    }

    struct browserView view() const
    {
        struct browserView v;
        browser_view(&v);
        return v;
    }

    /// Wait for the page; its state.
    uint8_t load()
    {
        far.until(
            [&]() {
                browser_poll(AirChannel::now);
                return view().state != BROWSER_LOADING;
            },
            3600000);
        UNSCOPED_INFO("status " << view().status << " note " << note()
                                << " text " << text());
        return view().state;
    }

    std::string note() const
    {
        return (view().note != nullptr) ? view().note : "";
    }

    std::string text() const
    {
        return view().page->text;
    }

    /// The far station's own name: the server here has the ID of this one.
    std::string site() const
    {
        return air ? "2308094" : "10.184.55.253";
    }

    /// The item of this kind whose name is this.
    uint8_t item(const uint8_t kind, const std::string &name) const
    {
        const struct htmlText *p = view().page;
        for (uint8_t i = 0; i < p->itemCount; i++) {
            if ((p->items[i].kind == kind)
                && (name == (p->store + p->items[i].name)))
                return i;
        }
        FAIL("No item " << name);
        return 0;
    }
};

/// A reply of the test's web server.
static std::string page(const std::string &html,
                        const std::string &status = "200 OK",
                        const std::string &headers = "")
{
    return "HTTP/1.1 " + status + "\r\nContent-Type: text/html\r\n" + headers
         + "\r\n" + html;
}

/*
 * The web server of the firmware wants its own address as the host: at the
 * far station that is another one than here.
 */
static void acceptHost(struct httpServer &http, const bool air)
{
    http.ip = air ? NETCARD_IP(FarStation::ID) : netAddress_pc();
}

TEST_CASE("The browser reads another radio's pages", "[browser]")
{
    const bool air = GENERATE(false, true);
    const uint32_t loss = GENERATE(0, 10);
    CAPTURE(air, loss);
    Browser b(air, loss);
    acceptHost(b.far.http, air);

    browser_go((b.site() + "/radio/").c_str());
    REQUIRE(b.load() == BROWSER_SHOWN);
    INFO(b.text());
    REQUIRE(b.view().status == 200);
    REQUIRE(b.text().find("OpenRTX") != std::string::npos);
    REQUIRE(b.view().page->next == 0);
    REQUIRE(b.view().canGoBack == false);
    // As the other radio wrote it
    if (loss == 0)
        REQUIRE(b.far.packets < 20);
}

TEST_CASE("The browser logs in and sends a form", "[browser]")
{
    const bool air = GENERATE(false, true);
    CAPTURE(air);
    Browser b(air, 0);
    acceptHost(b.far.http, air);
    strcpy(state.settings.netPassword, "password");
    state.settings.netServices = NET_SERVICES_WEB;
    state.settings.netChange = 1;
    state.settings.netAirChange = 1;
    state.settings.netWrite = NET_WRITE_PASSWORD;
    state.settings.netAirWrite = NET_WRITE_PASSWORD;
    state.settings.netPages = UINT32_MAX;

    browser_go((b.site() + "/radio/board").c_str());
    REQUIRE(b.load() == BROWSER_LOGIN);
    REQUIRE(b.note() == "");
    browser_login("radio", "passwort");
    REQUIRE(b.load() == BROWSER_LOGIN);
    REQUIRE(b.note() == "Wrong password");
    browser_login("radio", "password");
    REQUIRE(b.load() == BROWSER_SHOWN);
    INFO(b.text());
    REQUIRE(b.view().status == 200);

    strcpy(browser_field(b.item(HTML_FIELD, "name")), "me");
    strcpy(browser_field(b.item(HTML_FIELD, "text")), "a <b> & c");
    browser_follow(b.item(HTML_FIELD, "text"));
    REQUIRE(b.load() == BROWSER_SHOWN);
    REQUIRE(b.view().status == 200);
    REQUIRE(b.text().find("a <b> & c") != std::string::npos);
}

TEST_CASE("The browser follows links and goes back", "[browser]")
{
    Browser b(false, 0);
    std::vector<std::string> asked;
    b.far.web = [&](const std::string &request) {
        const std::string path = request.substr(0, request.find(" HTTP"));
        asked.push_back(path);
        if (path == "GET /a/")
            return page("<a href=\"../b?x=1#y\">B</a><a href=https://s/>S</a>"
                        "<a href=file:/sys/x>F</a>"
                        "<form action=/find><input name=q></form>");
        if (path == "GET /b?x=1")
            return page("there");
        if (path == "GET /find?q=a%20b")
            return page("found");
        if (path == "GET /moved")
            return page("", "302 Found", "Location: /a/\r\n");
        if (path == "GET /circle")
            return page("", "301 Moved", "Location: circle\r\n");
        if (path == "GET /basic")
            return page("", "401 No",
                        "WWW-Authenticate: Basic realm=\"x\"\r\n");
        if (path == "GET /stale")
            return page("", "401 No",
                        "WWW-Authenticate: Digest realm=\"x\", nonce=\"1\", "
                        "qop=\"auth\", algorithm=SHA-256, stale=true\r\n");
        if (path == "GET /picture")
            return std::string("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\n"
                               "\r\nxyz");
        if (path == "GET /short")
            return page("abc", "200 OK", "Content-Length: 10\r\n");
        if (path == "GET /ssh")
            return std::string("SSH-2.0-x\r\n");
        return page("nothing", "404 Not Found");
    };
    const auto go = [&](const std::string &path) {
        browser_go(("10.184.55.253" + path).c_str());
        return b.load();
    };

    REQUIRE(go("/a/") == BROWSER_SHOWN);
    SECTION("A link and back")
    {
        browser_follow(0);
        REQUIRE(b.load() == BROWSER_SHOWN);
        REQUIRE(b.text() == "there");
        REQUIRE(b.view().canGoBack);
        browser_back();
        REQUIRE(b.load() == BROWSER_SHOWN);
        REQUIRE(asked.back() == "GET /a/");
        REQUIRE(b.view().canGoBack == false);
    }
    SECTION("Links that lead nowhere: nothing is sent")
    {
        browser_follow(1);
        REQUIRE(b.note() == "Only http://");
        browser_follow(2);
        REQUIRE(b.note() == "Not from here");
        browser_follow(9);
        REQUIRE(b.view().state == BROWSER_SHOWN);
        REQUIRE(asked.size() == 1);
    }
    SECTION("A form")
    {
        strcpy(browser_field(3), "a b");
        browser_follow(3);
        REQUIRE(b.load() == BROWSER_SHOWN);
        REQUIRE(b.text() == "found");
        REQUIRE(browser_field(3) == nullptr);
    }
    SECTION("Moved")
    {
        REQUIRE(go("/moved") == BROWSER_SHOWN);
        REQUIRE(std::string(b.view().url) == "http://10.184.55.253/a/");
        const size_t before = asked.size();
        REQUIRE(go("/circle") == BROWSER_FAILED);
        REQUIRE(asked.size() == before + 4);
    }
    SECTION("What cannot be shown")
    {
        REQUIRE(go("/basic") == BROWSER_FAILED);
        REQUIRE(b.note() == "Password not safe");
        REQUIRE(go("/picture") == BROWSER_FAILED);
        REQUIRE(b.note() == "Not a text");
        REQUIRE(go("/ssh") == BROWSER_FAILED);
        REQUIRE(b.note() == "Not a web server");
        REQUIRE(go("/short") == BROWSER_SHOWN);
        REQUIRE(b.note() == "Cut off");
        REQUIRE(go("/none") == BROWSER_SHOWN);
        REQUIRE(b.view().status == 404);
        REQUIRE(b.text() == "nothing");
        REQUIRE(go(":99/") == BROWSER_FAILED);
        REQUIRE(b.note() == "Refused");
        browser_go("https://x");
        REQUIRE(b.note() == "Only http://");
    }
    SECTION("A server for which every password is too old")
    {
        const size_t before = asked.size();
        REQUIRE(go("/stale") == BROWSER_LOGIN);
        browser_login("radio", "password");
        REQUIRE(b.load() == BROWSER_FAILED);
        REQUIRE(asked.size() == before + 5);
    }
    SECTION("The user stops it")
    {
        browser_go("10.184.55.253/a/");
        browser_stop();
        REQUIRE(b.view().state == BROWSER_FAILED);
        const uint32_t before = b.far.packets;
        b.far.run(60000);
        REQUIRE(asked.size() == 1);
        REQUIRE(b.far.packets == before);
    }
}

TEST_CASE("The browser shows a long page in parts", "[browser]")
{
    Browser b(true, 0);
    std::string html;
    for (int i = 0; i < 400; i++)
        html += "Line " + std::to_string(i) + "<br>";
    int asked = 0;
    b.far.web = [&](const std::string &) {
        asked++;
        return page(html);
    };

    browser_go("2308094");
    REQUIRE(b.load() == BROWSER_SHOWN);
    REQUIRE(b.text().find("Line 0\n") == 0);
    REQUIRE(b.view().page->next > 0);
    // Not the whole page was transmitted for it
    REQUIRE(b.view().bytes < 4000);
    b.far.run(120000);
    const uint32_t sent = b.far.channel.sent;
    b.far.run(600000);
    REQUIRE(b.far.channel.sent == sent);

    browser_again(true);
    REQUIRE(b.load() == BROWSER_SHOWN);
    REQUIRE(b.text().find("Line 2") == 0);
    REQUIRE(asked == 2);
}

TEST_CASE("The browser gives up on a reply without an end", "[browser]")
{
    Browser b(false, 0);
    std::string reply = "HTTP/1.1 200 OK\r\n";

    SECTION("a head that goes on")
    {
        while (reply.size() < 200000)
            reply += "X-Header: value\r\n";
        b.far.web = [&](const std::string &) {
            return reply;
        };
        browser_go(b.site().c_str());
        REQUIRE(b.load() == BROWSER_FAILED);
        REQUIRE(b.note() == "Not a web server");
        REQUIRE(b.view().bytes < 20000);
    }
    SECTION("a head that comes a few bytes at a time")
    {
        while (reply.size() < 8000)
            reply += "X-Header: value\r\n";
        b.far.dripMs = 5000;
        b.far.web = [&](const std::string &) {
            return reply;
        };
        browser_go(b.site().c_str());
        REQUIRE(b.load() == BROWSER_FAILED);
        REQUIRE(b.view().bytes < 3000);
    }
    SECTION("a page that does")
    {
        std::string html = "Some text. ";
        while (html.size() < 8000)
            html += "<b></b>";
        reply = page(html);
        b.far.dripMs = 5000;
        b.far.web = [&](const std::string &) {
            return reply;
        };
        browser_go(b.site().c_str());
        REQUIRE(b.load() == BROWSER_SHOWN);
        REQUIRE(b.note() == "Cut off");
        REQUIRE(b.text().find("Some text.") == 0);
    }
}

TEST_CASE("The browser shows files, but not the secret ones", "[browser]")
{
    Browser b(true, 0);
    const auto write = [](const char *path, const std::string &text) {
        struct fsFile *file;
        REQUIRE(fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC)
                == 0);
        REQUIRE(fs_write(file, text.data(), text.size()) == (int)text.size());
        fs_close(file);
    };

    fs_mkdir("/www");
    fs_mkdir("/sys");
    write("/www/a.html", "<h1>Hi</h1><a href=b.txt>b</a>");
    write("/www/b.txt", "<plain>\n");
    write("/sys/x.txt", "secret");
    browser_go("file:/www/a.html");
    REQUIRE(b.load() == BROWSER_SHOWN);
    REQUIRE(b.text()
            == "\x01Hi\n\n\x80"
               "b\x02");
    browser_follow(0);
    REQUIRE(b.load() == BROWSER_SHOWN);
    REQUIRE(b.text() == "<plain>\n");
    for (const char *path :
         { "file:/sys/x.txt", "file:/www/../sys/x.txt", "file:/none" }) {
        browser_go(path);
        REQUIRE(b.load() == BROWSER_FAILED);
        REQUIRE(b.note() == "No such file");
    }
    REQUIRE(b.far.channel.sent == 0);
}

TEST_CASE("Bookmarks", "[browser]")
{
    FarStation far(false, 0); // Its volume
    char url[URL_SIZE];
    char name[BOOKMARK_NAME_SIZE];

    fs_remove(BOOKMARKS_FILE);
    REQUIRE(bookmarks_get(0, url, name) == false);
    REQUIRE(bookmarks_remove(0) == -ENOENT);
    REQUIRE(bookmarks_add("http://a/", "The A page") == 0);
    REQUIRE(bookmarks_add("http://b/", "") == 0);
    REQUIRE(bookmarks_get(0, url, name));
    REQUIRE(std::string(url) == "http://a/");
    REQUIRE(std::string(name) == "The A page");
    REQUIRE(bookmarks_get(1, url, name));
    REQUIRE(std::string(name) == "http://b/");
    REQUIRE(bookmarks_get(2, url, name) == false);

    REQUIRE(bookmarks_remove(0) == 0);
    REQUIRE(bookmarks_get(0, url, name));
    REQUIRE(std::string(url) == "http://b/");
    int added = 0;
    while ((added < 100) && (bookmarks_add("http://c/", "c") == 0))
        added++;
    REQUIRE(added == (BOOKMARKS_MAX - 1));

    // Typed by hand on a PC
    struct fsFile *file;
    const std::string text = "# mine\r\n\r\n  x.org   X\xC4\x8D \r\ny.org";
    REQUIRE(fs_open(&file, BOOKMARKS_FILE, FS_O_WRITE | FS_O_TRUNC) == 0);
    fs_write(file, text.data(), text.size());
    fs_close(file);
    REQUIRE(bookmarks_get(0, url, name));
    REQUIRE(std::string(url) == "x.org");
    REQUIRE(std::string(name) == "X?? ");
    REQUIRE(bookmarks_add("z", "Z") == 0);
    REQUIRE(bookmarks_get(2, url, name));
    REQUIRE(std::string(url) == "z");
    fs_remove(BOOKMARKS_FILE);
}
