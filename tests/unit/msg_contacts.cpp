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
#include "core/msg_contacts.h"

/*
 * The messenger files on a fresh volume of the emulated external flash.
 */
static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/msg_contacts_test_XXXXXX";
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

    fs_mkdir(MSG_DIR);
    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(f) == 0);
}

static struct msgContact contact(const char *name, uint8_t transport,
                                 const char *address)
{
    struct msgContact c = {};

    strcpy(c.name, name);
    strcpy(c.address, address);
    c.transport = transport;
    return c;
}

TEST_CASE("Messenger contacts: lines read and refused", "[msg]")
{
    struct msgContact c;
    char line[MSG_LINE_SIZE];

    strcpy(line, "Peter,m17,om1abc");
    REQUIRE(msgContacts_parseLine(line, &c) == 0);
    REQUIRE(std::string(c.name) == "Peter");
    REQUIRE(c.transport == SMS_TRANSPORT_M17);
    REQUIRE(std::string(c.address) == "OM1ABC");

    strcpy(line, "\"Pager, home\",POCSAG,1234");
    REQUIRE(msgContacts_parseLine(line, &c) == 0);
    REQUIRE(std::string(c.name) == "Pager, home");
    REQUIRE(c.transport == SMS_TRANSPORT_POCSAG);

    strcpy(line, "name,mode,address");
    REQUIRE(msgContacts_parseLine(line, &c) == 1);
    strcpy(line, "# comment");
    REQUIRE(msgContacts_parseLine(line, &c) == 1);

    strcpy(line, "Bad,pocsag,12a");
    REQUIRE(msgContacts_parseLine(line, &c) == -EINVAL);
    strcpy(line, "Bad,fax,1234");
    REQUIRE(msgContacts_parseLine(line, &c) == -EINVAL);
    strcpy(line, "A name far too long for it,dmr,1");
    REQUIRE(msgContacts_parseLine(line, &c) == -EINVAL);
    strcpy(line, "Short,dmr");
    REQUIRE(msgContacts_parseLine(line, &c) == -EINVAL);
}

TEST_CASE("Messenger contacts: saved and read back", "[msg][fs]")
{
    freshVolume();

    struct msgContacts list;
    REQUIRE(msgContacts_load(&list, nullptr) == 0);
    REQUIRE(list.count == 0U);

    struct msgContact c = contact("Peter", SMS_TRANSPORT_M17, "OM1ABC");
    REQUIRE(msgContacts_add(&list, &c) == 0);
    c = contact("Club, net", SMS_TRANSPORT_DMR_ETSI, "2308094");
    REQUIRE(msgContacts_add(&list, &c) == 0);
    c = contact("Nobody", SMS_TRANSPORT_POCSAG, "");
    REQUIRE(msgContacts_add(&list, &c) == -EINVAL);
    REQUIRE(msgContacts_save(&list) == 0);
    msgContacts_free(&list);

    struct textReport report;
    REQUIRE(msgContacts_load(&list, &report) == 0);
    REQUIRE(report.applied == 2U);
    REQUIRE(list.count == 2U);
    REQUIRE(std::string(list.contact[1].name) == "Club, net");
    REQUIRE(list.contact[1].transport == SMS_TRANSPORT_DMR_ETSI);

    // Any DMR format reaches the same ID; callsigns in any case
    REQUIRE(msgContacts_find(&list, SMS_TRANSPORT_DMR, "2308094") == 1);
    REQUIRE(msgContacts_find(&list, SMS_TRANSPORT_M17, "om1abc") == 0);
    REQUIRE(msgContacts_find(&list, SMS_TRANSPORT_APRS, "OM1ABC") == -ENOENT);

    c = contact("Peter", SMS_TRANSPORT_APRS, "OM1ABC-7");
    REQUIRE(msgContacts_set(&list, 0, &c) == 0);
    REQUIRE(list.contact[0].transport == SMS_TRANSPORT_APRS);
    c = contact("", SMS_TRANSPORT_APRS, "OM1ABC");
    REQUIRE(msgContacts_set(&list, 0, &c) == -EINVAL);
    REQUIRE(msgContacts_set(&list, 2, &c) == -EINVAL);

    msgContacts_remove(&list, 0);
    REQUIRE(list.count == 1U);
    REQUIRE(std::string(list.contact[0].name) == "Club, net");
    msgContacts_free(&list);
}

TEST_CASE("Messenger contacts: none added to a list not read", "[msg]")
{
    struct msgContacts list = {};
    struct msgContact c = {};

    strcpy(c.name, "Anna");
    strcpy(c.address, "OM1AAA");
    c.transport = SMS_TRANSPORT_M17;
    REQUIRE(msgContacts_add(&list, &c) == -ENOMEM);
}

TEST_CASE("Messenger contacts: the other end of a message", "[msg]")
{
    struct sms_history_entry e = {};
    char address[MSG_ADDRESS_SIZE];

    e.transport = SMS_TRANSPORT_M17;
    strcpy(e.source_call, "OM1ABC");
    strcpy(e.destination_call, "OM2XYZ");
    msgContacts_peer(&e, address);
    REQUIRE(std::string(address) == "OM1ABC");
    e.flags = SMS_HISTORY_SENT;
    msgContacts_peer(&e, address);
    REQUIRE(std::string(address) == "OM2XYZ");

    e = {};
    e.transport = SMS_TRANSPORT_DMR;
    e.source = 2308094U;
    e.destination = 9U;
    msgContacts_peer(&e, address);
    REQUIRE(std::string(address) == "2308094");

    e.transport = SMS_TRANSPORT_POCSAG;
    e.source = 0U;
    e.destination = 1234U;
    msgContacts_peer(&e, address);
    REQUIRE(std::string(address) == "1234");
}

TEST_CASE("Messenger quick texts", "[msg][fs]")
{
    freshVolume();

    struct msgQuick quick;
    REQUIRE(msgQuick_load(&quick) == 0);
    REQUIRE(quick.count == 0U);
    msgQuick_free(&quick);

    writeText(MSG_QUICK_FILE, "# my texts\nQSL 73\n\nOn my way\n");
    REQUIRE(msgQuick_load(&quick) == 0);
    REQUIRE(quick.count == 2U);
    REQUIRE(std::string(quick.text[0]) == "QSL 73");
    REQUIRE(std::string(quick.text[1]) == "On my way");
    msgQuick_free(&quick);
}

TEST_CASE("Messenger quick texts: the settings' texts imported", "[msg][fs]")
{
    freshVolume();

    settings_t s = {};
    strcpy(s.rtty_text, "CQ RTTY");
    strcpy(s.pocsag_text, "QSL 73");
    strcpy(s.cw_text, "CQ RTTY");

    SECTION("added once, after a last line without its newline")
    {
        writeText(MSG_QUICK_FILE, "# my texts\nQSL 73");
        REQUIRE(msgQuick_import(&s) == 0);
        REQUIRE(s.rtty_text[0] == '\0');
        REQUIRE(s.pocsag_text[0] == '\0');
        REQUIRE(s.cw_text[0] == '\0');

        struct msgQuick quick;
        REQUIRE(msgQuick_load(&quick) == 0);
        REQUIRE(quick.count == 2U);
        REQUIRE(std::string(quick.text[0]) == "QSL 73");
        REQUIRE(std::string(quick.text[1]) == "CQ RTTY");
        msgQuick_free(&quick);

        REQUIRE(msgQuick_import(&s) == 1);
    }

    SECTION("without a file, and not the old CW default")
    {
        memset(s.pocsag_text, 0, sizeof(s.pocsag_text));
        memset(s.rtty_text, 0, sizeof(s.rtty_text));
        strcpy(s.cw_text, "TEST");
        REQUIRE(msgQuick_import(&s) == 1);
        REQUIRE(s.cw_text[0] == '\0');

        strcpy(s.cw_text, "DE OM1ABC");
        REQUIRE(msgQuick_import(&s) == 0);
        struct msgQuick quick;
        REQUIRE(msgQuick_load(&quick) == 0);
        REQUIRE(quick.count == 1U);
        REQUIRE(std::string(quick.text[0]) == "DE OM1ABC");
        msgQuick_free(&quick);
    }
}
