/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <string>

#include "relay_radio.hpp"

#include "core/fs.h"
#include "core/gateway.h"
#include "core/log.h"
#include "core/msg_contacts.h"
#include "core/net_services.h"
#include "core/sat_track.h"
#include "interfaces/cps_io.h"
#include "peripherals/uid.h"

static constexpr uint32_t OWN_ID = 2308093;
static constexpr uint32_t OTHER_ID = 2308094;
static constexpr freq_t AWAY_FREQUENCY = 434000000;

static std::string contactsFile;
static channel_t memoryChannel;
static bool satellite = false;

/*
 * The contacts are a text in the memory, the codeplug one channel.
 */
struct fsFile {
    size_t at;
};
static struct fsFile file;

extern "C" {
int fs_open(struct fsFile **f, const char *path, const uint8_t)
{
    if (strcmp(path, MSG_CONTACTS_FILE) != 0)
        return -ENOENT;
    file.at = 0;
    *f = &file;
    return 0;
}

int fs_close(struct fsFile *)
{
    return 0;
}

int fs_read(struct fsFile *f, void *buf, const size_t len)
{
    const size_t n = contactsFile.copy((char *)buf, len, f->at);
    f->at += n;
    return (int)n;
}

int fs_write(struct fsFile *, const void *, const size_t)
{
    return -EIO;
}

int fs_seek(struct fsFile *, const uint32_t)
{
    return -EIO;
}

int fs_size(struct fsFile *)
{
    return (int)contactsFile.size();
}

int fs_mkdir(const char *)
{
    return -EIO;
}

bool satTrack_running(void)
{
    return satellite;
}

uint32_t uid_get(void)
{
    return 1;
}

uint32_t netServices_random(void)
{
    return 1;
}

int fs_rename(const char *, const char *)
{
    return -EIO;
}

int fs_stat(const char *, struct fsInfo *)
{
    return -ENOENT;
}

int cps_readChannel(channel_t *channel, uint16_t pos)
{
    if (pos != 0)
        return -1;
    *channel = memoryChannel;
    return 0;
}

bool ui_pushEvent(const uint8_t, const uint32_t)
{
    return true;
}

void log_write(const enum logLevel, const char *, const char *, ...)
{
}
}

struct Gateway : RelayRadio {
    std::vector<uint8_t> requests; ///< Transmissions asked for.
    std::vector<uint8_t> modes;    ///< In which mode.
    bool answers = true;           ///< The mode says when it is done.

    Gateway()
    {
        contactsFile = "name,mode,address\n"
                       "Peter,aprs,OM1ABC\n"
                       "Relay,m17,OK2XYZ\n"
                       "relay,pocsag,1234\n";
        memset(&memoryChannel, 0, sizeof(memoryChannel));
        memoryChannel.mode = OPMODE_DMR;
        memoryChannel.rx_frequency = AWAY_FREQUENCY;
        memoryChannel.tx_frequency = AWAY_FREQUENCY;
        state.settings.gateway = RELAY_ALWAYS;
        state.settings.gatewayChannel = 0;
        state.channel.mode = OPMODE_POCSAG;
        state.channel.rx_frequency = rxFrequency;
        state.channel.tx_frequency = rxFrequency;
        state.smsTxRequest = SMS_TX_REQUEST_NONE;
        run = [this](const uint32_t t) { step(t); };
        pass(100);
    }

    ~Gateway()
    {
        state.settings.gateway = RELAY_OFF;
        transmitting = false;
        pass(100);
    }

    void step(const uint32_t t)
    {
        gateway_run(t);
        // The rtx thread: the mode in use transmits the message
        if (state.smsTxRequest != SMS_TX_REQUEST_NONE) {
            requests.push_back(state.smsTxRequest);
            modes.push_back(state.channel.mode);
            state.smsTxRequest = SMS_TX_REQUEST_NONE;
            key(sendMs);
            wasSending = true;
        }
        if (wasSending && !transmitting) {
            wasSending = false;
            if (answers)
                status.smsTxGeneration++;
        }
    }

    void receive(const uint8_t transport, const char *text,
                 const char *from = "OK1ABD", const uint32_t id = OTHER_ID)
    {
        struct sms_history_entry entry = {};

        entry.transport = transport;
        entry.source = id;
        entry.destination = (transport == SMS_TRANSPORT_POCSAG) ? 777 : OWN_ID;
        strncpy(entry.source_call, from, sizeof(entry.source_call) - 1);
        strncpy(entry.text, text, sizeof(entry.text) - 1);
        entry.text_length = strlen(entry.text);
        gateway_received(&entry, now);
    }

    bool wasSending = false;
};

TEST_CASE("A page goes on to M17 and the radio comes back", "[gateway]")
{
    Gateway g;
    const freq_t frequency = state.channel.rx_frequency;

    g.sendMs = 1500;
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    g.pass(2000);
    REQUIRE(g.requests.size() == 1);
    REQUIRE(g.requests[0] == SMS_TX_REQUEST_M17);
    REQUIRE(g.modes[0] == OPMODE_M17);
    REQUIRE(std::string(state.m17SmsDestination) == "OK2XYZ");
    REQUIRE(std::string(state.m17SmsText) == ">777 Hello there");
    g.pass(60000);
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
    REQUIRE(state.channel.rx_frequency == frequency);
    REQUIRE(g.requests.size() == 1);
}

TEST_CASE("An M17 text goes on to a pager, cut", "[gateway]")
{
    Gateway g;

    g.sendMs = 1500;
    state.channel.mode = OPMODE_M17;
    g.receive(SMS_TRANSPORT_M17, "A message with a good number of letters");
    g.pass(10000);
    REQUIRE(g.requests.size() == 1);
    REQUIRE(g.requests[0] == SMS_TX_REQUEST_POCSAG);
    REQUIRE(state.messengerDestination == 1234);
    REQUIRE(std::string(state.messengerText)
            == ">OK1ABD A message with a good number of ");
}

TEST_CASE("To DMR it needs a memory channel", "[gateway]")
{
    Gateway g;
    const freq_t frequency = state.channel.rx_frequency;

    g.sendMs = 1500;
    contactsFile = "Relay,dmr-etsi,2308095\n";
    SECTION("Without")
    {
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(130000);
        REQUIRE(g.requests.empty());
    }
    SECTION("With")
    {
        state.settings.gatewayChannel = 1;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(1500);
        REQUIRE(g.requests.size() == 1);
        REQUIRE(g.requests[0] == SMS_TX_REQUEST_DMR);
        REQUIRE(state.channel.rx_frequency == AWAY_FREQUENCY);
        REQUIRE(state.dmrSmsDestination == 2308095);
        g.pass(30000);
    }
    SECTION("Receive only")
    {
        memoryChannel.rx_only = true;
        state.settings.gatewayChannel = 1;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(130000);
        REQUIRE(g.requests.empty());
    }
    SECTION("No such channel")
    {
        state.settings.gatewayChannel = 2;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(130000);
        REQUIRE(g.requests.empty());
    }
    REQUIRE(state.channel.rx_frequency == frequency);
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
}

TEST_CASE("Nothing encrypted goes through the gateway", "[gateway]")
{
    Gateway g;

    SECTION("To a contact with a key")
    {
        contactsFile = "Relay,m17,OK2XYZ,home\n";
        state.settings.msgEncrypt = 1;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(130000);
        state.settings.msgEncrypt = 0;
        REQUIRE(g.requests.empty());
    }
    SECTION("To a contact whose key stands in another line")
    {
        contactsFile = "Relay,m17,OK2XYZ\nPeter,m17,OK2XYZ,home\n";
        state.settings.msgEncrypt = 1;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(130000);
        state.settings.msgEncrypt = 0;
        REQUIRE(g.requests.empty());
    }
    SECTION("With a line of the contacts that cannot be read")
    {
        contactsFile = "Relay,m17,OK2XYZ\nPeter,m17\n";
        state.settings.msgEncrypt = 1;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(130000);
        state.settings.msgEncrypt = 0;
        REQUIRE(g.requests.empty());
    }
    SECTION("A text that was encrypted")
    {
        struct sms_history_entry entry = {};
        entry.transport = SMS_TRANSPORT_POCSAG;
        entry.flags = SMS_HISTORY_ENCRYPTED;
        strcpy(entry.text, "Hello there");
        gateway_received(&entry, g.now);
        // And one the radio did not even try to read
        g.receive(SMS_TRANSPORT_POCSAG, "~EAAECAwQFBg");
        g.pass(130000);
        REQUIRE(g.requests.empty());
    }
}

TEST_CASE("The gateway does not transmit while TX is inhibited", "[gateway]")
{
    Gateway g;
    const int inhibit = GENERATE(0, 1, 2, 3, 4, 5, 6, 7, 8);
    CAPTURE(inhibit);

    switch (inhibit) {
        case 0:
            state.channel.rx_only = true;
            break;
        case 1:
            state.txDisable = true;
            break;
        case 2:
            state.uiTxDisable = true;
            break;
        case 3:
            g.status.txDisable = 1;
            break;
        case 4:
            g.status.uiTxDisable = 1;
            break;
        case 5:
            g.status.txRepliesOnly = 1;
            break;
        case 6:
            state.scopeActive = true;
            break;
        case 7:
            state.scanReport.state = 1;
            break;
        default:
            state.settings.dualWatch = 1;
            break;
    }
    const bool txDisable = state.txDisable;
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    g.pass(130000);
    REQUIRE(g.requests.empty());
    REQUIRE(g.onAir == 0);
    // It stays where it is, and lifts nothing
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
    REQUIRE(state.txDisable == txDisable);
}

TEST_CASE("An inhibit in the other mode brings the radio back", "[gateway]")
{
    Gateway g;

    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    SECTION("Before the transmission")
    {
        while (state.channel.mode == OPMODE_POCSAG)
            g.pass(20);
        state.txDisable = true;
        g.pass(1000);
        REQUIRE(g.requests.empty());
    }
    SECTION("While it transmits")
    {
        g.sendMs = 10000;
        while (!g.transmitting)
            g.pass(20);
        g.pass(500);
        state.txDisable = true;
        g.pass(100);
        REQUIRE_FALSE(g.transmitting);
    }
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
}

TEST_CASE("The gateway waits for the other channel", "[gateway]")
{
    Gateway g;

    g.sendMs = 1500;
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    while (state.channel.mode == OPMODE_POCSAG)
        g.pass(20);
    g.busy = true;
    g.pass(5500);
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
    REQUIRE(g.requests.empty());
    g.busy = false;
    g.pass(20000);
    REQUIRE(g.requests.size() == 1);
}

TEST_CASE("A mode that never ends does not keep the radio", "[gateway]")
{
    Gateway g;

    g.answers = false;
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    g.pass(40000);
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
    REQUIRE(g.requests.size() == 1);
}

TEST_CASE("A channel changed by the user stays", "[gateway]")
{
    Gateway g;

    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    while (state.channel.mode == OPMODE_POCSAG)
        g.pass(20);
    state.channel.mode = OPMODE_FM;
    state.channel.rx_frequency = 145000000;
    g.pass(40000);
    REQUIRE(state.channel.rx_frequency == 145000000);
    REQUIRE(state.channel.mode == OPMODE_FM);
}

TEST_CASE("The user gets the channel back at once", "[gateway]")
{
    Gateway g;
    const bool sending = GENERATE(false, true);
    CAPTURE(sending);

    g.sendMs = 10000;
    state.settings.gatewayChannel = 1;
    contactsFile = "Relay,dmr,2308094\n";
    strcpy(state.channel.name, "Home");
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    REQUIRE_FALSE(gateway_isAway());
    while ((state.channel.mode == OPMODE_POCSAG)
           || (sending && !g.transmitting))
        g.pass(20);
    REQUIRE(gateway_isAway());

    gateway_comeBack();
    REQUIRE_FALSE(gateway_isAway());
    REQUIRE(state.channel.rx_frequency == g.rxFrequency);
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
    REQUIRE(std::string(state.channel.name) == "Home");
    REQUIRE_FALSE(g.transmitting);

    // What the user does then is not undone
    state.channel.rx_frequency = AWAY_FREQUENCY;
    state.channel.tx_frequency = AWAY_FREQUENCY;
    g.pass(5000);
    REQUIRE(state.channel.rx_frequency == AWAY_FREQUENCY);
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
    // Cut off it is not sent again, not begun it is
    g.pass(20000);
    REQUIRE(g.requests.size() == 1);
}

TEST_CASE("The gateway and the messenger", "[gateway]")
{
    Gateway g;

    g.sendMs = 1500;
    SECTION("The user has not left the messenger after sending")
    {
        // The UI goes back to FM on the main screen
        state.smsReturnMode = OPMODE_FM;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(10000);
        REQUIRE(g.requests.size() == 1);
        REQUIRE(state.channel.mode == OPMODE_POCSAG);
        REQUIRE(state.smsReturnMode == OPMODE_FM);
    }
    SECTION("A message of the user waits to be sent")
    {
        g.status.smsTxRequest = SMS_TX_REQUEST_POCSAG;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(5000);
        REQUIRE(state.channel.mode == OPMODE_POCSAG);
        REQUIRE(g.requests.empty());
        g.status.smsTxRequest = SMS_TX_REQUEST_NONE;
        g.pass(5000);
        REQUIRE(g.requests.size() == 1);
    }
    SECTION("What the gateway gave up is not sent later")
    {
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        while (g.requests.empty())
            g.pass(20);
        // Its mode still waits for the channel
        g.transmitting = false;
        g.status.smsTxRequest = SMS_TX_REQUEST_M17;
        gateway_comeBack();
        REQUIRE(g.status.smsTxRequest == SMS_TX_REQUEST_NONE);
    }
    SECTION("A satellite is followed: its shift is not for this channel")
    {
        satellite = true;
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
        g.pass(5000);
        satellite = false;
        REQUIRE(g.requests.empty());
    }
}

TEST_CASE("The gateway tells when it is on the other channel", "[gateway]")
{
    Gateway g;

    g.sendMs = 1500;
    REQUIRE(gateway_isAway() == false);
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    g.pass(2000);
    REQUIRE(state.channel.mode == OPMODE_M17);
    REQUIRE(gateway_isAway());
    g.pass(60000);
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
    REQUIRE(gateway_isAway() == false);
}

TEST_CASE("The gateway waits while a schedule has the radio", "[gateway]")
{
    Gateway g;

    g.sendMs = 1500;
    state.scheduleAway = true;
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    g.pass(10000);
    REQUIRE(g.requests.empty());
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
    REQUIRE(gateway_isAway() == false);

    state.scheduleAway = false;
    g.pass(5000);
    REQUIRE(g.requests.size() == 1);
    g.pass(60000);
    REQUIRE(state.channel.mode == OPMODE_POCSAG);
}

TEST_CASE("Text of gateways", "[gateway]")
{
    REQUIRE(gateway_isMarked(">OK1ABC hello"));
    REQUIRE(gateway_isMarked(">2308093 hello"));
    REQUIRE(gateway_isMarked(">OK1ABC-7 hello"));
    REQUIRE_FALSE(gateway_isMarked("hello"));
    REQUIRE_FALSE(gateway_isMarked("> hello"));
    REQUIRE_FALSE(gateway_isMarked(">hello"));
    REQUIRE_FALSE(gateway_isMarked(">averyverylongword hello"));
    REQUIRE_FALSE(gateway_isMarked(""));
}

TEST_CASE("The gateway sends a text on once", "[gateway]")
{
    Gateway g;

    g.sendMs = 1500;
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    g.pass(10000);
    REQUIRE(g.requests.size() == 1);

    SECTION("From another gateway like this one")
    {
        g.receive(SMS_TRANSPORT_POCSAG, ">OK1ABC Another text");
    }
    SECTION("Back from a gateway of another kind")
    {
        g.receive(SMS_TRANSPORT_POCSAG, "gw: Hello there /2");
    }
    SECTION("The page repeated")
    {
        g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    }
    SECTION("The own station")
    {
        g.receive(SMS_TRANSPORT_APRS, "Something new", "OK1ABC-7");
        g.receive(SMS_TRANSPORT_M17, "Something new", "OK1ABC");
        g.receive(SMS_TRANSPORT_DMR, "Something new", "", OWN_ID);
    }
    SECTION("No messages")
    {
        g.receive(SMS_TRANSPORT_WEATHER, "Storm", "OK0XYZ");
        g.receive(SMS_TRANSPORT_MESH, "ACK of #3 (1h)");
    }
    g.pass(130000);
    REQUIRE(g.requests.size() == 1);

    g.receive(SMS_TRANSPORT_POCSAG, "Something else");
    g.pass(10000);
    REQUIRE(g.requests.size() == 2);
}

TEST_CASE("The gateway keeps to the share of time", "[gateway]")
{
    Gateway g;

    // 1 % of five minutes: 3 s, less than two messages
    state.settings.relayShare = SCRIPT_TX_1_PERCENT;
    g.sendMs = 2000;
    g.receive(SMS_TRANSPORT_POCSAG, "Message one");
    g.receive(SMS_TRANSPORT_POCSAG, "Message two");
    g.receive(SMS_TRANSPORT_POCSAG, "Message three");
    g.pass(60000);
    REQUIRE(g.requests.size() == 1);
}

TEST_CASE("The gateway is off by default and after the power-on", "[gateway]")
{
    Gateway g;

    REQUIRE(default_settings.gateway == RELAY_OFF);
    state.settings.gateway = RELAY_ONCE;
    gateway_init();
    REQUIRE(state.settings.gateway == RELAY_OFF);
    g.receive(SMS_TRANSPORT_POCSAG, "Hello there");
    g.pass(10000);
    REQUIRE(g.requests.empty());
}
