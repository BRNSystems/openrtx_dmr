/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <map>
#include <set>
#include <string>

#include "core/aes256.h"
#include "core/base64.h"
#include "core/fs.h"
#include "core/log.h"
#include "core/msg_crypt.h"
#include "core/net_services.h"
#include "core/state.h"
#include "peripherals/uid.h"

static const std::string HOME =
    "home,000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n";
static const std::string WORK =
    "work,603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4\n";
static constexpr uint32_t OWN_ID = 2308093;
static constexpr uint32_t OTHER_ID = 2308094;

state_t state;
pthread_mutex_t state_mutex;

/*
 * A volume in the memory, whose writes can fail, and a chip.
 */
struct fsFile {
    std::string path;
    size_t at;
};

static std::map<std::string, std::string> files;
static bool full = false;
static uint32_t chip = 1;
static uint32_t dice = 1000;

extern "C" {
int fs_open(struct fsFile **file, const char *path, const uint8_t flags)
{
    if ((flags & FS_O_CREATE) != 0)
        files[path] = "";
    if (files.count(path) == 0)
        return -ENOENT;
    *file = new fsFile{ path, 0 };
    return 0;
}

int fs_close(struct fsFile *file)
{
    delete file;
    return 0;
}

int fs_read(struct fsFile *file, void *buf, const size_t len)
{
    const size_t n = files[file->path].copy((char *)buf, len, file->at);
    file->at += n;
    return (int)n;
}

int fs_write(struct fsFile *file, const void *buf, const size_t len)
{
    if (full)
        return -ENOSPC;
    files[file->path].append((const char *)buf, len);
    return (int)len;
}

int fs_seek(struct fsFile *, const uint32_t)
{
    return -EIO;
}

int fs_size(struct fsFile *file)
{
    return (int)files[file->path].size();
}

int fs_mkdir(const char *)
{
    return 0;
}

int fs_remove(const char *path)
{
    return (files.erase(path) != 0) ? 0 : -ENOENT;
}

int fs_rename(const char *from, const char *to)
{
    files[to] = files[from];
    files.erase(from);
    return 0;
}

int fs_stat(const char *path, struct fsInfo *)
{
    return (files.count(path) != 0) ? 0 : -ENOENT;
}

bool fs_isMounted(void)
{
    return true;
}

void log_write(const enum logLevel, const char *, const char *, ...)
{
}

uint32_t uid_get(void)
{
    return chip;
}

uint32_t netServices_random(void)
{
    return dice++;
}
}

struct Radio {
    char frame[MSG_CRYPT_FRAME_MAX + 1] = "";

    Radio()
    {
        files.clear();
        files[MSG_CRYPT_KEYS] = "# keys\n" + WORK + HOME;
        files[MSG_CONTACTS_FILE] = "name,mode,address,key\n"
                                   "Peter,m17,OK2XYZ,home\n"
                                   "Paul,dmr,2308094,work\n"
                                   "Mary,m17,OK3ABC\n"
                                   "Lost,m17,OK4ABC,nokey\n"
                                   "Typo,m17,OK5ABC,much-too-long\n"
                                   "Page,pocsag,1234,home\n";
        full = false;
        chip = 1;
        memset(&state.settings, 0, sizeof(state.settings));
        strcpy(state.settings.callsign, "ok1abc");
        state.settings.dmr_id = OWN_ID;
        state.settings.msgEncrypt = 1;
    }

    int seal(const char *text, const uint8_t transport = SMS_TRANSPORT_M17,
             const char *to = "OK2XYZ")
    {
        memset(frame, 0, sizeof(frame));
        return msgCrypt_seal(transport, to, text, frame);
    }

    /// The frame as the other radio takes it out of the air.
    struct sms_history_entry received(const char *from = "OK1ABC",
                                      const char *to = "OK2XYZ")
    {
        struct sms_history_entry entry = {};
        entry.transport = SMS_TRANSPORT_M17;
        strcpy(entry.source_call, from);
        strcpy(entry.destination_call, to);
        strcpy(entry.text, frame);
        entry.text_length = strlen(frame);
        return entry;
    }

    /// The number and the counter of the frame.
    std::string nonce() const
    {
        uint8_t packet[46];
        REQUIRE(base64_decode(frame + 2, packet, sizeof(packet)) > 0);
        return std::string((const char *)packet, 6);
    }
};

TEST_CASE("A text is encrypted for a contact with a key", "[crypt]")
{
    Radio r;

    REQUIRE(r.seal("Hello there") == MSG_CRYPT_SEALED);
    REQUIRE(strncmp(r.frame, "~E", 2) == 0);
    REQUIRE(strstr(r.frame, "Hello") == nullptr);

    struct sms_history_entry entry = r.received();
    msgCrypt_open(&entry);
    REQUIRE(entry.flags == SMS_HISTORY_ENCRYPTED);
    REQUIRE(std::string(entry.text) == "Hello there");
    REQUIRE(entry.text_length == 11);
}

TEST_CASE("The frame is what the specification says", "[crypt]")
{
    Radio r;
    files[MSG_CRYPT_STATE] = "1,66051,263430\n"; // 010203, 040506

    REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);

    uint8_t packet[46];
    REQUIRE(base64_decode(r.frame + 2, packet, sizeof(packet)) == (6 + 5 + 8));
    const uint8_t nonce[13] = { 1, 2, 3, 4, 5, 6 };
    REQUIRE(memcmp(packet, nonce, 6) == 0);

    // Opened by CCM alone
    uint8_t key[32];
    for (size_t i = 0; i < sizeof(key); i++)
        key[i] = i;
    const std::string extra("OpenRTX textMOK1ABC\0\0\0OK2XYZ\0\0\0", 31);
    struct aes256 aes;
    aes256_init(&aes, key);
    const struct aesCcm ccm = { &aes, nonce, (const uint8_t *)extra.data(),
                                extra.size(), 8 };
    REQUIRE(aesCcm_open(&ccm, packet + 6, 5, packet + 11) == 0);
    REQUIRE(memcmp(packet + 6, "Hello", 5) == 0);
}

TEST_CASE("DMR texts are encrypted in every format", "[crypt]")
{
    Radio r;

    for (const uint8_t transport :
         { SMS_TRANSPORT_DMR, SMS_TRANSPORT_DMR_STANDARD,
           SMS_TRANSPORT_DMR_ETSI, SMS_TRANSPORT_DMR_HYTERA,
           SMS_TRANSPORT_DMR_DEFINED }) {
        REQUIRE(r.seal("Hello", transport, "2308094") == MSG_CRYPT_SEALED);
        struct sms_history_entry entry = {};
        // It comes as the format it was sent in, or as another
        entry.transport = SMS_TRANSPORT_DMR;
        entry.source = OWN_ID;
        entry.destination = OTHER_ID;
        strcpy(entry.text, r.frame);
        msgCrypt_open(&entry);
        REQUIRE(entry.flags == SMS_HISTORY_ENCRYPTED);
        REQUIRE(std::string(entry.text) == "Hello");
    }
}

TEST_CASE("The longest text fits into a message", "[crypt]")
{
    Radio r;
    const std::string text(MSG_CRYPT_TEXT_MAX, 'x');

    REQUIRE(r.seal(text.c_str()) == MSG_CRYPT_SEALED);
    REQUIRE(strlen(r.frame) == MSG_CRYPT_FRAME_MAX);
    struct sms_history_entry entry = r.received();
    msgCrypt_open(&entry);
    REQUIRE(std::string(entry.text) == text);

    REQUIRE(r.seal((text + "x").c_str()) == -EMSGSIZE);
}

TEST_CASE("Nothing goes out in clear by mistake", "[crypt]")
{
    Radio r;

    SECTION("The key is not in the file")
    {
        REQUIRE(r.seal("Hello", SMS_TRANSPORT_M17, "OK4ABC") == -ENOENT);
        REQUIRE(r.seal("Hello", SMS_TRANSPORT_M17, "OK5ABC") == -ENOENT);
        files.erase(MSG_CRYPT_KEYS);
        REQUIRE(r.seal("Hello") == -ENOENT);
        files[MSG_CRYPT_KEYS] = "home,0011\n";
        REQUIRE(r.seal("Hello") == -ENOENT);
    }
    SECTION("The state cannot be written")
    {
        full = true;
        REQUIRE(r.seal("Hello") < 0);
    }
    SECTION("The mode cannot")
    {
        REQUIRE(r.seal("Hello", SMS_TRANSPORT_POCSAG, "1234") == -ENOTSUP);
    }
    SECTION("A line of the contacts cannot be read")
    {
        files[MSG_CONTACTS_FILE] += "Broken,m17\n";
        REQUIRE(r.seal("Hello", SMS_TRANSPORT_M17, "OK6ABC") == -EBADMSG);
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
    }
    SECTION("The contact is there twice")
    {
        files[MSG_CONTACTS_FILE] = "A,m17,OK2XYZ\nB,m17,OK2XYZ,home\n";
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
    }
    SECTION("Another writing of an address with a key")
    {
        // M17 sends what it has no code for as a blank, and nine characters
        files[MSG_CONTACTS_FILE] += "Long,m17,OK2XYZ/P1,home\n";
        for (const char *to : { "OK2XYZ ", "OK2XYZx", "OK2XYZ_", "OK2XYZ/P12" })
            REQUIRE(r.seal("Hello", SMS_TRANSPORT_M17, to) == -EINVAL);
    }
    REQUIRE(strstr(r.frame, "Hello") == nullptr);
}

TEST_CASE("A contact without a key, and with the switch off", "[crypt]")
{
    Radio r;

    REQUIRE(r.seal("Hello", SMS_TRANSPORT_M17, "OK3ABC") == MSG_CRYPT_CLEAR);
    REQUIRE(r.seal("Hello", SMS_TRANSPORT_M17, "OK9ABC") == MSG_CRYPT_CLEAR);
    REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);

    struct sms_history_entry entry = r.received();
    state.settings.msgEncrypt = 0;
    msgCrypt_open(&entry);
    REQUIRE(entry.flags == 0);
    REQUIRE(std::string(entry.text) == r.frame);
    REQUIRE(r.seal("Hello") == MSG_CRYPT_CLEAR);
}

TEST_CASE("A nonce is never used twice", "[crypt]")
{
    Radio r;
    std::set<std::string> seen;

    // The radio keeps nothing in its memory: each time is a restart
    for (int i = 0; i < 300; i++) {
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
        REQUIRE(seen.insert(r.nonce()).second);
    }

    SECTION("When the counter is used up")
    {
        files[MSG_CRYPT_STATE] = "1,5,16777215\n";
        for (int i = 0; i < 3; i++) {
            REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
            REQUIRE(seen.insert(r.nonce()).second);
        }
    }
    SECTION("When the state is lost or damaged")
    {
        files.erase(MSG_CRYPT_STATE);
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
        REQUIRE(seen.insert(r.nonce()).second);
        files[MSG_CRYPT_STATE] = "garbage\n";
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
        REQUIRE(seen.insert(r.nonce()).second);
    }
    SECTION("When the files are copied to another radio")
    {
        const std::string copy = files[MSG_CRYPT_STATE];
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
        REQUIRE(seen.insert(r.nonce()).second);
        chip = 2;
        files[MSG_CRYPT_STATE] = copy;
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
        REQUIRE(seen.insert(r.nonce()).second);
    }
    SECTION("When a message was not written")
    {
        full = true;
        REQUIRE(r.seal("Hello") < 0);
        full = false;
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
        REQUIRE(seen.insert(r.nonce()).second);
    }
}

TEST_CASE("A message is taken once", "[crypt]")
{
    Radio r;
    REQUIRE(r.seal("First") == MSG_CRYPT_SEALED);
    const struct sms_history_entry first = r.received();
    REQUIRE(r.seal("Second") == MSG_CRYPT_SEALED);
    const struct sms_history_entry second = r.received();

    struct sms_history_entry entry = second;
    REQUIRE(msgCrypt_open(&entry));
    REQUIRE(entry.flags == SMS_HISTORY_ENCRYPTED);
    const std::string known = files[MSG_CRYPT_STATE];

    SECTION("an older one is refused, however often it comes")
    {
        for (int i = 0; i < 3; i++) {
            entry = first;
            REQUIRE(msgCrypt_open(&entry));
            REQUIRE(entry.flags
                    == (SMS_HISTORY_ENCRYPTED | SMS_HISTORY_REPLAYED));
            REQUIRE(std::string(entry.text) == first.text);
        }
    }
    SECTION("the last one again is neither shown nor called an old copy")
    {
        for (int i = 0; i < 3; i++) {
            entry = second;
            REQUIRE_FALSE(msgCrypt_open(&entry));
            REQUIRE(entry.flags == SMS_HISTORY_ENCRYPTED);
        }
        // Nor does it open the door for the one before
        entry = first;
        REQUIRE(msgCrypt_open(&entry));
        REQUIRE((entry.flags & SMS_HISTORY_REPLAYED) != 0);
    }
    REQUIRE(files[MSG_CRYPT_STATE] == known);

    // Sending does not lose what was heard
    REQUIRE(r.seal("Third") == MSG_CRYPT_SEALED);
    const struct sms_history_entry third = r.received();
    entry = second;
    REQUIRE_FALSE(msgCrypt_open(&entry));

    // Once there is a newer one, the last one is old too
    entry = third;
    REQUIRE(msgCrypt_open(&entry));
    REQUIRE(entry.flags == SMS_HISTORY_ENCRYPTED);
    entry = second;
    REQUIRE(msgCrypt_open(&entry));
    REQUIRE((entry.flags & SMS_HISTORY_REPLAYED) != 0);
}

TEST_CASE("Only the very same frame passes for a repetition", "[crypt]")
{
    Radio r;
    REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
    const struct sms_history_entry good = r.received();
    struct sms_history_entry entry = good;
    REQUIRE(msgCrypt_open(&entry));

    SECTION("changed, with the counter of the last one")
    {
        entry = good;
        entry.text[12] = (entry.text[12] == 'A') ? 'B' : 'A';
        REQUIRE(msgCrypt_open(&entry));
        REQUIRE((entry.flags & SMS_HISTORY_UNREADABLE) != 0);
    }
    SECTION("under another name")
    {
        entry = r.received("OK9BAD");
        REQUIRE(msgCrypt_open(&entry));
        REQUIRE((entry.flags & SMS_HISTORY_UNREADABLE) != 0);
    }
    SECTION("when it could not be written that it came, it is still new")
    {
        REQUIRE(r.seal("Again") == MSG_CRYPT_SEALED);
        const struct sms_history_entry next = r.received();
        entry = next;
        full = true;
        REQUIRE(msgCrypt_open(&entry));
        REQUIRE((entry.flags & SMS_HISTORY_REPLAYED) != 0);
        full = false;
        entry = next;
        REQUIRE(msgCrypt_open(&entry));
        REQUIRE(std::string(entry.text) == "Again");
    }
}

TEST_CASE("Many senders are remembered, the last ones", "[crypt]")
{
    Radio r;
    struct sms_history_entry last[20];

    for (int i = 0; i < 20; i++) {
        const std::string mine = files[MSG_CRYPT_STATE];
        files.erase(MSG_CRYPT_STATE); // Another radio sends
        REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
        last[i] = r.received();
        files[MSG_CRYPT_STATE] = mine;
        struct sms_history_entry entry = last[i];
        msgCrypt_open(&entry);
        REQUIRE(entry.flags == SMS_HISTORY_ENCRYPTED);
    }
    for (int i = 4; i < 20; i++) {
        struct sms_history_entry entry = last[i];
        REQUIRE_FALSE(msgCrypt_open(&entry));
    }
}

TEST_CASE("What is not right does not open", "[crypt]")
{
    Radio r;
    constexpr uint8_t BAD = SMS_HISTORY_ENCRYPTED | SMS_HISTORY_UNREADABLE;
    REQUIRE(r.seal("Hello") == MSG_CRYPT_SEALED);
    struct sms_history_entry entry = r.received();

    SECTION("Another key")
    {
        files[MSG_CRYPT_KEYS] = WORK;
    }
    SECTION("No key")
    {
        files.erase(MSG_CRYPT_KEYS);
    }
    SECTION("Sent again under another callsign")
    {
        entry = r.received("OK7ABC");
    }
    SECTION("Sent on to another station")
    {
        entry = r.received("OK1ABC", "OK7ABC");
    }
    SECTION("In another mode")
    {
        entry.transport = SMS_TRANSPORT_DMR;
    }
    SECTION("A letter changed")
    {
        entry.text[12] = (entry.text[12] == 'A') ? 'B' : 'A';
    }
    SECTION("Cut")
    {
        entry.text[10] = '\0';
    }
    SECTION("No frame at all")
    {
        strcpy(entry.text, "~E hello");
    }
    const std::string text = entry.text;
    msgCrypt_open(&entry);
    REQUIRE(entry.flags == BAD);
    REQUIRE(std::string(entry.text) == text);
}

TEST_CASE("The names of the keys, one after the other", "[crypt]")
{
    Radio r;
    char name[MSG_KEY_SIZE] = "";

    msgCrypt_nextKey(name, true);
    REQUIRE(std::string(name) == "work");
    msgCrypt_nextKey(name, true);
    REQUIRE(std::string(name) == "home");
    msgCrypt_nextKey(name, true);
    REQUIRE(std::string(name) == "");
    msgCrypt_nextKey(name, false);
    REQUIRE(std::string(name) == "home");
    files.erase(MSG_CRYPT_KEYS);
    msgCrypt_nextKey(name, true);
    REQUIRE(std::string(name) == "");
}
