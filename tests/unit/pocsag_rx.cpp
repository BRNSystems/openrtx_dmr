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

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/pocsag_rx.h"

static constexpr uint32_t OWN = 1234567U;
static constexpr struct pocsagRic LIST[] = {
    { 8U, "Test" },
    { 2000U, "" },
};

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/pocsag_rx_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static void writeText(const char *path, const std::string &text)
{
    struct fsFile *f;

    fs_mkdir("/pocsag");
    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(f) == 0);
}

static int parse(const char *text, struct pocsagRic *ric)
{
    char line[64];

    strncpy(line, text, sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';
    return pocsagRx_parseRicLine(line, ric);
}

TEST_CASE("POCSAG All filter keeps the own RIC, or every RIC",
          "[pocsag][filter]")
{
    REQUIRE(pocsagRx_accept(POCSAG_RIC_FILTER_ALL, 0U, LIST, 2, 99U));
    REQUIRE(
        pocsagRx_accept(POCSAG_RIC_FILTER_ALL, POCSAG_ANY_RIC, LIST, 2, 99U));
    REQUIRE(pocsagRx_accept(POCSAG_RIC_FILTER_ALL, OWN, LIST, 2, OWN));
    REQUIRE(!pocsagRx_accept(POCSAG_RIC_FILTER_ALL, OWN, LIST, 2, 8U));
}

TEST_CASE("POCSAG Listed filter keeps the own and the listed RICs",
          "[pocsag][filter]")
{
    REQUIRE(pocsagRx_accept(POCSAG_RIC_FILTER_LISTED, OWN, LIST, 2, OWN));
    REQUIRE(pocsagRx_accept(POCSAG_RIC_FILTER_LISTED, OWN, LIST, 2, 8U));
    REQUIRE(pocsagRx_accept(POCSAG_RIC_FILTER_LISTED, 0U, LIST, 2, 2000U));
    REQUIRE(!pocsagRx_accept(POCSAG_RIC_FILTER_LISTED, 0U, LIST, 2, 9U));
    REQUIRE(!pocsagRx_accept(POCSAG_RIC_FILTER_LISTED, OWN, LIST, 2, 9U));

    // Nothing listed: as All
    REQUIRE(pocsagRx_accept(POCSAG_RIC_FILTER_LISTED, 0U, nullptr, 0, 9U));
    REQUIRE(!pocsagRx_accept(POCSAG_RIC_FILTER_LISTED, OWN, nullptr, 0, 9U));
}

TEST_CASE("POCSAG RIC lines parse", "[pocsag][filter]")
{
    struct pocsagRic ric;

    REQUIRE(parse("1234567,Club", &ric) == 0);
    REQUIRE(ric.ric == 1234567U);
    REQUIRE(strcmp(ric.name, "Club") == 0);
    REQUIRE(parse("8", &ric) == 0);
    REQUIRE(ric.name[0] == '\0');
    REQUIRE(parse("ric,name", &ric) == 1);
    REQUIRE(parse("# comment", &ric) == 1);
    REQUIRE(parse("", &ric) == 1);
    REQUIRE(parse("4292874239,Too big", &ric) == -EINVAL);
    REQUIRE(parse("12x", &ric) == -EINVAL);
    REQUIRE(parse("Club,12", &ric) == -EINVAL);
    REQUIRE(parse("12,A name too long", &ric) == -EINVAL);
}

TEST_CASE("POCSAG RIC file drives the filter", "[pocsag][filter]")
{
    struct textReport report;
    char name[POCSAG_RIC_NAME_SIZE];

    freshVolume();
    REQUIRE(pocsagRx_loadRics(&report) == -ENOENT);
    REQUIRE(pocsagRx_filter(POCSAG_RIC_FILTER_LISTED, 0U, 5U));

    writeText(POCSAG_RICS_FILE, "ric,name\n8,Test\nbad\n2000\n");
    REQUIRE(pocsagRx_loadRics(&report) == 0);
    REQUIRE(report.applied == 2);
    REQUIRE(report.skipped == 1);
    REQUIRE(report.firstBad == 3);
    REQUIRE(pocsagRx_filter(POCSAG_RIC_FILTER_LISTED, 0U, 2000U));
    REQUIRE(!pocsagRx_filter(POCSAG_RIC_FILTER_LISTED, 0U, 5U));
    REQUIRE(pocsagRx_filter(POCSAG_RIC_FILTER_ALL, 0U, 5U));
    pocsagRx_ricName(8U, name, sizeof(name));
    REQUIRE(strcmp(name, "Test") == 0);
    pocsagRx_ricName(2000U, name, sizeof(name));
    REQUIRE(name[0] == '\0');
}

TEST_CASE("POCSAG page log keeps the newest pages", "[pocsag]")
{
    struct pocsagPage page = {};

    REQUIRE(pocsagRx_init() == 0);
    REQUIRE(pocsagRx_pageCount() == 0);
    for (uint32_t i = 0; i < POCSAG_RX_LOG_SIZE + 3U; i++) {
        page.ric = i;
        page.function = (uint8_t)(i % 4U);
        pocsagRx_logPage(&page, POCSAG_COPIES_ALL);
    }
    REQUIRE(pocsagRx_pageCount() == POCSAG_RX_LOG_SIZE);
    REQUIRE(pocsagRx_getPage(0, &page));
    REQUIRE(page.ric == POCSAG_RX_LOG_SIZE + 2U);
    REQUIRE(pocsagRx_getPage(POCSAG_RX_LOG_SIZE - 1U, &page));
    REQUIRE(page.ric == 3U);
    REQUIRE(!pocsagRx_getPage(POCSAG_RX_LOG_SIZE, &page));
}

TEST_CASE("POCSAG pages go to their file once", "[pocsag]")
{
    struct pocsagPage page = {};

    freshVolume();
    REQUIRE(pocsagRx_init() == 0);
    REQUIRE(pocsagRx_savePages() == 0); // What earlier tests logged

    page.ric = 4242U; // Named in no RIC list of the other tests
    page.function = 3U;
    page.time.year = 26;
    page.time.month = 12;
    page.time.date = 26;
    page.time.hour = 9;
    page.time.minute = 5;
    page.time.second = 7;
    strcpy(page.text, "Call, \"now\"");
    pocsagRx_logPage(&page, POCSAG_COPIES_ALL);
    REQUIRE(pocsagRx_savePages() == 0);
    REQUIRE(pocsagRx_savePages() == 0); // Nothing new: nothing written

    page.ric = 2000U;
    strcpy(page.text, "Two");
    pocsagRx_logPage(&page, POCSAG_COPIES_ALL);
    REQUIRE(pocsagRx_savePages() == 0);

    struct fsFile *file;
    char buf[256] = {};
    REQUIRE(fs_open(&file, POCSAG_PAGES_FILE, FS_O_READ) == 0);
    REQUIRE(fs_read(file, buf, sizeof(buf) - 1) > 0);
    REQUIRE(fs_close(file) == 0);
    REQUIRE(std::string(buf)
            == "date,time,ric,name,function,text\n"
               "2026-12-26,09:05:07,4242,,3,\"Call, \"\"now\"\"\"\n"
               "2026-12-26,09:05:07,2000,,3,Two\n");
}

static uint8_t hear(const uint32_t at, const char *text, const uint8_t wrong,
                    const bool cut, const uint8_t copies = POCSAG_COPIES_2M)
{
    struct pocsagPage page = {};

    page.ric = 777U;
    page.function = 3U;
    page.heardAt = at;
    page.wrong = wrong;
    page.cut = cut;
    strcpy(page.text, text);
    return pocsagRx_logPage(&page, copies);
}

TEST_CASE("POCSAG copies of a page are one page, the best", "[pocsag]")
{
    struct pocsagPage page;

    REQUIRE(pocsagRx_init() == 0);
    REQUIRE(hear(1000U, "Pump 3 has no pres", 1, true) == POCSAG_COPY_NEW);
    // Whole, but two letters taken for others
    REQUIRE(hear(9000U, "Pump 3 has no pressXre in haXl 4", 4, false)
            == POCSAG_COPY_BETTER);
    REQUIRE(hear(17000U, "Pump 3 has no pressure in hall 4", 0, false)
            == POCSAG_COPY_BETTER);
    REQUIRE(hear(25000U, "Pump 3 has no pressuYe in hall 4", 2, false)
            == POCSAG_COPY_AGAIN);
    REQUIRE(hear(33000U, "Pump 3 has", 0, true) == POCSAG_COPY_AGAIN);

    REQUIRE(pocsagRx_pageCount() == 1U);
    REQUIRE(pocsagRx_getPage(0, &page));
    REQUIRE(strcmp(page.text, "Pump 3 has no pressure in hall 4") == 0);
    REQUIRE(page.copies == 5U);

    // The time runs from the last copy, not from the first page
    REQUIRE(hear(152000U, "Pump 3 has no pressure in hall 4", 0, false)
            == POCSAG_COPY_AGAIN);
    REQUIRE(hear(272000U, "Pump 3 has no pressure in hall 4", 0, false)
            == POCSAG_COPY_NEW);
}

TEST_CASE("POCSAG pages that differ stay apart", "[pocsag]")
{
    REQUIRE(pocsagRx_init() == 0);
    REQUIRE(hear(0U, "Call 5551234", 0, false) == POCSAG_COPY_NEW);
    // Both right to the bit: another number
    REQUIRE(hear(1U, "Call 5551235", 0, false) == POCSAG_COPY_NEW);
    // Longer, though the first one was whole
    REQUIRE(hear(2U, "Call 5551234 now", 0, false) == POCSAG_COPY_NEW);
    REQUIRE(hear(3U, "Fire", 2, false) == POCSAG_COPY_NEW);
    REQUIRE(hear(4U, "Dire", 2, false) == POCSAG_COPY_NEW); // Too short
    // Switched off
    REQUIRE(hear(5U, "Call 5551234", 0, false, POCSAG_COPIES_ALL)
            == POCSAG_COPY_NEW);

    struct pocsagPage other = {};
    other.ric = 778U;
    other.function = 3U;
    strcpy(other.text, "Call 5551234");
    REQUIRE(pocsagRx_logPage(&other, POCSAG_COPIES_2M) == POCSAG_COPY_NEW);
}

TEST_CASE("POCSAG better copy after saving is one more line", "[pocsag]")
{
    freshVolume();
    REQUIRE(pocsagRx_init() == 0);
    REQUIRE(hear(0U, "Hello wor", 0, true) == POCSAG_COPY_NEW);
    REQUIRE(pocsagRx_savePages() == 0);
    REQUIRE(hear(10U, "Hello world", 0, false) == POCSAG_COPY_BETTER);
    REQUIRE(hear(20U, "Hello world", 0, false) == POCSAG_COPY_AGAIN);
    REQUIRE(pocsagRx_savePages() == 0);
    REQUIRE(pocsagRx_savePages() == 0);

    struct fsFile *file;
    char buf[256] = {};
    REQUIRE(fs_open(&file, POCSAG_PAGES_FILE, FS_O_READ) == 0);
    REQUIRE(fs_read(file, buf, sizeof(buf) - 1) > 0);
    REQUIRE(fs_close(file) == 0);
    REQUIRE(std::string(buf)
            == "date,time,ric,name,function,text\n"
               "2000-00-00,00:00:00,777,,3,Hello wor\n"
               "2000-00-00,00:00:00,777,,3,Hello world\n");
}
