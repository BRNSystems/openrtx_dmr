/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

#include "core/audio_path.h"
#include "core/state.h"
#include "core/usb_sound.h"
#include "interfaces/delays.h"

static constexpr size_t UPSAMPLE = USB_SOUND_RATE_48K / 8000;
static constexpr size_t AUDIO_BLOCK = 160; // 20 ms at 8 kHz, a loop block

/*
 * Push n samples of a ramp rising by UPSAMPLE per sample: its 48 kHz
 * interpolation rises by one per sample.
 */
static void pushRamp(int16_t &next, size_t n)
{
    std::vector<int16_t> block(n);
    for (auto &s : block) {
        s = next;
        next += UPSAMPLE;
    }
    usbSound_push(block.data(), block.size());
}

/*
 * Drop what earlier tests left: the reset takes effect at the next packet.
 */
static void freshRing()
{
    int16_t out[USB_SOUND_PACKET_MAX];
    usbSound_reset();
    usbSound_packet(out);
}

/*
 * Run the device thread's task for a while.
 */
static void runTask(const int ms)
{
    for (int i = 0; i < ms; i += 10) {
        usbSound_task();
        sleepFor(0, 10);
    }
}

TEST_CASE("A mode that decodes the audio takes it from the PC", "[usb_sound]")
{
    state.settings.usbSound = USB_SOUND_RADIO;

    // The mode has the audio first: the PC waits, and it shows after 1 s
    pathId mode = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    REQUIRE(mode >= 0);
    usbSound_setStreaming(true);
    runTask(300);
    REQUIRE_FALSE(usbSound_capturing());
    REQUIRE_FALSE(usbSound_blocked());
    runTask(1200);
    REQUIRE(usbSound_blocked());

    // The PC no longer records: nothing to show
    usbSound_setStreaming(false);
    usbSound_task();
    REQUIRE_FALSE(usbSound_blocked());
    audioPath_release(mode);

    // The PC has the audio first: a mode gets it at its first request
    const pathId pc = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_BEEP);
    REQUIRE(pc >= 0);
    mode = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    REQUIRE(mode >= 0);
    REQUIRE(audioPath_getStatus(pc) == PATH_SUSPENDED);
    audioPath_release(mode);
    audioPath_release(pc);
}

TEST_CASE("USB sound is silent until the ring fills", "[usb_sound]")
{
    int16_t out[USB_SOUND_PACKET_MAX];
    int16_t next = 1000;

    freshRing();
    pushRamp(next, USB_SOUND_TARGET - 1);
    REQUIRE(usbSound_packet(out) == 48);
    for (size_t i = 0; i < 48; i++)
        REQUIRE(out[i] == 0);
}

TEST_CASE("USB sound interpolates a ramp without a step", "[usb_sound]")
{
    int16_t out[USB_SOUND_PACKET_MAX];
    int16_t next = 0;

    freshRing();
    pushRamp(next, USB_SOUND_TARGET);

    int32_t expect = 0;
    for (int p = 0; p < 200; p++) {
        // 8 samples a millisecond, as the audio loop delivers on average
        pushRamp(next, 8);
        const size_t n = usbSound_packet(out);
        REQUIRE(n >= 47);
        REQUIRE(n <= 49);
        for (size_t i = 0; i < n; i++) {
            INFO("packet " << p << " sample " << i);
            REQUIRE(out[i] == expect);
            expect++;
        }
    }
}

/*
 * The capture ring at 16 kHz: the same times, twice the samples, each one
 * repeated three times instead of six.
 */
static void pushRamp16(int16_t &next, size_t n)
{
    std::vector<int16_t> block(n);
    for (auto &s : block) {
        s = next;
        next += 3;
    }
    usbSound_push(block.data(), block.size());
}

TEST_CASE("USB sound at 16 kHz fills to twice the samples", "[usb_sound]")
{
    int16_t out[USB_SOUND_PACKET_MAX];
    int16_t next = 1000;

    usbSound_setRate(16000);
    freshRing();
    pushRamp16(next, USB_SOUND_TARGET * 2 - 1);
    REQUIRE(usbSound_packet(out) == 48);
    for (size_t i = 0; i < 48; i++)
        REQUIRE(out[i] == 0);

    // The 8 kHz target is not enough
    freshRing();
    pushRamp16(next, USB_SOUND_TARGET);
    usbSound_packet(out);
    REQUIRE(out[0] == 0);

    usbSound_setRate(8000);
    freshRing();
}

TEST_CASE("USB sound at 16 kHz interpolates a ramp without a step",
          "[usb_sound]")
{
    int16_t out[USB_SOUND_PACKET_MAX];
    int16_t next = 0;

    usbSound_setRate(16000);
    freshRing();
    pushRamp16(next, USB_SOUND_TARGET * 2);

    int32_t expect = 0;
    for (int p = 0; p < 200; p++) {
        // 16 samples a millisecond
        pushRamp16(next, 16);
        const size_t n = usbSound_packet(out);
        REQUIRE(n >= 47);
        REQUIRE(n <= 49);
        for (size_t i = 0; i < n; i++) {
            INFO("packet " << p << " sample " << i);
            REQUIRE(out[i] == expect);
            expect++;
        }
    }

    usbSound_setRate(8000);
    freshRing();
}

TEST_CASE("USB sound at 16 kHz holds twice the ring", "[usb_sound]")
{
    int16_t out[USB_SOUND_PACKET_MAX];
    int16_t next = 0;

    usbSound_setRate(16000);
    freshRing();
    // More than the ring of 8 kHz: it all stays, and drains fast
    pushRamp16(next, USB_SOUND_RING * 2);
    REQUIRE(usbSound_packet(out) == 49);
    for (size_t i = 0; i < 49; i++)
        REQUIRE(out[i] == (int16_t)i);

    // A steady 16 kHz stream settles at 48 samples a packet
    freshRing();
    pushRamp16(next, USB_SOUND_TARGET * 2);
    size_t shorter = 0;
    for (int p = 0; p < 300; p++) {
        pushRamp16(next, 16);
        if (usbSound_packet(out) != 48)
            shorter++;
    }
    REQUIRE(shorter < 10);

    usbSound_setRate(8000);
    freshRing();
}

TEST_CASE("USB sound packet length steers the fill", "[usb_sound]")
{
    int16_t out[USB_SOUND_PACKET_MAX];
    int16_t next = 0;

    // A full ring drains with long packets
    freshRing();
    pushRamp(next, USB_SOUND_RING);
    REQUIRE(usbSound_packet(out) == 49);

    // A ring just past the start fills with short packets
    freshRing();
    pushRamp(next, USB_SOUND_TARGET);
    REQUIRE(usbSound_packet(out) == 48);
    for (int i = 0; i < 20; i++)
        usbSound_packet(out);
    REQUIRE(usbSound_packet(out) == 47);
}

TEST_CASE("USB sound goes silent on underrun", "[usb_sound]")
{
    int16_t out[USB_SOUND_PACKET_MAX];
    int16_t next = 100;

    freshRing();
    pushRamp(next, USB_SOUND_TARGET);
    size_t total = 0;
    for (int p = 0; p < 100; p++)
        total += usbSound_packet(out);

    // The ring gave what it had, then silence until it fills again
    REQUIRE(total > (USB_SOUND_TARGET - 2) * UPSAMPLE);
    REQUIRE(usbSound_packet(out) == 48);
    for (size_t i = 0; i < 48; i++)
        REQUIRE(out[i] == 0);
}

/*
 * Send a 1 ms packet of n samples at 48 kHz, all of the same value.
 */
static void sendPacket(int16_t value, size_t n)
{
    std::vector<int16_t> pkt(n, value);
    usbSound_frame();
    usbSound_received(pkt.data(), pkt.size());
}

TEST_CASE("USB playback averages six samples into one", "[usb_sound]")
{
    int16_t out[AUDIO_BLOCK];

    usbSound_setPlaying(true);
    usbSound_txSamples(out, AUDIO_BLOCK); // Takes the reset

    // Packets of odd lengths: the groups of six span them
    for (int p = 0; p < 200; p++)
        sendPacket(1200, (p % 2) ? 47 : 49);
    REQUIRE(usbSound_playing());

    REQUIRE(usbSound_txSamples(out, AUDIO_BLOCK));
    for (size_t i = 0; i < AUDIO_BLOCK; i++)
        REQUIRE(out[i] == 1200);
}

TEST_CASE("USB playback is silent until queued", "[usb_sound]")
{
    int16_t out[AUDIO_BLOCK];

    usbSound_setPlaying(true);
    usbSound_txSamples(out, AUDIO_BLOCK);
    for (int p = 0; p < 10; p++)
        sendPacket(900, 48);

    REQUIRE(usbSound_txSamples(out, AUDIO_BLOCK));
    for (size_t i = 0; i < AUDIO_BLOCK; i++)
        REQUIRE(out[i] == 0);
}

TEST_CASE("USB playback stops counting as playing", "[usb_sound]")
{
    usbSound_setPlaying(true);
    sendPacket(1, 48);
    REQUIRE(usbSound_playing());

    for (int f = 0; f < 60; f++)
        usbSound_frame();
    REQUIRE_FALSE(usbSound_playing());

    usbSound_setPlaying(false);
    sendPacket(1, 48);
    REQUIRE_FALSE(usbSound_playing());
}

TEST_CASE("USB VOX keys on loud audio and lets go after the hang",
          "[usb_sound]")
{
    static constexpr uint32_t HANG_MS = 500;
    static constexpr uint32_t LONGEST_MS = USB_SOUND_VOX_HANG_MAX
                                         * USB_SOUND_VOX_HANG_UNIT;

    usbSound_setPlaying(true);
    REQUIRE_FALSE(usbSound_voxActive(LONGEST_MS));

    // Silence and low noise do not key it
    for (int p = 0; p < 20; p++)
        sendPacket(USB_SOUND_VOX_LEVEL / 2, 48);
    REQUIRE(usbSound_playing());
    REQUIRE_FALSE(usbSound_voxActive(HANG_MS));

    sendPacket(USB_SOUND_VOX_LEVEL * 4, 48);
    REQUIRE(usbSound_voxActive(HANG_MS));

    // Quiet packets for less than the hang keep it on, then it lets go
    for (int p = 0; p < (int)HANG_MS - 2; p++)
        sendPacket(0, 48);
    REQUIRE(usbSound_voxActive(HANG_MS));
    for (int p = 0; p < 4; p++)
        sendPacket(0, 48);
    REQUIRE_FALSE(usbSound_voxActive(HANG_MS));
    REQUIRE(usbSound_voxActive(LONGEST_MS));

    // A closed stream never keys
    sendPacket(USB_SOUND_VOX_LEVEL * 4, 48);
    usbSound_setPlaying(false);
    REQUIRE_FALSE(usbSound_voxActive(HANG_MS));
}

TEST_CASE("USB sound at 8 kHz sends the ring as it is", "[usb_sound]")
{
    int16_t out[USB_SOUND_PACKET_MAX];
    int16_t next = 100;

    usbSound_setUsbRates(8000, 8000);
    freshRing();
    std::vector<int16_t> block(USB_SOUND_TARGET);
    for (auto &s : block)
        s = next++;
    usbSound_push(block.data(), block.size());

    // 8 samples a packet, each one a ring sample: nothing interpolated
    REQUIRE(usbSound_packet(out) == 8);
    for (size_t i = 0; i < 8; i++)
        REQUIRE(out[i] == (int16_t)(100 + i));
    REQUIRE(usbSound_packet(out) == 8);
    REQUIRE(out[0] == 108);

    usbSound_setUsbRates(USB_SOUND_RATE_48K, USB_SOUND_RATE_48K);
    freshRing();
}

TEST_CASE("USB playback at 8 kHz takes each sample", "[usb_sound]")
{
    int16_t out[AUDIO_BLOCK];

    usbSound_setUsbRates(8000, 8000);
    usbSound_setPlaying(true);
    usbSound_txSamples(out, AUDIO_BLOCK); // Takes the reset

    int16_t value = 0;
    for (int p = 0; p < 60; p++) {
        int16_t pkt[8];
        for (auto &s : pkt)
            s = value++;
        usbSound_frame();
        usbSound_received(pkt, 8);
    }

    // A block of consecutive samples: none averaged or dropped
    REQUIRE(usbSound_txSamples(out, AUDIO_BLOCK));
    for (size_t i = 1; i < AUDIO_BLOCK; i++)
        REQUIRE(out[i] == (int16_t)(out[0] + i));

    usbSound_setPlaying(false);
    usbSound_setUsbRates(USB_SOUND_RATE_48K, USB_SOUND_RATE_48K);
}
