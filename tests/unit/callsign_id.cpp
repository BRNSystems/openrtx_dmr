/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" {
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
}
#include "core/callsign_id.h"
#include "core/fs.h"
#include "core/msg_contacts.h"

/**
 * The messenger's contacts, on a volume in a fresh directory.
 */
static void contacts(const char *text)
{
    static bool opened = false;
    struct fsFile *file;

    if (!opened) {
        char dir[] = "/tmp/callsign_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        std::string cps = std::string(dir) + "/codeplug.rtxc";
        REQUIRE(cps_create(&cps[0]) == 0);
        REQUIRE(cps_open(&cps[0]) == 0);
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
    REQUIRE(fs_mkdir("/msg") == 0);
    REQUIRE(fs_open(&file, MSG_CONTACTS_FILE,
                    FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC)
            == 0);
    REQUIRE(fs_write(file, text, strlen(text)) == (int)strlen(text));
    REQUIRE(fs_close(file) == 0);
}

TEST_CASE("DMR ID of a callsign from the contacts", "[callsign_id]")
{
    uint32_t id = 0;

    contacts("name,mode,address\n"
             "OK1ABC Eva,mesh,2300001\n"
             "OK2ABC,dmr,2300002\n"
             "OK2ABC home,mesh,2300002\n"
             "OK3ABC,dmr,2300003\n"
             "OK3ABC car,mesh,2300004\n"
             "OK4ABC,pocsag,2300\n"
             "Everybody,mesh,16777215\n");

    REQUIRE(callsignId_find("ok1abc", &id) == 0);
    REQUIRE(id == 2300001);
    // Twice the same ID is no choice, two IDs are
    REQUIRE(callsignId_find("OK2ABC", &id) == 0);
    REQUIRE(id == 2300002);
    REQUIRE(callsignId_find("OK3ABC", &id) == -EEXIST);
    REQUIRE(callsignId_find("OK1AB", &id) == -ENOENT);
    REQUIRE(callsignId_find("OK4ABC", &id) == -ENOENT);
    REQUIRE(callsignId_find("Everybody", &id) == -ENOENT);
    REQUIRE(callsignId_find("", &id) == -EINVAL);
}

TEST_CASE("DMR ID of a callsign from the codeplug", "[callsign_id]")
{
    uint32_t id = 0;
    contact_t contact;

    contacts("name,mode,address\nOK7AAA,mesh,2300070\n");
    memset(&contact, 0, sizeof(contact));
    contact.mode = OPMODE_DMR;
    contact.info.dmr.contactType = PRIVATE;
    contact.info.dmr.id = 2300080;
    strcpy(contact.name, "OK8AAA Jan");
    REQUIRE(cps_insertContact(contact, 0) == 0);
    contact.info.dmr.id = 2300071;
    strcpy(contact.name, "OK7AAA");
    REQUIRE(cps_insertContact(contact, 1) == 0);
    contact.info.dmr.contactType = GROUP;
    strcpy(contact.name, "OK9");
    REQUIRE(cps_insertContact(contact, 2) == 0);

    REQUIRE(callsignId_find("OK8AAA", &id) == 0);
    REQUIRE(id == 2300080);
    // The messenger's contact comes first; a talkgroup is no station
    REQUIRE(callsignId_find("OK7AAA", &id) == 0);
    REQUIRE(id == 2300070);
    REQUIRE(callsignId_find("OK9", &id) == -ENOENT);
}
