/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "core/aprs_stations.h"
#include "core/base64.h"
#include "core/cps.h"
#include "core/fs.h"
#include "core/net_board.h"
#include "core/net_services.h"
#include "core/ook_rx.h"
#include "core/pocsag_rx.h"
#include "core/settings.h"
#include "core/sha256.h"
#include "core/sonde_rx.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"

#include "net_client.hpp"

static constexpr uint32_t ALL_PAGES = (1U << NET_PAGE_NUM) - 1;
static const std::string PASSWORD = "correct horse";

/*
 * The pages are read from the flash file system of the Linux target, in a
 * fresh directory, never the emulator's own state.
 */
static void openVolume()
{
    static bool opened = false;

    if (opened)
        return;
    char dir[] = "/tmp/http_server_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    nvm_init();
    if (fs_isMounted() == false) {
        fs_format();
        fs_mount();
    }
    REQUIRE(fs_isMounted());
    const std::string cps = std::string(dir) + "/test.rtxc";
    REQUIRE(cps_create(const_cast<char *>(cps.c_str())) == 0);
    REQUIRE(cps_open(const_cast<char *>(cps.c_str())) == 0);
    opened = true;
}

static void writeFile(const std::string &path, const std::string &data)
{
    struct fsFile *file;

    openVolume(); // the cases run in any order
    for (size_t i = 1; (i = path.find('/', i)) != std::string::npos; i++)
        fs_mkdir(path.substr(0, i).c_str());
    REQUIRE(fs_open(&file, path.c_str(),
                    FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(file, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(file) == 0);
}

struct Answer {
    int status = 0;
    std::string header;
    std::string body;
    bool complete = false;

    bool has(const std::string &text) const
    {
        return body.find(text) != std::string::npos;
    }
    std::string value(const std::string &name) const
    {
        const size_t at = header.find("\r\n" + name + ": ");
        if (at == std::string::npos)
            return "";
        const size_t from = at + name.size() + 4;
        return header.substr(from, header.find("\r\n", from) - from);
    }
};

static Answer parse(const NetClient &client)
{
    Answer a;
    const size_t end = client.received.find("\r\n\r\n");

    a.complete = client.closed && (client.reset == false);
    if (end == std::string::npos)
        return a;
    a.header = client.received.substr(0, end + 2);
    a.body = client.received.substr(end + 4);
    REQUIRE(a.header.substr(0, 9) == "HTTP/1.1 ");
    a.status = std::stoi(a.header.substr(9, 3));
    return a;
}

static Answer raw(const std::string &request, const size_t piece = 440)
{
    NetClient client(80);
    REQUIRE(client.connected);
    client.write(request, piece);
    client.wait(400000);
    if (client.reset == false)
        client.close();
    return parse(client);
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

/// A browser: it logs in when it is asked to.
struct Browser {
    std::string password;
    std::string host = "12.255.255.1";
    std::string more; ///< Header lines.
    std::string nonce;
    unsigned count = 0;

    std::string credentials(const std::string &method, const std::string &uri)
    {
        char nc[9];
        snprintf(nc, sizeof(nc), "%08x", ++count);
        return "Authorization: Digest username=\"u\", realm=\"OpenRTX\", "
               "nonce=\"" + nonce + "\", uri=\"" + uri
             + "\", algorithm=SHA-256, qop=auth, cnonce=\"c\", nc=" + nc
             + ", response=\""
             + hash(hash("u:OpenRTX:" + password) + ":" + nonce + ":" + nc
                    + ":c:auth:" + hash(method + ":" + uri))
             + "\"\r\n";
    }

    Answer send(const std::string &method, const std::string &uri,
                const std::string &form = "")
    {
        std::string request = method + " " + uri + " HTTP/1.1\r\nHost: " + host
                            + "\r\n" + more;
        if (nonce.empty() == false)
            request += credentials(method, uri);
        if (method == "POST")
            request += "Content-Length: " + std::to_string(form.size())
                     + "\r\n";
        return raw(request + "\r\n" + form);
    }

    Answer request(const std::string &method, const std::string &uri,
                   const std::string &form = "")
    {
        Answer a = send(method, uri, form);
        if ((a.status != 401) || password.empty())
            return a;
        const std::string challenge = a.value("WWW-Authenticate");
        nonce = challenge.substr(challenge.find("nonce=\"") + 7, 32);
        count = 0;
        return send(method, uri, form);
    }

    Answer get(const std::string &uri)
    {
        return request("GET", uri);
    }

    /// The token in the forms of a page.
    std::string token(const std::string &uri)
    {
        const Answer a = get(uri);
        const size_t at = a.body.find("name=\"t\" value=\"");
        REQUIRE(at != std::string::npos);
        return a.body.substr(at + 16, 16);
    }
};

/// The radio on the network, with these settings.
struct Radio {
    explicit Radio(const uint32_t pages = 0, const std::string &password = "",
                   const bool change = false)
    {
        openVolume();
        memset(&state.settings, 0, sizeof(state.settings));
        state.settings.netServices = NET_SERVICES_WEB;
        state.settings.netPages = pages & ((1U << NET_PAGE_APRS) - 1);
        state.settings.netPagesMore = pages >> NET_PAGE_APRS;
        state.settings.netWrite = NET_WRITE_PASSWORD;
        state.settings.netChange = change;
        strcpy(state.settings.netPassword, password.c_str());
        state.time = { 12, 34, 56, 4, 31, 12, 26 };
        memset(&state.channel, 0, sizeof(state.channel));
        state.channel.mode = OPMODE_FM;
        state.channel.rx_frequency = 433500000;
        state.channel.tx_frequency = 434100010;
        netServices_run(true, NetClient::clock());
    }
    ~Radio()
    {
        netServices_run(false, NetClient::clock());
    }
};

static const char *const privatePages[] = {
    "messages", "calls",    "log",      "contacts", "contacts.csv",
    "recordings/", "pictures/", "scripts/", "files/",   "config",
    "aprs",     "pager",    "sensors",  "satellites",
};

TEST_CASE("The bare status is there for everyone", "[http_server]")
{
    Radio radio;
    Browser b;

    for (const char *uri : { "/", "/radio/", "/radio/?n=5" }) {
        const Answer a = b.get(uri);
        REQUIRE(a.complete);
        REQUIRE(a.status == 200);
        REQUIRE(a.value("Content-Type") == "text/html; charset=utf-8");
        REQUIRE(a.value("Content-Security-Policy").find("default-src 'none'")
                == 0);
        REQUIRE(a.header.find("Access-Control") == std::string::npos);
        if (std::string(uri) == "/radio/?n=5")
            continue;
        REQUIRE(a.has("fm <b>433.50000</b> MHz, TX 434.10001"));
        REQUIRE(a.has("2026-12-31 12:34 UTC"));
        REQUIRE(a.has("/radio/status.json"));
        REQUIRE_FALSE(a.has("Battery"));
        REQUIRE_FALSE(a.has("osition"));
        REQUIRE_FALSE(a.has("/radio/messages"));
        REQUIRE_FALSE(a.has("/radio/login"));
    }

    const Answer json = b.get("/radio/status.json");
    REQUIRE(json.status == 200);
    REQUIRE(json.value("Content-Type") == "application/json");
    REQUIRE(json.body.find("{\"mode\":\"fm\",\"rx_hz\":433500000,") == 0);
    REQUIRE(json.body.substr(json.body.size() - 2) == "}\n");
    REQUIRE_FALSE(json.has("battery"));
}

TEST_CASE("What is not allowed is not there", "[http_server]")
{
    for (const std::string &password : { std::string(), PASSWORD }) {
        Radio radio(0, password, true);
        Browser b;
        const Answer missing = b.get("/radio/nothing");
        REQUIRE(missing.status == 404);
        for (const char *page : privatePages) {
            const Answer a = b.get(std::string("/radio/") + page);
            REQUIRE(a.header == missing.header);
            REQUIRE(a.body == missing.body);
        }
        for (const char *page : { "channels", "board", "files/www/a.txt" })
            REQUIRE(b.get(std::string("/radio/") + page).status == 404);
        writeFile("/www/a.txt", "a");
        REQUIRE(b.get("/a.txt").status == 404);
    }
}

TEST_CASE("Private pages stay closed without a password", "[http_server]")
{
    Radio radio(ALL_PAGES);
    Browser b;

    for (const char *page : privatePages) {
        const Answer a = b.get(std::string("/radio/") + page);
        REQUIRE(a.status == 403);
        REQUIRE(a.has("Set a network password"));
    }
    REQUIRE(b.get("/radio/channels").status == 200);
    REQUIRE(b.get("/radio/board").status == 200);

    state.gps_data.fix_quality = 1;
    state.gps_data.fix_type = 3;
    state.gps_data.latitude = 49123456;
    const Answer a = b.get("/radio/");
    REQUIRE(a.has("Battery"));
    REQUIRE_FALSE(a.has("49.123456"));
    REQUIRE_FALSE(a.has("/radio/messages"));
    REQUIRE_FALSE(b.get("/radio/status.json").has("49.123456"));
}

TEST_CASE("With a password everything else asks for it", "[http_server]")
{
    Radio radio(ALL_PAGES, PASSWORD);
    Browser b;
    writeFile("/www/a.txt", "a");

    for (const char *page : privatePages)
        REQUIRE(b.get(std::string("/radio/") + page).status == 401);
    for (const char *uri : { "/radio/channels", "/radio/board", "/a.txt",
                             "/radio/chat", "/radio/chat.txt", "/radio/own",
                             "/radio/signal", "/radio/games", "/radio/about",
                             "/radio/login" })
        REQUIRE(b.get(uri).status == 401);
    REQUIRE(b.get("/radio/").status == 200);
    REQUIRE(b.get("/radio/").has("/radio/login"));
    REQUIRE_FALSE(b.get("/radio/").has("Battery"));

    b.password = PASSWORD;
    const Answer login = b.get("/radio/login");
    REQUIRE(login.status == 303);
    REQUIRE(login.value("Location") == "/radio/");
    for (const char *page : privatePages) {
        const Answer a = b.get(std::string("/radio/") + page);
        REQUIRE(a.status == ((strcmp(page, "contacts.csv") == 0) ? 404 : 200));
        REQUIRE(a.complete);
    }
    state.gps_data.fix_quality = 1;
    state.gps_data.fix_type = 3;
    state.gps_data.latitude = -49123456;
    REQUIRE(b.get("/radio/").has("-49.123456"));
    REQUIRE(b.get("/radio/").has("Battery"));
    REQUIRE(b.get("/radio/status.json").has("\"latitude\":-49.123456"));
    REQUIRE(b.get("/a.txt").body == "a");

    Browser wrong;
    wrong.password = "incorrect";
    REQUIRE(wrong.get("/radio/files/").status == 401);
    REQUIRE(wrong.get("/radio/").status == 401);
    REQUIRE(wrong.get("/radio/").status == 429);
    // Who is in stays in
    REQUIRE(b.get("/radio/files/").status == 200);
}

TEST_CASE("Only for the radio's own name", "[http_server]")
{
    Radio radio(ALL_PAGES);
    Browser b;

    b.host = "12.255.255.1:80";
    REQUIRE(b.get("/radio/").status == 200);
    for (const char *host : { "evil.example", "12.255.255.10", "",
                              "12.255.255.1:8080", "12.255.255.1.evil.org" }) {
        b.host = host;
        REQUIRE(b.get("/radio/").status == 421);
    }
    REQUIRE(raw("GET /radio/ HTTP/1.0\r\n\r\n").status == 421);
}

TEST_CASE("Requests in pieces, too long or senseless", "[http_server]")
{
    Radio radio;
    const std::string host = "Host: 12.255.255.1\r\n";

    for (const size_t piece : { 1, 7, 50 })
        REQUIRE(raw("GET /radio/ HTTP/1.1\r\n" + host + "\r\n", piece).status
                == 200);
    // Bare LF, and an empty line before
    REQUIRE(raw("\r\nGET /radio/ HTTP/1.1\nHost: 12.255.255.1\n\n").status
            == 200);

    const std::string longLine(3000, 'x');
    REQUIRE(raw("GET /radio/ HTTP/1.1\r\nCookie: " + longLine + "\r\n" + host
                + "\r\n").status
            == 200);
    REQUIRE(raw("GET /radio/ HTTP/1.1\r\n" + host + "Authorization: "
                + longLine + "\r\n\r\n").status
            == 431);
    REQUIRE(raw("GET /" + longLine + " HTTP/1.1\r\n" + host + "\r\n").status
            == 414);
    REQUIRE(raw("GET /" + std::string(192, 'x') + " HTTP/1.1\r\n" + host
                + "\r\n").status
            == 414);
    REQUIRE(raw("GET /" + std::string(191, 'x') + " HTTP/1.1\r\n" + host
                + "\r\n").status
            == 404);

    for (const char *line : { "GET", "GET /", "GET / SMTP/1.0", "GET  / HTTP/1.1",
                              "GET radio HTTP/1.1", "GET http://a/ HTTP/1.1",
                              "GET /%zz HTTP/1.1", "GET /%00 HTTP/1.1",
                              "GET /%0d%0aX:y HTTP/1.1" })
        REQUIRE(raw(line + ("\r\n" + host) + "\r\n").status == 400);
    REQUIRE(raw(std::string("GET /\0 HTTP/1.1\r\n", 17) + host + "\r\n").status
            == 400);
    REQUIRE(raw("GET / HTTP/1.1\r\n" + host + std::string("X: a\0b\r\n", 8)
                + "\r\n").status
            == 400);
    REQUIRE(raw("DELETE / HTTP/1.1\r\n" + host + "\r\n").status == 501);
    REQUIRE(raw("POST /radio/ HTTP/1.1\r\n" + host
                + "Transfer-Encoding: chunked\r\n\r\n").status
            == 501);
    REQUIRE(raw("POST /radio/ HTTP/1.1\r\n" + host
                + "Content-Length: 401\r\n\r\n").status
            == 413);
    REQUIRE(raw("POST /radio/ HTTP/1.1\r\n" + host
                + "Content-Length: -1\r\n\r\n").status
            == 400);
    REQUIRE(raw("POST /radio/ HTTP/1.1\r\n" + host + "\r\n").status == 405);
    REQUIRE(raw("POST / HTTP/1.1\r\n" + host + "\r\n").status == 405);

    const Answer head = raw("HEAD /radio/ HTTP/1.1\r\n" + host + "\r\n");
    REQUIRE(head.status == 200);
    REQUIRE(head.body == "");
}

TEST_CASE("A request that does not end is forgotten", "[http_server]")
{
    Radio radio;

    NetClient slow(80);
    slow.write("GET /radio/ HTTP/1.1\r\n");
    slow.wait(11000);
    REQUIRE(slow.received == "");
    NetClient half(80);
    half.write("GET /radio/ HTTP/1.1\r\n");
    half.close();
    half.wait(100);
    REQUIRE(half.received == "");
    REQUIRE(raw("GET / HTTP/1.1\r\nHost: 12.255.255.1\r\n\r\n").status == 200);
}

TEST_CASE("Files of the volume", "[http_server]")
{
    Radio radio(ALL_PAGES, PASSWORD);
    Browser b;
    b.password = PASSWORD;

    std::string data;
    for (int i = 0; i < 30000; i++)
        data += (char)(i * 31 >> 3);
    writeFile("/rec/a b&c.wav", data);
    writeFile("/rec/empty", "");
    writeFile("/config/settings.ini", "pin=1234");
    writeFile("/config/settings.ini.bak", "pin=1234");
    writeFile("/config/other.ini", "x");
    writeFile("/sys/settings.bin", "secret");
    writeFile("/scripts/one.rtx", "ECHO hello");
    writeFile("/scripts/log/one.log", "logged");

    Answer a = b.get("/radio/recordings/a%20b%26c.wav");
    REQUIRE(a.status == 200);
    REQUIRE(a.complete);
    REQUIRE(a.value("Content-Length") == "30000");
    REQUIRE(a.value("Content-Type") == "audio/wav");
    REQUIRE(a.value("Content-Disposition") == "attachment");
    REQUIRE(a.body == data);
    REQUIRE(b.get("/radio/files/rec/a%20b%26c.wav").body == data);
    a = b.get("/radio/recordings/empty");
    REQUIRE(a.status == 200);
    REQUIRE(a.value("Content-Length") == "0");
    REQUIRE(a.body == "");
    REQUIRE(b.request("HEAD", "/radio/recordings/a%20b%26c.wav")
                .value("Content-Length")
            == "30000");

    a = b.get("/radio/recordings/");
    REQUIRE(a.has("<a href=\"./a%20b%26c.wav\">a b&#38;c.wav</a><td>30000"));
    a = b.get("/radio/files/");
    REQUIRE(a.has("<a href=\"./rec/\">rec/</a>"));
    REQUIRE_FALSE(a.has("sys"));
    a = b.get("/radio/files/config/");
    REQUIRE(a.has("other.ini"));
    REQUIRE_FALSE(a.has("settings"));
    a = b.get("/radio/files/rec");
    REQUIRE(a.status == 303);
    REQUIRE(a.value("Location") == "./rec/");
    a = b.get("/radio/scripts/");
    REQUIRE(a.has("<a href=\"one.rtx\">one</a>"));
    REQUIRE(b.get("/radio/scripts/one.rtx").body == "ECHO hello");
    REQUIRE(b.get("/radio/scripts/log/").has("one.log"));
    REQUIRE(b.get("/radio/scripts/log/one.log").body == "logged");

    for (const char *uri :
         { "/radio/files/sys/settings.bin", "/radio/files/sys/",
           "/radio/files/sys", "/radio/files/config/settings.ini",
           "/radio/files/config/settings.ini.bak",
           "/radio/files//sys/settings.bin",
           "/radio/files/rec/../sys/settings.bin",
           "/radio/files/rec/%2e%2e/sys/settings.bin",
           "/radio/files/rec%2f..%2fsys%2fsettings.bin",
           "/radio/files/./sys/settings.bin", "/radio/recordings/../sys/settings.bin",
           "/radio/recordings/%2e%2e/config/settings.ini",
           "/radio/recordings/empty/", "/radio/files/none",
           "/../sys/settings.bin", "/%2e%2e/config/settings.ini",
           "/..%2fconfig/settings.ini" }) {
        INFO(uri);
        REQUIRE(b.get(uri).status == 404);
    }
}

TEST_CASE("A long list comes in pages", "[http_server]")
{
    Radio radio(1U << NET_PAGE_PICTURES, PASSWORD);
    Browser b;
    b.password = PASSWORD;

    for (int i = 100; i < 145; i++)
        writeFile("/sstv/" + std::to_string(i) + ".bmp", "x");
    std::string all;
    std::string uri = "/radio/pictures/";
    int pages = 0;
    while (uri.empty() == false) {
        const Answer a = b.get(uri);
        REQUIRE(a.status == 200);
        all += a.body;
        pages++;
        const size_t at = a.body.find("<a href=\"?n=");
        uri = "";
        if (at != std::string::npos)
            uri = "/radio/pictures/?n="
                + a.body.substr(at + 12, a.body.find('"', at + 12) - at - 12);
    }
    REQUIRE(pages == 3);
    for (int i = 100; i < 145; i++) {
        const std::string link = ">" + std::to_string(i) + ".bmp<";
        REQUIRE(all.find(link) != std::string::npos);
        REQUIRE(all.find(link) == all.rfind(link));
    }
}

TEST_CASE("The user's own pages", "[http_server]")
{
    Radio radio(1U << NET_PAGE_WWW);
    Browser b;

    fs_remove("/www/index.html");
    REQUIRE(b.get("/").has("433.50000"));
    writeFile("/www/index.html", "<h1>Mine</h1>");
    writeFile("/www/sub/index.html", "Sub");
    writeFile("/www/style.CSS", "b{}");
    writeFile("/www/data.xyz", "?");
    writeFile("/www/page.rtx", "ECHO secret");

    Answer a = b.get("/");
    REQUIRE(a.body == "<h1>Mine</h1>");
    REQUIRE(a.value("Content-Type") == "text/html; charset=utf-8");
    REQUIRE(a.value("Content-Disposition") == "");
    REQUIRE(b.get("/index.html?x=1").body == "<h1>Mine</h1>");
    REQUIRE(b.get("/sub/").body == "Sub");
    REQUIRE(b.get("/style.CSS").value("Content-Type")
            == "text/css; charset=utf-8");
    REQUIRE(b.get("/data.xyz").value("Content-Type")
            == "application/octet-stream");
    REQUIRE(b.get("/page.rtx").status == 404);
    REQUIRE(b.get("/none.html").status == 404);
    REQUIRE(b.get("/radio/").has("433.50000"));
}

TEST_CASE("The message board", "[http_server]")
{
    Radio radio(1U << NET_PAGE_BOARD, PASSWORD, true);
    Browser b;
    b.password = PASSWORD;
    fs_remove(NET_BOARD_FILE);
    NetClient::clock() += 1000000;

    const std::string token = b.token("/radio/board");
    const auto post = [&](const std::string &rest, const std::string &t) {
        NetClient::clock() += 10000;
        return b.request("POST", "/radio/board", "t=" + t + "&" + rest).status;
    };

    Answer a = b.request("POST", "/radio/board",
                         "t=" + token + "&name=%3Cb%3EA&text=Hello+%26+%22x%22");
    REQUIRE(a.status == 303);
    REQUIRE(a.value("Location") == "/radio/board");
    a = b.get("/radio/board");
    REQUIRE(a.has("<b>&#60;b&#62;A</b> 2026-12-31 12:34 "
                  "<i>owner</i><br>Hello &#38; &#34;x&#34;"));

    // Some at once, then too soon
    for (int i = 0; i < (NET_BOARD_AT_ONCE - 1); i++)
        REQUIRE(b.request("POST", "/radio/board",
                          "t=" + token + "&text=2").status
                == 303);
    REQUIRE(b.request("POST", "/radio/board", "t=" + token + "&text=2").status
            == 429);
    REQUIRE(post("text=", token) == 400);
    REQUIRE(post("name=a", token) == 400);
    REQUIRE(post("text=" + std::string(101, 'x'), token) == 400);
    REQUIRE(post("text=x", "0123456789abcdef") == 403);
    REQUIRE(post("text=x", "") == 403);

    for (const char *line :
         { "Origin: http://evil.example\r\n", "Origin: null\r\n",
           "Referer: http://12.255.255.1.evil.org/\r\n",
           "Origin: http://12.255.255.1\r\nReferer: http://evil/\r\n" }) {
        b.more = line;
        REQUIRE(post("text=x", token) == 403);
    }
    b.more = "Origin: http://12.255.255.1\r\n"
             "Referer: http://12.255.255.1/radio/board\r\n";
    for (int i = 0; i < NET_BOARD_NOTES; i++)
        REQUIRE(post("text=note" + std::to_string(i) + ".", token) == 303);
    b.more = "";
    a = b.get("/radio/board");
    REQUIRE_FALSE(a.has("Hello"));
    REQUIRE(a.has("note45."));
    REQUIRE(a.body.find("note63.") < a.body.find("note62."));
    struct fsInfo info;
    REQUIRE(fs_stat(NET_BOARD_FILE, &info) == 0);
    REQUIRE(info.size == NET_BOARD_NOTES * sizeof(struct netNote));

    // Delete one, and one that is not there
    const uint32_t newest = netBoard_newest();
    REQUIRE(a.has("name=\"d\" value=\"" + std::to_string(newest) + "\""));
    REQUIRE(post("d=" + std::to_string(newest), token) == 303);
    REQUIRE_FALSE(b.get("/radio/board").has("note63."));
    REQUIRE(b.get("/radio/board").has("note62."));
    REQUIRE(post("d=99999", token) == 400);

    // It has a setting of its own
    state.settings.netChange = 0;
    REQUIRE(post("text=x", token) == 303);
    state.settings.netWrite = NET_WRITE_OFF;
    REQUIRE(post("text=x", token) == 403);
    REQUIRE_FALSE(b.get("/radio/board").has("<form"));
    state.settings.netWrite = NET_WRITE_PASSWORD;
    state.settings.netPassword[0] = '\0';
    REQUIRE(post("text=x", token) == 403);
}

TEST_CASE("A board for everyone", "[http_server]")
{
    Radio radio(ALL_PAGES, PASSWORD, true);
    Browser owner;
    Browser guest;
    owner.password = PASSWORD;
    state.settings.netWrite = NET_WRITE_EVERYONE;
    NetClient::clock() += 1000000;
    REQUIRE(owner.get("/radio/board?l=1").has("name=\"t\""));
    REQUIRE(guest.get("/radio/board?l=1").status == 401);

    // Guests get this page and the chat, and no other one
    REQUIRE(guest.get("/radio/board").status == 200);
    REQUIRE(guest.get("/radio/chat").status == 200);
    for (const char *page : { "channels", "signal", "games", "messages" })
        REQUIRE(guest.get(std::string("/radio/") + page).status == 401);

    const std::string token = guest.token("/radio/board");
    const std::string right = owner.token("/radio/board");
    REQUIRE(token != right);
    REQUIRE(owner.token("/radio/config") == right);
    const auto post = [&](Browser &b, const std::string &form) {
        return b.request("POST", "/radio/board", form).status;
    };

    REQUIRE(post(guest, "text=none") == 403);
    REQUIRE(post(guest, "t=" + right + "&text=wrong") == 403);
    REQUIRE(post(owner, "t=" + token + "&text=wrong") == 403);
    guest.more = "Origin: http://evil.example\r\n";
    REQUIRE(post(guest, "t=" + token + "&text=evil") == 403);
    guest.more = "";
    REQUIRE(post(guest, "t=" + token + "&name=%E2%80%AEeve&text=%3Cscript%3E"
                            "alert(1)%3C/script%3E%C2%9B2J")
            == 303);
    const Answer a = guest.get("/radio/board");
    REQUIRE(a.has("<b>eve</b> 2026-12-31 12:34<br>&#60;script&#62;alert(1)"
                  "&#60;/script&#62;2J"));
    REQUIRE_FALSE(a.has("evil"));
    REQUIRE_FALSE(a.has("Delete"));

    // Neither deleting nor the configuration is for guests
    const std::string number = std::to_string(netBoard_newest());
    REQUIRE(post(guest, "t=" + token + "&d=" + number) == 403);
    REQUIRE(guest.request("POST", "/radio/config",
                          "t=" + token + "&c=freq&v=145.5").status
            == 401);
    REQUIRE(state.channel.rx_frequency == 433500000);
    REQUIRE(post(owner, "t=" + right + "&d=" + number) == 303);
    REQUIRE_FALSE(guest.get("/radio/board").has("eve"));

    for (int i = 0; i < (NET_BOARD_AT_ONCE - 1); i++)
        REQUIRE(post(guest, "t=" + token + "&text=x") == 303);
    REQUIRE(post(guest, "t=" + token + "&text=x") == 429);
    REQUIRE(post(owner, "t=" + right + "&text=still") == 303);
}

TEST_CASE("The chat room of the page", "[http_server]")
{
    Radio radio(1U << NET_PAGE_CHAT, PASSWORD);
    Browser b;
    REQUIRE(b.get("/radio/chat").status == 401);
    REQUIRE(b.get("/radio/chat.txt").status == 401);
    state.settings.netWrite = NET_WRITE_EVERYONE;

    Answer a = b.get("/radio/chat");
    REQUIRE(a.status == 200);
    REQUIRE(a.has("data-n=\"0\">Here: 0<"));
    REQUIRE(a.has("<form><input name=\"a\""));
    REQUIRE_FALSE(a.has("method=\"post\""));
    REQUIRE(b.get("/radio/chat?a=a%20b").has("<form><input name=\"a\""));
    a = b.get("/radio/chat?a=eva");
    REQUIRE(a.has("Here: 1 eva<"));
    const std::string token = b.token("/radio/chat?a=eva");
    const auto post = [&](const std::string &page, const std::string &text) {
        return b.request("POST", "/radio/" + page, "t=" + token + "&x=" + text);
    };

    a = post("chat?a=eva", "Hi+%3Cb%3E+all");
    REQUIRE(a.status == 303);
    REQUIRE(a.value("Location") == "/radio/chat?a=eva");
    // As the script sends it: raw
    a = post("chat.txt?a=petr&n=1", "Dobr\u00FD den<");
    REQUIRE(a.status == 303);
    REQUIRE(a.value("Location") == "/radio/chat.txt?a=petr&n=1");
    a = b.get("/radio/chat.txt?a=petr&n=1");
    REQUIRE(a.value("Content-Type") == "text/plain; charset=utf-8");
    REQUIRE(a.value("X-Content-Type-Options") == "nosniff");
    REQUIRE(a.body == "2 2 eva petr\n<petr> Dobr\u00FD den<\n");
    REQUIRE(b.get("/radio/chat.txt?n=2").body == "2 2 eva petr\n");
    // The radio was off meanwhile: all lines
    REQUIRE(b.get("/radio/chat.txt?n=77").body
            == "2 2 eva petr\n<eva> Hi <b> all\n<petr> Dobr\u00FD den<\n");
    a = b.get("/radio/chat");
    REQUIRE(a.has("<p>&#60;petr&#62; Dobr\u00FD den&#60;<p>&#60;eva&#62; Hi "
                  "&#60;b&#62; all</main><script>"));

    REQUIRE(post("chat?a=a%20b", "x").status == 400);
    REQUIRE(post("chat", "x").status == 400);
    REQUIRE(post("chat?a=eva", "").status == 400);
    REQUIRE(post("chat?a=eva", std::string(161, 'x')).status == 400);
    REQUIRE(post("chat?a=eva", "%0A").status == 400);
    REQUIRE(b.request("POST", "/radio/chat?a=eva", "x=x").status == 403);
    REQUIRE_FALSE(b.get("/radio/chat?a=eva\rX:y").has("\rX"));

    // A whole room of long lines, in blocks
    for (int i = 0; i < 6; i++) {
        NetClient::clock() += 2000;
        REQUIRE(post("chat?a=eva", std::string(130, '<') + std::to_string(i))
                    .status
                == 303);
    }
    a = b.get("/radio/chat");
    REQUIRE(a.complete);
    std::string escaped;
    for (int i = 0; i < 130; i++)
        escaped += "&#60;";
    REQUIRE(a.has(" " + escaped + "5<p>"));
    REQUIRE(a.has(" " + escaped + "0<p>"));

    int sent = 0;
    while (post("chat?a=eva", "x").status == 303)
        sent++;
    REQUIRE(sent <= 8);
    REQUIRE(post("chat?a=eva", "x").status == 429);

    state.settings.netWrite = NET_WRITE_OFF;
    b.password = PASSWORD;
    REQUIRE(b.get("/radio/chat?a=eva").has("Reading only"));
    REQUIRE(post("chat?a=eva", "x").status == 403);
}

TEST_CASE("Many people talk at once", "[http_server]")
{
    Radio radio(1U << NET_PAGE_CHAT);
    Browser b;
    state.settings.netWrite = NET_WRITE_EVERYONE;

    for (int i = 0; i < 40; i++)
        REQUIRE(b.get("/radio/chat.txt?a=guest" + std::to_string(i)).status
                == 200);
    const Answer a = b.get("/radio/chat.txt?n=0");
    REQUIRE(std::stoi(a.body.substr(2)) > 30);
    REQUIRE(a.has("guest15"));
    REQUIRE_FALSE(a.has("guest16"));
    REQUIRE(a.body.size() < 200);
}

/// The one script of a page.
static std::string scriptOf(const Answer &a)
{
    const size_t from = a.body.find("<script>");
    const size_t to = a.body.find("</script>");
    if ((from == std::string::npos) || (to == std::string::npos))
        return "";
    REQUIRE(a.body.find("<script", from + 1) == std::string::npos);
    return a.body.substr(from + 8, to - from - 8);
}

TEST_CASE("Only the script of the page may run", "[http_server]")
{
    Radio radio(ALL_PAGES, PASSWORD);
    Browser b;
    b.password = PASSWORD;

    for (const char *uri : { "/radio/", "/radio/chat", "/radio/games" }) {
        const Answer a = b.get(uri);
        const std::string script = scriptOf(a);
        REQUIRE(script.size() > 100);
        REQUIRE(script.find('<') == script.find("<n)")); // No tag in it

        struct sha256 ctx;
        uint8_t digest[SHA256_BYTES];
        char text[BASE64_SIZE(SHA256_BYTES)];
        sha256_init(&ctx);
        sha256_update(&ctx, script.data(), script.size());
        sha256_final(&ctx, digest);
        base64_encode(digest, sizeof(digest), text);
        REQUIRE(a.value("Content-Security-Policy")
                    .find(std::string("script-src 'sha256-") + text + "='; ")
                != std::string::npos);
    }
    for (const char *uri : { "/radio/board", "/radio/about", "/radio/config" }) {
        const Answer a = b.get(uri);
        REQUIRE(scriptOf(a).empty());
        REQUIRE(a.value("Content-Security-Policy").find("script-src")
                == std::string::npos);
    }

    // What the script loads again
    const Answer rows = b.get("/radio/?f=1");
    REQUIRE(rows.body.find("<p>fm <b>433.50000") == 0);
    REQUIRE_FALSE(rows.has("<script"));
    REQUIRE(b.get("/radio/sensors?f=1").body
            == "<table><tr><td>Nothing heard: this needs the mode OOK");
}

TEST_CASE("Pages of what was heard", "[http_server]")
{
    Radio radio(ALL_PAGES, PASSWORD);
    Browser b;
    b.password = PASSWORD;

    struct aprs_station station = {};
    strcpy(station.callsign, "OK1ABC-9");
    strcpy(station.comment, "<i>hi");
    station.heard = NetClient::clock() - 5000;
    station.latitude = 50000000;
    station.longitude = 14000000;
    station.hasPosition = true;
    aprsStations_heard(&station);
    state.gps_data.fix_quality = 1;
    state.gps_data.fix_type = 3;
    state.gps_data.latitude = 50000000;
    state.gps_data.longitude = 13000000;
    Answer a = b.get("/radio/aprs");
    REQUIRE(a.has("<td>OK1ABC-9<td>5 s ago<td>50.000000 14.000000<td>71."));
    REQUIRE(a.has(" km, 90&#176;<td>&#60;i&#62;hi"));
    // The distance tells where the radio is
    settings_setNetPage(&state.settings, NET_PAGE_POSITION, false);
    REQUIRE(b.get("/radio/aprs").has("14.000000<td><td>&#60;i"));

    REQUIRE(pocsagRx_init() == 0);
    struct pocsagPage page = {};
    page.ric = 1234567;
    page.function = 3;
    page.time = state.time;
    strcpy(page.text, "Call \"home\"");
    pocsagRx_logPage(&page, POCSAG_COPIES_ALL);
    REQUIRE(b.get("/radio/pager")
                .has("2026-12-31 12:34<td>1234567 <td>3 x1<td>Call &#34;home"));

    REQUIRE(b.get("/radio/sensors").has("needs the mode OOK"));
    REQUIRE(ookRx_open() == 0);
    struct ookMessage message = {};
    message.kind = OOK_KIND_NEXUS;
    message.flags = OOK_HAS_TEMPERATURE;
    message.temperature = -45;
    message.humidity = 60;
    ookRx_add(&message, NetClient::clock());
    REQUIRE(b.get("/radio/sensors").has("-4.5"));
    ookRx_close();

    REQUIRE(b.get("/radio/balloons").has("needs the mode SONDE"));
    REQUIRE(sondeRx_open() == 0);
    struct sondeData sonde = {};
    strcpy(sonde.serial, "T1234567");
    sonde.altitude = 12000;
    sondeRx_add(&sonde, NetClient::clock() - 130000);
    REQUIRE(b.get("/radio/balloons").has("<td>T1234567<td>2 min ago"));
    sondeRx_close();

    REQUIRE(b.get("/radio/warnings").has("None received"));
    REQUIRE(sms_history_default_init() == 0);
    struct sms_history_entry entry = {};
    for (int i = 0; i < 30; i++) {
        entry.transport = (i % 10) ? SMS_TRANSPORT_DMR : SMS_TRANSPORT_WEATHER;
        entry.text_length = snprintf(entry.text, sizeof(entry.text),
                                     "entry%d.", i);
        REQUIRE(sms_history_default_append(&entry) == 0);
    }
    a = b.get("/radio/warnings");
    REQUIRE(a.has("entry20."));
    REQUIRE(a.body.find("entry20.") < a.body.find("entry0."));
    REQUIRE_FALSE(a.has("entry1."));
    REQUIRE_FALSE(a.has("None"));
}

TEST_CASE("Signal, satellites, games and the radio itself", "[http_server]")
{
    Radio radio(ALL_PAGES, PASSWORD);
    Browser b;
    b.password = PASSWORD;

    Answer a = b.get("/radio/signal");
    REQUIRE(a.complete);
    REQUIRE(a.has("<svg "));
    for (int i = 0; i < 200; i++) {
        NetClient::clock() += 2000;
        netServices_run(NET_LINK_USB, NetClient::clock());
    }
    a = b.get("/radio/signal");
    // Two points a sample; the graph is whole
    REQUIRE(a.has("points=\"000,"));
    REQUIRE(a.has(" 238,"));
    REQUIRE(a.has("\"/></svg>"));

    REQUIRE(b.get("/radio/satellites").has("No files in /sat"));

    a = b.get("/radio/about");
    REQUIRE(a.has("OpenRTX "));
    REQUIRE(a.has("was opened "));

    REQUIRE(b.get("/radio/games").has("All visitors"));
    int tries = 0;
    int low = 1;
    int high = 100;
    while (true) {
        const int guess = (low + high) / 2;
        NetClient::clock() += 10;
        a = b.get("/radio/games?g=" + std::to_string(guess));
        tries++;
        if (a.has("is right"))
            break;
        REQUIRE(tries < 8);
        if (a.has("too small"))
            low = guess + 1;
        else
            high = guess - 1;
    }
    REQUIRE(a.has("after " + std::to_string(tries) + " tries"));
}

TEST_CASE("Next passes on the page", "[http_server]")
{
    writeFile("/sat/iss.txt",
              "ISS (ZARYA)\r\n"
              "1 25544U 98067A   26364.51782528  .00016717  00000-0  30375-3 0  9992\r\n"
              "2 25544  51.6416 247.4627 0006703 130.5360 325.0288 15.49815308    03\r\n");
    Radio radio(ALL_PAGES, PASSWORD);
    Browser b;
    b.password = PASSWORD;
    state.gps_data.fix_quality = 1;
    state.gps_data.fix_type = 3;
    state.gps_data.latitude = 50000000;
    state.gps_data.longitude = 14000000;

    b.get("/radio/satellites");
    for (int i = 0; i < 200; i++)
        netServices_run(NET_LINK_USB, NetClient::clock());
    const Answer a = b.get("/radio/satellites");
    INFO(a.body);
    REQUIRE(a.has("<tr><td>ISS (ZARYA)<td>"));
    REQUIRE_FALSE(a.has("Looking"));
    fs_remove("/sat/iss.txt");
}

TEST_CASE("The configuration page changes what it may", "[http_server]")
{
    Radio radio(1U << NET_PAGE_CONFIG, PASSWORD, true);
    Browser b;
    b.password = PASSWORD;

    const std::string token = b.token("/radio/config");
    const auto post = [&](const std::string &rest) {
        return b.request("POST", "/radio/config", "t=" + token + "&" + rest)
            .status;
    };

    const Answer page = b.get("/radio/config");
    REQUIRE(page.has("name=\"v\" value=\"433.50000\""));
    for (const char ch : page.body)
        REQUIRE(((ch >= ' ') && (ch <= '~')));
    for (const char *name : { "pin", "net_password", "net_change", "net_page",
                              "script_tx", "power",
                              "dual_vfo_b" })
        REQUIRE_FALSE(page.has(std::string("value=\"") + name));

    REQUIRE(post("c=freq&v=145.5&w=145.6") == 303);
    REQUIRE(state.channel.rx_frequency == 145500000);
    REQUIRE(state.channel.tx_frequency == 145600000);
    REQUIRE(post("c=freq&v=1") == 400);
    REQUIRE(post("c=mode&v=m17") == 303);
    REQUIRE(state.channel.mode == OPMODE_M17);
    REQUIRE(post("c=config&s=contrast&v=20") == 303);
    REQUIRE(state.settings.contrast == 20);
    REQUIRE(post("c=config&s=contrast&v=9999") == 400);

    for (const char *form :
         { "c=ptt&v=100", "c=power&v=5", "c=sms&v=1&w=x", "c=cw&v=x",
           "c=config&s=net_password&v=abcdef", "c=config&s=net_change&v=0",
           "c=config&s=script_tx&v=1" })
        REQUIRE(post(form) == 403);
    REQUIRE(post("c=") == 400);
    REQUIRE(post("c=nothing") == 400);
    REQUIRE(post("c=raw&v=99") >= 400);
    REQUIRE(std::string(state.settings.netPassword) == PASSWORD);
}

TEST_CASE("The password for reading reads and changes nothing", "[http_server]")
{
    Radio radio(ALL_PAGES, PASSWORD, true);
    strcpy(state.settings.netReadPassword, "only look");
    Browser b;
    b.password = "only look";

    for (const char *page : privatePages) {
        const Answer a = b.get(std::string("/radio/") + page);
        REQUIRE(a.status == ((strcmp(page, "contacts.csv") == 0) ? 404 : 200));
        REQUIRE_FALSE(a.has("only look"));
    }

    // Not even with the token of the owner's pages
    Browser owner;
    owner.password = PASSWORD;
    const std::string token = owner.token("/radio/config");
    REQUIRE(b.request("POST", "/radio/config",
                      "t=" + token + "&c=config&s=contrast&v=20")
                .status
            == 401);
    REQUIRE(b.request("POST", "/radio/board", "t=" + token + "&x=hello").status
            == 401);
    REQUIRE(state.settings.contrast == 0);
    REQUIRE_FALSE(b.get("/radio/config").has(token));

    // Without the full password it opens nothing
    state.settings.netPassword[0] = '\0';
    REQUIRE(b.get("/radio/config").status == 403);
}

static std::string encoded(const std::string &text)
{
    std::string out;
    char digits[4];

    for (const char ch : text) {
        if (ch == ' ') {
            out += '+';
        } else if (isalnum((unsigned char)ch)) {
            out += ch;
        } else {
            snprintf(digits, sizeof(digits), "%%%02X", (uint8_t)ch);
            out += digits;
        }
    }
    return out;
}

static std::string readFile(const std::string &path)
{
    struct fsFile *file;
    char data[100];
    std::string out;
    int len;

    if (fs_open(&file, path.c_str(), FS_O_READ) < 0)
        return "(none)";
    while ((len = fs_read(file, data, sizeof(data))) > 0)
        out.append(data, len);
    fs_close(file);
    return out;
}

/// What a browser sends for the text in an editor page.
static std::string editForm(const Answer &page, const std::string &text)
{
    const size_t t = page.body.find("name=\"t\" value=\"");
    const size_t s = page.body.find("name=\"s\" value=\"");
    REQUIRE(t != std::string::npos);
    REQUIRE(s != std::string::npos);
    const size_t from = s + 16;
    return "t=" + page.body.substr(t + 16, 16) + "&s="
         + page.body.substr(from, page.body.find('"', from) - from) + "&x="
         + encoded(text);
}

TEST_CASE("The editor changes text files", "[http_server]")
{
    Radio radio(1U << NET_PAGE_FILES, PASSWORD, true);
    state.settings.netEdit = 1;
    Browser b;
    b.password = PASSWORD;
    const std::string uri = "/radio/edit?p=/config/note.txt";

    writeFile("/config/note.txt", "a <b>\n\tc & \"d\"\n");
    writeFile("/config/bin", std::string("text\0x", 6));
    writeFile("/config/long", std::string(8001, 'x'));

    REQUIRE(b.get("/radio/files/config/")
                .has("<a href=\"/radio/edit?p=/config/note.txt\">edit</a>"));
    REQUIRE_FALSE(b.get("/radio/files/config/").has("p=/config/long"));
    REQUIRE(b.get("/radio/").has("/radio/edit\""));
    REQUIRE(b.get("/radio/edit").has("name=\"p\""));
    Answer page = b.get(uri);
    REQUIRE(page.status == 200);
    REQUIRE(page.has(">\na &#60;b&#62;\n\tc &#38; &#34;d&#34;\n</textarea>"));

    // The lines of a browser end with CR LF, those of the file do not
    Answer a = b.request("POST", uri, editForm(page, "one\r\ntwo + 50%\r\n"));
    REQUIRE(a.status == 303);
    REQUIRE(a.value("Location") == uri);
    REQUIRE(readFile("/config/note.txt") == "one\ntwo + 50%\n");
    REQUIRE(readFile("/config/edit.tmp") == "(none)");

    // Of the page from before it the text would undo what came meanwhile
    REQUIRE(b.request("POST", uri, editForm(page, "old")).status == 409);
    REQUIRE(readFile("/config/note.txt") == "one\ntwo + 50%\n");

    // A long one, over many segments, and back
    std::string text;
    while (text.size() < 7950)
        text += "Line " + std::to_string(text.size()) + " <&>\n";
    REQUIRE(b.request("POST", uri, editForm(b.get(uri), text)).status == 303);
    REQUIRE(readFile("/config/note.txt") == text);
    page = b.get(uri);
    REQUIRE(page.complete);
    REQUIRE(page.has("Line 7934"));
    // Too long as a file, then as a form
    REQUIRE(b.request("POST", uri, editForm(page, std::string(8001, 'x')))
                .status
            == 400);
    REQUIRE(b.request("POST", uri, editForm(page, std::string(16000, 'x')))
                .status
            == 413);
    REQUIRE(readFile("/config/note.txt") == text);

    // Empty, new, and what is no text
    REQUIRE(b.request("POST", uri, editForm(page, "")).status == 303);
    REQUIRE(readFile("/config/note.txt") == "");
    const std::string fresh = "/radio/edit?p=/config/new%20one.txt";
    REQUIRE(b.request("POST", fresh, editForm(b.get(fresh), "new")).status
            == 303);
    REQUIRE(readFile("/config/new one.txt") == "new");
    page = b.get(uri);
    REQUIRE(b.request("POST", uri, editForm(page, std::string("a\0b", 3)))
                .status
            == 400);
    REQUIRE(b.request("POST", uri, editForm(page, "a\x07\r")).status == 400);
    for (const char *path : { "/config/bin", "/config/long", "/config" })
        REQUIRE(b.get(std::string("/radio/edit?p=") + path).has("No text"));

    // The settings and keys are closed here too
    for (const char *path :
         { "/config/settings.ini", "/sys/settings.bin", "/keys/a", "/otp/a",
           "/config/../sys/a", "//sys/a", "/config/settings.ini/", "a" }) {
        INFO(path);
        const std::string closed = std::string("/radio/edit?p=") + path;
        const Answer form = b.get(closed);
        REQUIRE(form.has("closed"));
        REQUIRE_FALSE(form.has("textarea"));
        REQUIRE(b.request("POST", closed, editForm(page, "x")).status == 403);
    }

    // Each of the switches closes it, also for a form already open
    const std::string shortForm = editForm(page, "x");
    const std::string longForm = editForm(page, std::string(3000, 'x'));
    for (const std::string &form : { shortForm, longForm }) {
        state.settings.netEdit = 0;
        REQUIRE(b.get(uri).status == 404);
        REQUIRE(b.request("POST", uri, form).status == 404);
        REQUIRE_FALSE(b.get("/radio/files/config/").has("edit?"));
        REQUIRE_FALSE(b.get("/radio/").has("edit"));
        state.settings.netEdit = 1;
        state.settings.netChange = 0;
        REQUIRE(b.get(uri).has("Changes are off"));
        REQUIRE(b.request("POST", uri, form).status == 403);
        state.settings.netChange = 1;

        Browser stranger;
        REQUIRE(stranger.request("POST", uri, form).status == 401);
        stranger.more = "Origin: http://evil.example\r\n";
        stranger.password = PASSWORD;
        REQUIRE(stranger.request("POST", uri, form).status == 403);
    }
    std::string wrong = longForm;
    wrong[2] = (wrong[2] == '0') ? '1' : '0';
    REQUIRE(b.request("POST", uri, wrong).status == 403);
    REQUIRE(readFile("/config/note.txt") == "");

    // The password for reading reads the file, and no more
    strcpy(state.settings.netReadPassword, "only look");
    Browser reader;
    reader.password = "only look";
    REQUIRE_FALSE(reader.get(uri).has("textarea"));
    REQUIRE(reader.request("POST", uri, longForm).status == 401);

    // And it still works
    REQUIRE(b.request("POST", uri, longForm).status == 303);
    REQUIRE(readFile("/config/note.txt") == std::string(3000, 'x'));
}

/// A script of the volume from the examples of the repository.
static void copyExample(const std::string &name)
{
    std::ifstream in(std::string(EXAMPLES_DIR) + "/" + name);
    REQUIRE(in.good());
    writeFile("/www/" + name,
              std::string(std::istreambuf_iterator<char>(in), {}));
}

TEST_CASE("Pages written by scripts", "[http_server]")
{
    Radio radio(1U << NET_PAGE_RUN, PASSWORD, true);
    Browser b;
    b.password = PASSWORD;
    for (const char *name : { "now.rtx", "table.rtx", "tune.rtx" })
        copyExample(name);

    Answer a = b.get("/now.rtx");
    REQUIRE(a.status == 200);
    REQUIRE(a.complete);
    REQUIRE(a.value("Content-Type") == "text/html; charset=utf-8");
    REQUIRE(a.has("<h1>fm</h1><p>433500000 Hz, "));
    REQUIRE(a.has("volume"));

    a = b.get("/table.rtx?of=7");
    REQUIRE(a.has("value='7'"));
    REQUIRE(a.has("10 x 7 = 70 <br>"));
    a = b.get("/table.rtx?of=%22%3E%3Cb%3E%27%24n");
    REQUIRE(a.status == 200);
    REQUIRE(a.has("value='&#34;&#62;&#60;b&#62;&#39;$n'>"));
    REQUIRE(a.value("Content-Security-Policy").find("default-src 'self'; ")
            == 0);
    REQUIRE(b.get("/table.rtx").has("Give a number"));

    a = b.get("/tune.rtx?mhz=145.5");
    REQUIRE(a.has("No: access denied"));
    REQUIRE(state.channel.rx_frequency == 433500000);
    const std::string token = a.body.substr(a.body.find("name=t value=") + 13,
                                            16);
    a = b.request("POST", "/tune.rtx", "t=" + token + "&mhz=145.5");
    REQUIRE(a.has("Tuned to 145.5 MHz"));
    REQUIRE(state.channel.rx_frequency == 145500000);
    REQUIRE(b.request("POST", "/tune.rtx", "mhz=145.6").status == 403);
    state.settings.netChange = 0;
    REQUIRE(b.request("POST", "/tune.rtx", "t=" + token + "&mhz=145.6").status
            == 403);
    REQUIRE(state.channel.rx_frequency == 145500000);

    const Answer head = b.request("HEAD", "/now.rtx");
    REQUIRE(head.status == 200);
    REQUIRE(head.body == "");
}

TEST_CASE("Page scripts have limits", "[http_server]")
{
    Radio radio(1U << NET_PAGE_RUN, PASSWORD, true);
    Browser b;
    b.password = PASSWORD;
    state.settings.scriptTx = 1;
    state.settings.scriptTxLow = 1;
    state.settings.scriptTxHigh = 1000000000;

    // Nothing transmits, whatever the scripts of the radio may
    writeFile("/www/send.rtx", "TRY ptt 1\nECHO a:$error\n"
                               "TRY sms 1 x\nECHO b:$error\n"
                               "TRY cw x\nECHO c:$error\n"
                               "TRY config set script_tx=1\nECHO d:$error\n"
                               "TRY rec start\nECHO e:$error\n"
                               "LOG x\nNOTIFY y\nBEEP\npower 5000\n"
                               "ECHO not here\n");
    writeFile("/www/token.rtx", "ECHO $form.token");
    const std::string token = b.get("/token.rtx").body.substr(0, 16);
    Answer a = b.request("POST", "/send.rtx", "t=" + token);
    for (const char *line : { "a:", "b:", "c:", "d:", "e:" })
        REQUIRE(a.has(std::string(line) + "access denied\n"));
    REQUIRE(a.has("<p>Line 14: access denied"));
    REQUIRE_FALSE(a.has("not here"));

    writeFile("/www/ever.rtx", "SET a = 1\nWHILE ($a)\nSET a = 2\nEND\n");
    a = b.get("/ever.rtx");
    REQUIRE(a.status == 200);
    REQUIRE(a.has("The script takes too long"));
    writeFile("/www/handler.rtx", "ECHO x\nON message\nECHO y\nEND\n");
    REQUIRE(b.get("/handler.rtx").has("The script takes too long"));

    writeFile("/www/long.rtx", "LOOP\nECHO " + std::string(60, 'x')
                                   + "\nEND\n");
    a = b.get("/long.rtx");
    REQUIRE(a.has("The page is too long"));
    REQUIRE(a.body.size() < 17000);

    writeFile("/www/wrong.rtx", "ECHO a\nECHO $<b>\n");
    a = b.get("/wrong.rtx");
    REQUIRE(a.status == 500);
    REQUIRE(a.has("Line 2: "));

    writeFile("/www/wait.rtx", "ECHO a\nDELAY 1\nECHO b\n");
    REQUIRE(b.get("/wait.rtx").body == "a\nb\n");
}

TEST_CASE("One page script at a time", "[http_server]")
{
    Radio radio(1U << NET_PAGE_RUN, PASSWORD);
    Browser b;
    b.password = PASSWORD;
    writeFile("/www/wait.rtx", "ECHO a\nDELAY 5\nECHO b\n");
    REQUIRE(b.get("/wait.rtx").status == 200);

    {
        NetClient first(80);
        first.write("GET /wait.rtx HTTP/1.1\r\nHost: 12.255.255.1\r\n"
                    + b.credentials("GET", "/wait.rtx") + "\r\n");
        first.wait(100);
        REQUIRE_FALSE(first.closed);
        REQUIRE(b.get("/wait.rtx").status == 503);
        first.wait(10000);
        REQUIRE(parse(first).body == "a\nb\n");
        first.close();
    }
    REQUIRE(b.get("/wait.rtx").status == 200);
}

TEST_CASE("Page scripts are private, and only those of /www", "[http_server]")
{
    writeFile("/www/token.rtx", "ECHO x");
    writeFile("/scripts/one.rtx", "ECHO hello");
    Browser b;
    {
        Radio radio(1U << NET_PAGE_RUN);
        REQUIRE(b.get("/token.rtx").status == 403);
    }
    Radio radio(1U << NET_PAGE_RUN, PASSWORD);
    REQUIRE(b.get("/token.rtx").status == 401);
    b.password = PASSWORD;
    REQUIRE(b.get("/token.rtx").body == "x\n");
    for (const char *uri : { "/scripts/one.rtx", "/../scripts/one.rtx",
                             "/%2e%2e/scripts/one.rtx", "/none.rtx",
                             "/token.rtx/", "/radio/token.rtx" })
        REQUIRE(b.get(uri).status == 404);
}

TEST_CASE("Channels, whatever their names", "[http_server]")
{
    Radio radio(1U << NET_PAGE_CHANNELS);
    Browser b;

    channel_t channel;
    memset(&channel, 0, sizeof(channel));
    channel.mode = OPMODE_FM;
    strcpy(channel.name, "<script>alert(1)</script>");
    REQUIRE(cps_insertChannel(channel, 0) == 0);
    memset(channel.name, 'z', sizeof(channel.name));
    REQUIRE(cps_insertChannel(channel, 1) == 0);

    const Answer a = b.get("/radio/channels");
    REQUIRE(a.status == 200);
    REQUIRE_FALSE(a.has("<script"));
    REQUIRE(a.has("&#60;script&#62;alert(1)"));
    REQUIRE(a.has("<td>" + std::string(sizeof(channel.name), 'z') + "<td>"));
}
