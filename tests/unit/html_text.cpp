/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "core/html_text.h"

struct Page {
    std::unique_ptr<struct htmlText> h{ new struct htmlText };

    explicit Page(const std::string &html, const uint32_t from = 0,
                  const bool plain = false, const size_t piece = 5)
    {
        htmlText_init(h.get(), plain, from);
        for (size_t i = 0; i < html.size(); i += piece) {
            const std::string part = html.substr(i, piece);
            htmlText_read(h.get(), (const uint8_t *)part.data(), part.size());
        }
    }

    /// The text with {n: } around the items and # before headings.
    std::string text() const
    {
        std::string s;
        for (const char *p = h->text; *p != '\0'; p++) {
            if ((uint8_t)*p >= HTML_ITEM)
                s += "{" + std::to_string((uint8_t)*p - HTML_ITEM) + ":";
            else if (*p == HTML_ITEM_END)
                s += "}";
            else if (*p == HTML_HEADING)
                s += "#";
            else
                s += *p;
        }
        return s;
    }

    std::string stored(const int item, const bool value = false) const
    {
        const struct htmlItem &i = h->items[item];
        return h->store + (value ? i.value : i.name);
    }

    std::string submit(const uint8_t button) const
    {
        char out[200];
        const int ret = htmlText_submit(h.get(), button, out, sizeof(out));
        return (ret == 0) ? out : std::to_string(ret);
    }
};

static std::string shown(const std::string &html)
{
    const std::string once = Page(html, 0, false, 1).text();
    REQUIRE(Page(html, 0, false, 1000).text() == once);
    return once;
}

TEST_CASE("HTML as text", "[html_text]")
{
    REQUIRE(shown(" a  b\n c ") == "a b c");
    REQUIRE(shown("a<br>b<br/>c<div>d</div>e") == "a\nb\nc\nd\ne");
    REQUIRE(shown("<p>one</p><p>two</p>") == "one\n\ntwo");
    REQUIRE(shown("<!DOCTYPE html><html><h1>Big</h1>text") == "#Big\n\ntext");
    REQUIRE(shown("<ul><li>a</li><li>b</ul>c") == "- a\n- b\nc");
    REQUIRE(shown("<tr><td>a</td><td>b</td></tr><tr><td>c") == "a b\nc");
    REQUIRE(shown("x<pre>a  b\n  c</pre>d") == "x\n\na  b\n  c\n\nd");
    REQUIRE(shown("a<!-- <b>x</b> -- > - -->b") == "ab");
    REQUIRE(shown("a<script>if (a</b) '</scrip'</script >b") == "ab");
    REQUIRE(shown("a<STYLE x=y>p{}</style>b") == "ab");
    REQUIRE(shown("1 < 2 <3 a<b title='>'>c") == "1 < 2 <3 ac");
    REQUIRE(shown("a<img src=x alt=\"A &lt; B\">") == "a[A < B]");
    REQUIRE(shown("&lt;&amp;&#65;&#x42;&bogus;&nbsp;&copy;&a b&")
            == "<&AB&bogus; (c)&a b");
    REQUIRE(shown("&amp") == "");
    REQUIRE(shown("\xC5\x98\xC3\xADzen\xC3\xAD \xE2\x82\xAC \xE2\x80\x9Cx\xE2"
                  "\x80\x9D \xF0\x9F\x98\x80")
            == "Rizeni EUR \"x\" ?");
    // Latin-1, not UTF-8
    REQUIRE(shown("caf\xE9 ") == "caf");
    REQUIRE(shown("a\x01\x02\x7F\x1B[2J") == "a [2J");
    REQUIRE(std::string(Page("<title>My &amp; page</title>x").h->title)
            == "My &amp; page");
    REQUIRE(Page("<title>My</title>x").text() == "x");
    REQUIRE(Page("a <b>\r\n\r\n c\td", 0, true).text() == "a <b>\n\n c d");
}

TEST_CASE("HTML links", "[html_text]")
{
    const Page p("<p>Go <a class=x href=\"/a?b=1&amp;c=2\">there now</a>, "
                 "<a name=n>no</a> <a href=b><img src=c></a><a href='d e'>f"
                 "<iframe src=\"g\">");

    REQUIRE(p.text() == "Go {0:there now}, no {1:[link]}{2:f}{3:[frame]}");
    REQUIRE(p.stored(0) == "/a?b=1&c=2");
    REQUIRE(p.stored(1) == "b");
    REQUIRE(p.stored(2) == "d e");
    REQUIRE(p.stored(3) == "g");

    // One that would be cut goes nowhere
    const Page q("<a href=\"/" + std::string(200, 'x') + "\">y</a>z");
    REQUIRE(q.text() == "yz");
    REQUIRE(q.h->lost);
}

TEST_CASE("HTML forms", "[html_text]")
{
    Page p("<form action=/find><input name=q value='a b'>"
           "<input type=hidden name=t value=\"&quot;1&amp;\">"
           "<input type=checkbox name=c checked><input type=checkbox name=d>"
           "<input type=submit value=Find name=s><button name=b value=2>Or"
           "</button></form>"
           "<form method=POST><textarea name=w></textarea><button>Go</button>"
           "</form><form><select name=x></select><input type=submit></form>"
           "<input name=alone>");

    REQUIRE(p.text()
            == "{0:[......]}(x)( ){3:[Find]}{4:[Or]}\n"
               "{5:[......]}{6:[Go]}\n{7:[Send]}\n{8:[......]}");
    REQUIRE(p.submit(3) == "q=a%20b&t=%221%26&c=on&s=Find");
    REQUIRE(p.submit(4) == "q=a%20b&t=%221%26&c=on&b=2");
    REQUIRE(p.submit(0) == "q=a%20b&t=%221%26&c=on");
    strcpy(p.h->typed[1], "x&y");
    REQUIRE(p.submit(6) == "w=x%26y");
    REQUIRE(p.h->forms[p.h->items[6].form].post);
    REQUIRE(p.submit(7) == std::to_string(-ENOTSUP));
    REQUIRE(p.submit(8) == std::to_string(-ENOTSUP));
}

TEST_CASE("HTML window by window", "[html_text]")
{
    std::string html;
    std::string all;
    for (int i = 0; i < 300; i++) {
        html += "<p>Paragraph " + std::to_string(i) + " <a href=\"/l"
              + std::to_string(i) + "\">link</a> and more";
        all += (i ? "\n\n" : "") + ("Paragraph " + std::to_string(i))
             + " <link> and more";
    }

    std::string got;
    uint32_t from = 0;
    int windows = 0;
    do {
        const Page p(html, from);
        for (const char *c = p.h->text; *c != '\0'; c++) {
            if ((uint8_t)*c >= HTML_ITEM) {
                got += "<";
                // The link is that of its paragraph
                const std::string target = p.stored((uint8_t)*c - HTML_ITEM);
                const std::string word = "Paragraph " + target.substr(2) + " <";
                REQUIRE(got.substr(got.size() - word.size()) == word);
            } else {
                got += (*c == HTML_ITEM_END) ? '>' : *c;
            }
        }
        REQUIRE(((p.h->next == 0) || (p.h->next > from)));
        from = p.h->next;
        windows++;
    } while ((from != 0) && (windows < 100));
    REQUIRE(got == all);
    REQUIRE(windows == 13); // 24 links in each
}

TEST_CASE("HTML form that began before the window", "[html_text]")
{
    const std::string html = "<form><input name=z></form><form action=/x>"
                             "<input type=hidden name=t value=1>"
                             "<input name=q value=v>"
                           + std::string(3000, 'x')
                           + "<button>Go</button></form>";
    const Page first(html);
    REQUIRE(first.h->next > 0);
    const Page second(html, first.h->next);
    REQUIRE(second.h->next == 0);
    REQUIRE(second.h->itemCount == 3);
    REQUIRE(second.submit(2) == "t=1&q=v");
    REQUIRE(std::string(second.h->store
                        + second.h->forms[second.h->items[2].form].action)
            == "/x");
}

TEST_CASE("HTML of nonsense", "[html_text]")
{
    static const char *const words[] = {
        "<a href=",
        "\"",
        "'",
        ">",
        "<",
        "</a>",
        "<form ",
        "<input ",
        "name=",
        "type=hidden ",
        "value=",
        "x",
        "&",
        "#",
        ";",
        "</form>",
        "<button>",
        "</button>",
        "<title>",
        "</",
        "<script>",
        "script>",
        "<!--",
        "-->",
        "\xC3",
        "\xE2\x80",
        " ",
        "\n",
        "<h1>",
        "<pre>",
        "<li>",
        "=",
        "<iframe ",
        "src=",
        "abcdefghijklmnopqrstuvwxyz0123456789",
        "\x81",
        "<textarea>",
    };

    srand(4);
    for (int i = 0; i < 20000; i++) {
        std::string html;
        for (int k = rand() % 600; k > 0; k--)
            html += words[rand() % (sizeof(words) / sizeof(*words))];
        const Page p(html, (rand() % 3) ? 0 : (rand() % 2000), false,
                     1 + (rand() % 300));
        REQUIRE(strlen(p.h->text) == p.h->len);
        REQUIRE(p.h->itemCount <= HTML_ITEMS);
        for (const char *c = p.h->text; *c != '\0'; c++) {
            if ((uint8_t)*c >= HTML_ITEM)
                REQUIRE(((uint8_t)*c - HTML_ITEM) < p.h->itemCount);
        }
        for (uint8_t k = 0; k < p.h->itemCount; k++) {
            p.submit(k);
            REQUIRE(p.stored(k).size() < 161);
        }
    }
}
