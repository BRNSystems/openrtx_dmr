/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cmath>
#include <string>
#include <vector>

#include "core/audio_loop.h"
#include "core/audio_path.h"
#include "core/fm_rxid.h"
#include "protocols/data/mdc1200.h"
#include "protocols/data/same.h"

/* Audio loop and paths, simulated */

static audioLoopTap listener;
static bool running;   // Our loop runs
static bool otherUser; // The recorder or the USB sound card has it
static bool pathDenied;
static int openPaths;
static int requests;
static uint8_t dataId; // The settings
static bool dtmf;
static uint8_t alerts;
static uint8_t marine;

void audioLoop_setListener(audioLoopTap fn)
{
    listener = fn;
}
int audioLoop_start(const enum audioLoopUser user, const pathId in,
                    const pathId out, const uint32_t rate, audioLoopTap)
{
    REQUIRE(user == AUDIO_LOOP_FM_RX);
    REQUIRE(in == 7);
    REQUIRE(out < 0);
    REQUIRE(rate == 8000);
    if (otherUser)
        return -EBUSY;
    running = true;
    return 0;
}
void audioLoop_stop(const enum audioLoopUser user)
{
    REQUIRE(user == AUDIO_LOOP_FM_RX);
    running = false;
}
bool audioLoop_running(const enum audioLoopUser)
{
    return running;
}
bool audioLoop_busy(void)
{
    return otherUser;
}
pathId audioPath_request(enum AudioSource source, enum AudioSink sink,
                         enum AudioPriority prio)
{
    requests++;
    REQUIRE(source == SOURCE_RTX);
    REQUIRE(sink == SINK_MCU);
    REQUIRE(prio == PRIO_BEEP);
    if (pathDenied)
        return -1;
    openPaths++;
    return 7;
}
void audioPath_release(const pathId id)
{
    REQUIRE(id == 7);
    openPaths--;
}

/* The receiver */

struct Receiver {
    uint32_t now = 0xFFFFF000; // Wraps during the test
    double phase = 0.0;

    Receiver()
    {
        fmRxId_stop();
        listener = nullptr;
        running = otherUser = pathDenied = false;
        openPaths = requests = 0;
        dataId = FM_DATA_ID_OFF;
        alerts = SAME_RX_OFF;
        marine = MARINE_RX_OFF;
        dtmf = false;
    }

    ~Receiver()
    {
        fmRxId_stop();
        REQUIRE(openPaths == 0);
        REQUIRE(listener == nullptr);
    }

    /// Audio of a tone, 0 for silence, in blocks as the loop gives them.
    void tone(const double hz, const int ms, const bool signal = true,
              const double rate = 8000.0)
    {
        std::vector<int16_t> block(rate / 50);
        for (int t = 0; t < ms; t += 20) {
            for (int16_t &sample : block) {
                phase += 2.0 * M_PI * hz / rate;
                sample = (hz > 0.0) ? 8000.0 * std::sin(phase) : 0.0;
            }
            if ((running || otherUser) && (listener != nullptr))
                listener(block.data(), block.size());
            fmRxId_update(SELCALL_CCIR, dataId, alerts, marine, dtmf, signal,
                          now);
            now += 20;
        }
    }

    void sendId(const char *id, const double rate = 8000.0)
    {
        struct rogerNote note;
        for (size_t i = 0; selcall_note(SELCALL_CCIR, id, i, &note); i++)
            tone(note.freqHz, note.ms, true, rate);
        tone(0.0, 60, true, rate);
    }

    std::string id()
    {
        char text[FM_RXID_BYTES];
        fmRxId_get(text);
        return text;
    }
};

TEST_CASE("FM caller ID is shown for its over", "[fm][selcall]")
{
    Receiver rx;
    rx.tone(0.0, 100, false);
    REQUIRE(running);
    REQUIRE(rx.id() == "");

    rx.sendId("12234");
    REQUIRE(rx.id() == "12234");

    // A long over, a fade, and the time after it
    rx.tone(0.0, 30000);
    rx.tone(0.0, 500, false);
    rx.tone(0.0, 1000);
    REQUIRE(rx.id() == "12234");
    rx.tone(0.0, FM_RXID_SHOW_MS - 1000, false);
    REQUIRE(rx.id() == "12234");

    SECTION("until its time is over")
    {
        rx.tone(0.0, 2000, false);
        REQUIRE(rx.id() == "");
    }
    SECTION("until somebody else talks")
    {
        rx.tone(0.0, 20);
        REQUIRE(rx.id() == "");
    }
    SECTION("until the radio transmits")
    {
        fmRxId_stop();
        REQUIRE(rx.id() == "");
        REQUIRE_FALSE(running);
        REQUIRE(openPaths == 0);
    }
}

TEST_CASE("FM caller ID gives the audio to others and listens on",
          "[fm][selcall]")
{
    Receiver rx;
    rx.tone(0.0, 100, false);
    REQUIRE(running);

    // The recorder takes the loop
    running = false;
    otherUser = true;
    rx.tone(0.0, 100);
    REQUIRE(openPaths == 0);
    rx.sendId("54321");
    REQUIRE(rx.id() == "54321");
    rx.sendId("90210", 16000.0);
    REQUIRE(rx.id() == "90210");

    // ... and gives it back
    otherUser = false;
    rx.tone(0.0, 3000);
    REQUIRE(running);
    rx.sendId("11111");
    REQUIRE(rx.id() == "11111");
}

TEST_CASE("FM caller ID without audio tries again, not all the time",
          "[fm][selcall]")
{
    Receiver rx;
    pathDenied = true;
    rx.tone(0.0, 10000, false);
    REQUIRE(requests == 5);
    pathDenied = false;
    rx.tone(0.0, 2100, false);
    REQUIRE(running);
    REQUIRE(openPaths == 1);
}

TEST_CASE("FM caller ID off takes nothing", "[fm][selcall]")
{
    Receiver rx;
    fmRxId_update(SELCALL_OFF, dataId, alerts, marine, dtmf, true, 0);
    fmRxId_update(SELCALL_COUNT, dataId, alerts, marine, dtmf, true, 100);
    REQUIRE(requests == 0);
    REQUIRE(listener == nullptr);

    // Another standard starts again
    fmRxId_update(SELCALL_CCIR, dataId, alerts, marine, dtmf, true, 200);
    REQUIRE(running);
    fmRxId_update(SELCALL_ZVEI1, dataId, alerts, marine, dtmf, true, 220);
    REQUIRE(running);
    REQUIRE(openPaths == 1);
    REQUIRE(requests == 2);
}

/// The audio of an MDC1200 packet, a bit of 1800 Hz where the bits change.
static std::vector<int16_t> mdcBurst(const struct mdc1200Packet &packet)
{
    uint8_t bits[8 + MDC1200_BYTES] = { 0x55, 0x55, 0x55, 0x07,
                                        0x09, 0x2A, 0x44, 0x6F };
    mdc1200_encode(&packet, bits + 8);
    std::vector<int16_t> audio(500);
    double phase = 0.0;
    for (size_t i = 0; (i * 3) < (sizeof(bits) * 8 * 20); i++) {
        const size_t n = (i * 3) / 20;
        const bool bit = ((bits[n / 8] << (n % 8)) & 0x80) != 0;
        const bool before =
            (n > 0) && (((bits[(n - 1) / 8] << ((n - 1) % 8)) & 0x80) != 0);
        phase += 2.0 * M_PI * ((bit != before) ? 1800.0 : 1200.0) / 8000.0;
        audio.push_back(8000.0 * std::sin(phase));
    }
    audio.resize(((audio.size() / 160) + 2) * 160);
    return audio;
}

TEST_CASE("FM caller ID sent as data", "[fm][msk]")
{
    Receiver rx;
    dataId = FM_DATA_ID_BOTH;
    rx.tone(0.0, 100, false);

    const auto send = [&rx](const struct mdc1200Packet &packet) {
        const std::vector<int16_t> audio = mdcBurst(packet);
        for (size_t i = 0; i < audio.size(); i += 160)
            listener(audio.data() + i, 160);
        rx.tone(0.0, 20);
    };
    send({ 0x0A1F, MDC1200_OP_PTT_ID, 0x80 });
    REQUIRE(rx.id() == "0A1F");
    REQUIRE_FALSE(fmRxId_takeEmergency());

    // An emergency stays for its over, whatever ID ends it
    send({ 0x0A1F, MDC1200_OP_EMERGENCY, 0x00 });
    REQUIRE(rx.id() == "0A1F EMERG");
    REQUIRE(fmRxId_takeEmergency());
    REQUIRE_FALSE(fmRxId_takeEmergency());
    send({ 0x0A1F, MDC1200_OP_PTT_ID, 0x00 });
    REQUIRE(rx.id() == "0A1F EMERG");
    send({ 0x0A1E, MDC1200_OP_PTT_ID, 0x00 });
    REQUIRE(rx.id() == "0A1E");

    // 5 tones are heard at the same time
    rx.sendId("12345");
    REQUIRE(rx.id() == "12345");

    // Data alone keeps the audio open
    fmRxId_update(SELCALL_OFF, FM_DATA_ID_MDC1200, alerts, marine, dtmf, true,
                  rx.now);
    REQUIRE(running);
    fmRxId_update(SELCALL_OFF, FM_DATA_ID_OFF, alerts, marine, dtmf, true,
                  rx.now);
    REQUIRE_FALSE(running);
}

/// A burst of a weather alert, with a sine whose phase goes on.
static std::vector<int16_t> alertBurst(const std::string &header)
{
    const std::string bytes = std::string(16, '\xAB') + header;
    std::vector<int16_t> audio;
    double phase = 0.0;

    for (size_t i = 0; i < (bytes.size() * 8 * 15.36); i++) {
        const size_t n = i / 15.36;
        const bool bit = ((bytes[n / 8] >> (n % 8)) & 1) != 0;
        phase += 2.0 * M_PI * (bit ? 2083.3 : 1562.5) / 8000.0;
        audio.push_back(8000.0 * std::sin(phase));
    }
    audio.resize(((audio.size() / 160) + 50) * 160);
    return audio;
}

TEST_CASE("Weather alerts in FM", "[fm][same]")
{
    char text[68];
    char sender[10];
    Receiver rx;
    alerts = SAME_RX_WARNINGS;
    fmRxId_update(SELCALL_OFF, FM_DATA_ID_OFF, alerts, marine, dtmf, true, 0);
    REQUIRE(running);

    const auto send = [](const std::string &header, const int times) {
        const std::vector<int16_t> audio = alertBurst(header);
        for (int n = 0; n < times; n++) {
            for (size_t i = 0; i < audio.size(); i += 160)
                listener(audio.data() + i, 160);
        }
    };

    const std::string tornado = "ZCZC-WXR-TOR-039173+0030-1591829-KCLE/NWS-";
    send(tornado, 1);
    REQUIRE_FALSE(fmRxId_takeAlert("", text, sizeof(text), sender, 10));
    send(tornado, 2);
    REQUIRE(fmRxId_takeAlert("", text, sizeof(text), sender, sizeof(sender)));
    REQUIRE(std::string(text) == "Tornado Warning: OH173, 0:30 from 18:29 UTC");
    REQUIRE(std::string(sender) == "KCLE/NWS");
    REQUIRE_FALSE(fmRxId_takeAlert("", text, sizeof(text), sender, 10));

    // Another county than the one wanted
    send("ZCZC-WXR-TOA-039173+0030-1591829-KCLE/NWS-", 3);
    REQUIRE_FALSE(fmRxId_takeAlert("39051", text, sizeof(text), sender, 10));

    // Only one of three came through
    send("ZCZC-WXR-SVR-039173+0100-1591829-KCLE/NWS-", 1);
    std::vector<int16_t> silence(160);
    for (int i = 0; i < 400; i++)
        listener(silence.data(), silence.size());
    REQUIRE(fmRxId_takeAlert("", text, sizeof(text), sender, sizeof(sender)));
    REQUIRE(std::string(text).substr(0, 9) == "? Severe ");

    // A test is shown only when asked for
    const std::string test = "ZCZC-WXR-RWT-039173+0100-1591700-KCLE/NWS-";
    send(test, 3);
    REQUIRE_FALSE(fmRxId_takeAlert("", text, sizeof(text), sender, 10));
    alerts = SAME_RX_ALL;
    fmRxId_update(SELCALL_OFF, FM_DATA_ID_OFF, alerts, marine, dtmf, true,
                  100);
    send(test, 3);
    REQUIRE(fmRxId_takeAlert("", text, sizeof(text), sender, sizeof(sender)));
    REQUIRE(std::string(text).substr(0, 20) == "Required Weekly Test");

    fmRxId_update(SELCALL_OFF, FM_DATA_ID_OFF, SAME_RX_OFF, marine,
                  false, true, 200);
    REQUIRE_FALSE(running);
    REQUIRE_FALSE(fmRxId_takeAlert("", text, sizeof(text), sender, 10));
}

/// Audio of a DSC sequence, a 1 the lower tone, without the dots before it.
static std::vector<int16_t> shipBurst(const std::vector<uint8_t> &call)
{
    std::vector<uint8_t> info(call);
    uint8_t check = 0;
    for (const uint8_t symbol : call)
        check ^= symbol;
    info.insert(info.begin(), call[0]);
    info.push_back(check);

    std::vector<uint8_t> first(6, 125);
    std::vector<uint8_t> second = { 111, 110, 109, 108, 107, 106, 105, 104 };
    first.insert(first.end(), info.begin(), info.end());
    first.push_back(call.back());
    first.push_back(call.back());
    second.insert(second.end(), info.begin(), info.end());

    std::vector<bool> bits;
    for (size_t i = 0; i < (first.size() * 2); i++) {
        const uint8_t symbol = ((i % 2) == 0) ? first[i / 2] : second[i / 2];
        const int zeros = 7 - __builtin_popcount(symbol);
        for (int bit = 0; bit < 7; bit++)
            bits.push_back((symbol >> bit) & 1);
        for (int bit = 2; bit >= 0; bit--)
            bits.push_back((zeros >> bit) & 1);
    }

    std::vector<int16_t> audio;
    double phase = 0.0;
    for (size_t i = 0; i < (bits.size() * 20 / 3); i++) {
        phase += 2.0 * M_PI * (bits[i * 3 / 20] ? 1300.0 : 2100.0) / 8000.0;
        audio.push_back(8000.0 * std::sin(phase));
    }
    audio.resize(((audio.size() / 160) + 2) * 160);
    return audio;
}

TEST_CASE("Data of ships in FM", "[fm][dsc]")
{
    struct dscCall call;
    Receiver rx;
    marine = MARINE_RX_BOTH;
    rx.tone(0.0, 100);
    REQUIRE(running);

    const auto send = [](const std::vector<uint8_t> &symbols) {
        const std::vector<int16_t> audio = shipBurst(symbols);
        for (size_t i = 0; i < audio.size(); i += 160)
            listener(audio.data() + i, 160);
    };

    // The example of ETSI EN 300 698, annex C: beside the caller IDs
    send({ 121, 92, 44, 3, 80, 75, 127 });
    REQUIRE_FALSE(fmRxId_takeCall(&call));
    rx.tone(0.0, 20);
    REQUIRE(rx.id() == "9244038075");

    const std::vector<uint8_t> distress = { 112, 0,  1,  23, 45, 60, 107, 5,
                                            0,   50, 14, 25, 12, 34, 100, 127 };
    send(distress);
    REQUIRE(fmRxId_takeCall(&call));
    REQUIRE(std::string(call.self) == "000123456");
    REQUIRE(call.hasPosition);
    REQUIRE_FALSE(fmRxId_takeCall(&call));

    // Only what is asked for
    marine = MARINE_RX_ATIS;
    rx.tone(0.0, 20);
    send(distress);
    REQUIRE_FALSE(fmRxId_takeCall(&call));

    fmRxId_update(SELCALL_OFF, FM_DATA_ID_OFF, SAME_RX_OFF, MARINE_RX_OFF,
                  false, true, rx.now);
    REQUIRE_FALSE(running);
}
