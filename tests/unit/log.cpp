/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "core/fs.h"
#include "core/log.h"
#include "interfaces/nvmem.h"

/*
 * The log on the Linux flash file system, in a fresh directory. The defaults
 * apply: a 2048-byte ring and a 32768-byte file limit.
 */
static constexpr size_t RING_SIZE = 2048;
static constexpr size_t FILE_MAX = 32768;

static void freshLog()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/log_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }

    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
    REQUIRE(log_init(RING_SIZE) == 0);
}

static std::string readFile(const char *path)
{
    struct fsFile *f;
    std::string text;
    char buf[256];
    int n;

    if (fs_open(&f, path, FS_O_READ) < 0)
        return "";
    while ((n = fs_read(f, buf, sizeof(buf))) > 0)
        text.append(buf, n);
    REQUIRE(fs_close(f) == 0);

    return text;
}

static std::vector<std::string> lines(const std::string &text)
{
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string line;

    while (std::getline(in, line))
        out.push_back(line);

    return out;
}

TEST_CASE("Log: line format, kept until a volume is mounted", "[log]")
{
    freshLog();
    REQUIRE(fs_unmount() == 0);

    log_write(LOG_LEVEL_INFO, "test", "hello %d", 42);
    log_write(LOG_LEVEL_ERROR, "fs", "no volume");
    REQUIRE(log_flush() == -ENODEV);

    REQUIRE(fs_mount() == 0);
    struct fsInfo info;
    REQUIRE(fs_stat(LOG_PATH_DIR, &info) == -ENOENT);
    REQUIRE(log_flush() == 0);
    REQUIRE(fs_stat(LOG_PATH_DIR, &info) == 0);
    REQUIRE(info.type == FS_TYPE_DIR);

    std::vector<std::string> got = lines(readFile(LOG_PATH_CURRENT));
    REQUIRE(got.size() == 2);
    REQUIRE(std::regex_match(got[0], std::regex(" *[0-9]+\\.[0-9]{3} I test: "
                                                "hello 42")));
    REQUIRE(std::regex_match(got[1], std::regex(" *[0-9]+\\.[0-9]{3} E fs: "
                                                "no volume")));

    // Nothing pending: nothing written
    REQUIRE(log_flush() == 0);
    REQUIRE(lines(readFile(LOG_PATH_CURRENT)).size() == 2);

    log_terminate();
}

TEST_CASE("Log: long text is cut to one line", "[log]")
{
    freshLog();

    log_write(LOG_LEVEL_DEBUG, "test", "%s", std::string(300, 'x').c_str());
    REQUIRE(log_flush() == 0);

    std::string text = readFile(LOG_PATH_CURRENT);
    REQUIRE(text.size() == LOG_LINE_MAX);
    REQUIRE(text.back() == '\n');
    REQUIRE(text.find(" D test: xxx") != std::string::npos);

    log_terminate();
}

TEST_CASE("Log: lines past a full ring are dropped and counted", "[log]")
{
    freshLog();

    constexpr int LINES = 100;
    for (int i = 0; i < LINES; i++)
        log_write(LOG_LEVEL_INFO, "test", "line %03d of the drop test", i);
    REQUIRE(log_flush() == 0);

    std::vector<std::string> got = lines(readFile(LOG_PATH_CURRENT));
    REQUIRE(got.size() > 1);

    std::smatch m;
    REQUIRE(std::regex_match(got[0], m,
                             std::regex(" *[0-9.]+ W log: ([0-9]+) lines "
                                        "dropped")));
    int drops = std::stoi(m[1]);
    int kept = got.size() - 1;
    REQUIRE(drops + kept == LINES);
    REQUIRE((size_t)kept * got[1].size() <= RING_SIZE);

    // The oldest lines are the ones kept
    for (int i = 0; i < kept; i++)
        REQUIRE(got[1 + i].find("line " + std::string(i < 10 ? "00" : "0")
                                + std::to_string(i))
                != std::string::npos);

    // The count is reported once
    log_write(LOG_LEVEL_INFO, "test", "after");
    REQUIRE(log_flush() == 0);
    got = lines(readFile(LOG_PATH_CURRENT));
    REQUIRE(got.size() == (size_t)kept + 2);
    REQUIRE(got.back().find("I test: after") != std::string::npos);

    log_terminate();
}

TEST_CASE("Log: the ring wraps around", "[log]")
{
    freshLog();

    // 13 lines of about 40 bytes a round: the ring wraps every few rounds
    int next = 0;
    for (int round = 0; round < 30; round++) {
        for (int i = 0; i < 13; i++)
            log_write(LOG_LEVEL_INFO, "wrap", "%d", next++);
        REQUIRE(log_flush() == 0);
    }

    std::vector<std::string> got = lines(readFile(LOG_PATH_CURRENT));
    REQUIRE(got.size() == (size_t)next);
    for (int i = 0; i < next; i++)
        REQUIRE(got[i].substr(got[i].rfind(' ') + 1) == std::to_string(i));

    log_terminate();
}

TEST_CASE("Log: the file rotates at the size limit", "[log]")
{
    freshLog();

    int next = 0;
    for (int round = 0; round < 50; round++) {
        for (int i = 0; i < 20; i++)
            log_write(LOG_LEVEL_INFO, "rotate", "%06d %s", next++,
                      "padding padding padding padding padding padding");
        REQUIRE(log_flush() == 0);
    }

    std::string current = readFile(LOG_PATH_CURRENT);
    std::string previous = readFile(LOG_PATH_PREVIOUS);
    REQUIRE(!current.empty());
    REQUIRE(!previous.empty());
    REQUIRE(current.size() <= FILE_MAX);
    REQUIRE(previous.size() <= FILE_MAX);
    REQUIRE(previous.size() > FILE_MAX / 2);

    // previous ends where current starts, current ends with the last line
    std::vector<std::string> cur = lines(current);
    std::vector<std::string> prev = lines(previous);
    int lastPrev =
        std::stoi(prev.back().substr(prev.back().find("rotate: ") + 8));
    int firstCur =
        std::stoi(cur.front().substr(cur.front().find("rotate: ") + 8));
    REQUIRE(firstCur == lastPrev + 1);
    REQUIRE(cur.back().find(std::to_string(next - 1)) != std::string::npos);

    log_terminate();
}

TEST_CASE("Log: nothing happens before init", "[log]")
{
    freshLog();
    log_terminate();

    log_write(LOG_LEVEL_INFO, "test", "lost");
    REQUIRE(readFile(LOG_PATH_CURRENT).empty());
}

TEST_CASE("Log: a written line wakes the flushing thread", "[log]")
{
    freshLog();

    bool woke = false;
    std::thread waiter([&woke]() { woke = log_waitLines(); });
    log_write(LOG_LEVEL_INFO, "test", "wake up");
    waiter.join();
    REQUIRE(woke);

    // The line was seen: the next wait needs a new one, or log_stop()
    std::thread stopper([]() { log_waitLines(); });
    REQUIRE(log_stop() == 0);
    stopper.join();

    REQUIRE(lines(readFile(LOG_PATH_CURRENT)).size() == 1);
    REQUIRE(log_flush() == -ECANCELED);
    REQUIRE(!log_waitLines());

    log_terminate();
}

TEST_CASE("Log: log_wake() wakes the thread without a line", "[log]")
{
    freshLog();

    bool woke = false;
    std::thread waiter([&woke]() { woke = log_waitLines(); });
    log_wake();
    waiter.join();
    REQUIRE(woke);
    REQUIRE(log_fill() == 0);

    log_stop();
    log_terminate();
}

TEST_CASE("Log: level filter and fill", "[log]")
{
    freshLog();
    REQUIRE(log_fill() == 0);

    log_setLevel(LOG_LEVEL_WARN);
    log_write(LOG_LEVEL_INFO, "test", "dropped silently");
    log_write(LOG_LEVEL_WARN, "test", "kept");
    log_setLevel(LOG_LEVEL_DEBUG);
    REQUIRE(log_fill() > 0);
    REQUIRE(log_fill() < 10);

    while (log_fill() < 90)
        log_write(LOG_LEVEL_DEBUG, "test", "filling the ring up");
    REQUIRE(log_fill() <= 100);

    REQUIRE(log_flush() == 0);
    REQUIRE(log_fill() == 0);
    std::vector<std::string> out = lines(readFile(LOG_PATH_CURRENT));
    REQUIRE(out.front().find("kept") != std::string::npos);
    for (const std::string &l : out)
        REQUIRE(l.find("dropped") == std::string::npos);

    log_terminate();
}

TEST_CASE("Log: values of the settings", "[log]")
{
    REQUIRE(log_periodMs(1) == 5000); // the default, settings_t
    REQUIRE(log_periodMs(0) == 1000);
    REQUIRE(log_periodMs(3) == 60000);
    REQUIRE(log_ringSize(1) == RING_SIZE);
    REQUIRE(log_ringSize(3) == 8192);
    REQUIRE(log_rxFlushFill(LOG_FLUSH_RX_NEVER) > 100);
    REQUIRE(log_rxFlushFill(LOG_FLUSH_RX_ALWAYS) == 0);
    REQUIRE(log_rxFlushFill(LOG_FLUSH_RX_FILL_75) == 75);
    REQUIRE(log_rxFlushFill(LOG_FLUSH_RX_COUNT) > 100);
}
