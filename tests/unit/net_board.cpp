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

#include "core/fs.h"
#include "core/net_board.h"
#include "interfaces/nvmem.h"

static uint32_t now = UINT32_MAX - 100000; // It wraps meanwhile

/*
 * An empty board on the Linux target's volume, in a directory of its own.
 */
static void emptyBoard()
{
    static bool opened = false;

    if (opened == false) {
        char dir[] = "/tmp/net_board_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        if (fs_isMounted() == false) {
            fs_format();
            fs_mount();
        }
        opened = true;
    }
    netBoard_flush();
    fs_remove(NET_BOARD_FILE);
    now += 1000000;
}

static int add(const std::string &text, const uint8_t flags = 0)
{
    struct netNote note = {};

    strcpy(note.name, "me");
    strcpy(note.text, text.c_str());
    note.flags = flags;
    return netBoard_add(&note, now);
}

static std::string read(const uint32_t number)
{
    struct netNote note;

    return (netBoard_read(number, &note) == 0) ? note.text : "none";
}

static int storedSize()
{
    struct fsInfo info;

    return (fs_stat(NET_BOARD_FILE, &info) == 0) ? (int)info.size : -1;
}

TEST_CASE("Notes wait to be written together", "[net_board]")
{
    emptyBoard();
    REQUIRE(netBoard_newest() == 0);
    REQUIRE(read(0) == "none");
    REQUIRE(read(1) == "none");

    REQUIRE(add("a") == 0);
    REQUIRE(add("") == -EINVAL);
    REQUIRE(storedSize() == -1);
    REQUIRE(read(1) == "a");
    netBoard_run(now + NET_BOARD_WAIT_MS - 1);
    REQUIRE(storedSize() == -1);
    netBoard_run(now + NET_BOARD_WAIT_MS);
    REQUIRE(storedSize() > 0);
    REQUIRE(read(1) == "a");

    // As many as there is room for are written at once
    REQUIRE(add("b") == 0);
    fs_remove(NET_BOARD_FILE);
    REQUIRE(add("c") == 0);
    REQUIRE(add("d") == 0);
    REQUIRE(storedSize() == -1);
    now += NET_BOARD_GUEST_MS;
    REQUIRE(add("e") == 0);
    REQUIRE(storedSize() > 0);
    REQUIRE(netBoard_newest() == 5);
    REQUIRE(read(5) == "e");
    REQUIRE(read(1) == "none");
}

TEST_CASE("Writers have to wait", "[net_board]")
{
    emptyBoard();
    for (int i = 0; i < NET_BOARD_AT_ONCE; i++)
        REQUIRE(add("x") == 0);
    REQUIRE(add("x") == -EAGAIN);
    // The owner has a share of his own
    for (int i = 0; i < NET_BOARD_AT_ONCE; i++)
        REQUIRE(add("x", NET_NOTE_OWNER) == 0);
    REQUIRE(add("x", NET_NOTE_OWNER) == -EAGAIN);
    now += NET_BOARD_OWNER_MS;
    REQUIRE(add("x") == -EAGAIN);
    REQUIRE(add("x", NET_NOTE_OWNER) == 0);
    now += NET_BOARD_GUEST_MS - NET_BOARD_OWNER_MS;
    REQUIRE(add("x") == 0);
}

TEST_CASE("The oldest notes go, deleted ones stay away", "[net_board]")
{
    emptyBoard();
    for (int i = 1; i <= (NET_BOARD_NOTES + 6); i++) {
        now += NET_BOARD_GUEST_MS;
        REQUIRE(add("note" + std::to_string(i)) == 0);
    }
    REQUIRE(netBoard_newest() == (NET_BOARD_NOTES + 6));
    REQUIRE(read(7) == "note7");
    REQUIRE(netBoard_flush() == 0);
    REQUIRE(storedSize() == (int)(NET_BOARD_NOTES * sizeof(struct netNote)));
    REQUIRE(sizeof(struct netNote) == 128);
    for (int i = 7; i <= (NET_BOARD_NOTES + 6); i++)
        REQUIRE(read(i) == ("note" + std::to_string(i)));
    REQUIRE(read(6) == "none");

    REQUIRE(netBoard_delete(6) == -ENOENT);
    REQUIRE(netBoard_delete(20) == 0);
    REQUIRE(read(20) == "");
    REQUIRE(read(21) == "note21");
    // The newest one, and one that is not written yet: no number comes twice
    REQUIRE(netBoard_delete(NET_BOARD_NOTES + 6) == 0);
    now += 2 * NET_BOARD_GUEST_MS;
    REQUIRE(add("next") == 0);
    REQUIRE(netBoard_delete(NET_BOARD_NOTES + 7) == 0);
    REQUIRE(add("last") == 0);
    REQUIRE(read(NET_BOARD_NOTES + 7) == "");
    REQUIRE(read(NET_BOARD_NOTES + 8) == "last");
}

TEST_CASE("A board of 32 notes is read on", "[net_board]")
{
    emptyBoard();
    struct netNote notes[32] = {};
    for (uint32_t i = 9; i <= 40; i++) {
        notes[i % 32].number = i;
        strcpy(notes[i % 32].text, std::to_string(i).c_str());
    }
    struct fsFile *file;
    fs_mkdir(NET_BOARD_DIR);
    REQUIRE(fs_open(&file, NET_BOARD_FILE, FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(file, notes, sizeof(notes)) == (int)sizeof(notes));
    REQUIRE(fs_close(file) == 0);

    REQUIRE(netBoard_newest() == 40);
    REQUIRE(add("new") == 0);
    REQUIRE(netBoard_flush() == 0);
    REQUIRE(read(41) == "new");
    for (int i = 9; i <= 40; i++)
        REQUIRE(read(i) == std::to_string(i));
    REQUIRE(read(8) == "none");
}
