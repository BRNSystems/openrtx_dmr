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

/* Audio loop and paths, simulated */

static audioLoopTap listener;
static bool running;   // Our loop runs
static bool otherUser; // The recorder or the USB sound card has it
static bool pathDenied;
static int openPaths;
static int requests;
static uint8_t dataId; // The setting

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
            fmRxId_update(SELCALL_CCIR, dataId, signal, now);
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
    fmRxId_update(SELCALL_OFF, dataId, true, 0);
    fmRxId_update(SELCALL_COUNT, dataId, true, 100);
    REQUIRE(requests == 0);
    REQUIRE(listener == nullptr);

    // Another standard starts again
    fmRxId_update(SELCALL_CCIR, dataId, true, 200);
    REQUIRE(running);
    fmRxId_update(SELCALL_ZVEI1, dataId, true, 220);
    REQUIRE(running);
    REQUIRE(openPaths == 1);
    REQUIRE(requests == 2);
}

TEST_CASE("FM caller ID sent as data", "[fm][msk]")
{
    Receiver rx;
    dataId = FM_DATA_ID_BOTH;
    rx.tone(0.0, 100, false);

    // MDC1200 0A1F, a bit of 1800 Hz where the bits change
    uint8_t bits[8 + MDC1200_BYTES] = { 0x55, 0x55, 0x55, 0x07,
                                        0x09, 0x2A, 0x44, 0x6F };
    const struct mdc1200Packet packet = { 0x0A1F, MDC1200_OP_PTT_ID, 0x80 };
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
    for (size_t i = 0; i < audio.size(); i += 160)
        listener(audio.data() + i, 160);
    rx.tone(0.0, 20);
    REQUIRE(rx.id() == "0A1F");

    // 5 tones are heard at the same time
    rx.sendId("12345");
    REQUIRE(rx.id() == "12345");

    // Data alone keeps the audio open
    fmRxId_update(SELCALL_OFF, FM_DATA_ID_MDC1200, true, rx.now);
    REQUIRE(running);
    fmRxId_update(SELCALL_OFF, FM_DATA_ID_OFF, true, rx.now);
    REQUIRE_FALSE(running);
}
