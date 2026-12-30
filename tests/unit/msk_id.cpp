/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "core/crc.h"
#include "core/mdc_tx.h"
#include "protocols/data/MskFrameSync.hpp"
#include "protocols/data/MskIdDecoder.hpp"
#include "protocols/data/fleetsync.h"
#include "protocols/data/mdc1200.h"

static constexpr double RATE = 8000.0;

/// Audio of bits, true for 1800 Hz, the phase going on.
struct Audio {
    std::vector<int16_t> samples;
    std::mt19937 rng{ 1 };
    double level = 8000.0;
    double noise = 0.0;
    double baud = 1200.0;
    double phase = 0.7;
    double left = 0.0; // Part of a sample the last bit went over

    void sample(const double value)
    {
        std::normal_distribution<double> dist(0.0, 1.0);
        const double v = value + noise * dist(rng);
        samples.push_back(std::max(-32768.0, std::min(32767.0, v)));
    }

    void silence(const size_t count)
    {
        for (size_t i = 0; i < count; i++)
            sample(0.0);
    }

    void tone(const bool high)
    {
        const double step = 2.0 * M_PI * (high ? 1.5 : 1.0) * baud / RATE;
        const double length = RATE / baud;
        double t = left;
        for (; t < length; t += 1.0)
            sample(level * std::sin(phase + step * t));
        left = t - length;
        phase += step * length;
    }

    void byte(const uint8_t value, bool *last, const bool runningXor)
    {
        for (int i = 7; i >= 0; i--) {
            const bool bit = ((value >> i) & 1) != 0;
            tone(runningXor ? (bit != *last) : !bit);
            *last = bit;
        }
    }

    void mdc(const struct mdc1200Packet &packet, const uint8_t *errors = NULL)
    {
        uint8_t bits[MDC1200_BYTES];
        mdc1200_encode(&packet, bits);
        bool last = false;
        for (uint8_t value : { 0x55, 0x55, 0x55, 0x07, 0x09, 0x2A, 0x44, 0x6F })
            byte(value, &last, true);
        for (size_t i = 0; i < sizeof(bits); i++)
            byte(bits[i] ^ (errors ? errors[i] : 0), &last, true);
    }

    void fleetsync(const struct fleetsyncPacket &packet)
    {
        uint8_t bits[FLEETSYNC_BYTES];
        fleetsync_encode(&packet, bits);
        bool last = false;
        for (uint8_t value : { 0xAA, 0xAA, 0xAA, 0x23, 0xEB })
            byte(value, &last, false);
        for (uint8_t value : bits)
            byte(value, &last, false);
    }
};

struct Receiver {
    MskDemodulator demodulator;
    MskFrameSync mdcSync{ MDC1200_SYNC, MDC1200_SYNC_BITS, MDC1200_BITS };
    MskFrameSync fsSync{ FLEETSYNC_SYNC_LINE, FLEETSYNC_SYNC_BITS,
                         FLEETSYNC_BITS };
    std::vector<struct mdc1200Packet> mdc;
    std::vector<struct fleetsyncPacket> fs;
    size_t frames = 0;

    void take(const Audio &audio)
    {
        for (int16_t sample : audio.samples) {
            demodulator.update(sample);
            if (mdcSync.update(demodulator)) {
                struct mdc1200Packet packet;
                frames++;
                if (mdc1200_decode(mdcSync.data().data(), &packet))
                    mdc.push_back(packet);
            }
            if (fsSync.update(demodulator)) {
                uint8_t bits[FLEETSYNC_BYTES];
                fleetsync_fromLine(fsSync.data().data(), bits);
                struct fleetsyncPacket packet;
                frames++;
                if (fleetsync_decode(bits, &packet))
                    fs.push_back(packet);
            }
        }
    }
};

static const struct mdc1200Packet MDC = { 0x1234, MDC1200_OP_PTT_ID, 0x80 };
static const struct fleetsyncPacket FS = { 0x02, 0x00, 100, 1234, 0 };

TEST_CASE("MDC1200 and MPT 1327 checksums", "[msk][crc]")
{
    // CRC-16/KERMIT of the check string is 0x2189, here inverted
    REQUIRE(crc_mdc1200("123456789", 9) == (0x2189 ^ 0xFFFF));

    // Any codeword has an even number of ones; the empty one ends in 0010
    // before the parity bit is added
    const uint8_t zero[6] = { 0 };
    REQUIRE(crc_mpt1327(zero, 6) == 0x0003);
    std::mt19937 rng(1);
    for (int i = 0; i < 1000; i++) {
        uint8_t data[6];
        int ones = 0;
        for (uint8_t &byte : data) {
            byte = rng();
            ones += __builtin_popcount(byte);
        }
        ones += __builtin_popcount(crc_mpt1327(data, 6));
        REQUIRE((ones % 2) == 0);
    }
}

TEST_CASE("MDC1200 packets come back, with errors corrected", "[msk][mdc]")
{
    std::mt19937 rng(1);

    for (int i = 0; i < 500; i++) {
        const struct mdc1200Packet in = { (uint16_t)rng(), (uint8_t)rng(),
                                          (uint8_t)rng() };
        uint8_t bits[MDC1200_BYTES];
        struct mdc1200Packet out;
        mdc1200_encode(&in, bits);
        REQUIRE(mdc1200_decode(bits, &out));
        REQUIRE(memcmp(&in, &out, sizeof(in)) == 0);

        // Any single error, and any burst up to 10 bits: the interleaver
        // spreads it
        for (size_t length : { 1, 5, 10 }) {
            for (size_t at = 0; (at + length) <= MDC1200_BITS; at++) {
                uint8_t bad[MDC1200_BYTES];
                memcpy(bad, bits, sizeof(bad));
                for (size_t n = at; n < (at + length); n++)
                    bad[n / 8] ^= 0x80 >> (n % 8);
                memset(&out, 0, sizeof(out));
                REQUIRE(mdc1200_decode(bad, &out));
                REQUIRE(memcmp(&in, &out, sizeof(in)) == 0);
            }
        }
    }
}

TEST_CASE("FleetSync packets come back", "[msk][fleetsync]")
{
    for (uint16_t unit : { 0, 1000, 1234, 4999 }) {
        for (uint16_t fleet : { 0, 100, 349 }) {
            const struct fleetsyncPacket in = { 2, 0x42, fleet, unit, 4321 };
            struct fleetsyncPacket out;
            uint8_t bits[FLEETSYNC_BYTES];
            fleetsync_encode(&in, bits);
            REQUIRE(fleetsync_decode(bits, &out));
            REQUIRE(out.fleet == fleet);
            REQUIRE(out.unit == unit);
            REQUIRE(out.toUnit == 4321);
            REQUIRE(out.command == 2);
            REQUIRE(out.subCommand == 0x42);

            for (size_t n = 0; n < FLEETSYNC_BITS; n++) {
                bits[n / 8] ^= 0x80 >> (n % 8);
                REQUIRE_FALSE(fleetsync_decode(bits, &out));
                bits[n / 8] ^= 0x80 >> (n % 8);
            }
        }
    }
}

TEST_CASE("MSK caller IDs are received", "[msk]")
{
    // Every phase of the bits against the samples and of the tone
    for (int offset = 0; offset < 40; offset++) {
        for (double level : { 300.0, 30000.0 }) {
            Audio audio;
            audio.level = level;
            audio.phase = offset * 0.4;
            audio.left = offset / 40.0;
            audio.silence(100 + offset);
            audio.mdc(MDC);
            audio.silence(100);
            audio.fleetsync(FS);
            audio.silence(200);

            Receiver receiver;
            receiver.take(audio);
            REQUIRE(receiver.mdc.size() == 1);
            REQUIRE(receiver.mdc[0].unit == 0x1234);
            REQUIRE(receiver.mdc[0].op == MDC1200_OP_PTT_ID);
            REQUIRE(receiver.mdc[0].arg == 0x80);
            REQUIRE(receiver.fs.size() == 1);
            REQUIRE(receiver.fs[0].fleet == 100);
            REQUIRE(receiver.fs[0].unit == 1234);
        }
    }
}

TEST_CASE("MSK caller IDs as text", "[msk]")
{
    Audio audio;
    audio.silence(100);
    audio.mdc({ 0x0A1F, MDC1200_OP_PTT_ID, 0 });
    audio.silence(200);
    // The ID in a radio check is that of the radio called
    audio.mdc({ 0x7777, 0x63, 0x85 });
    audio.silence(200);
    audio.fleetsync(FS);
    audio.silence(200);

    struct Case {
        bool mdc, fleetsync;
        std::vector<std::string> ids;
    };
    const Case cases[] = {
        { true, true, { "0A1F", "100-1234" } },
        { true, false, { "0A1F" } },
        { false, true, { "100-1234" } },
        { false, false, {} },
    };
    for (const Case &c : cases) {
        MskIdDecoder decoder(c.mdc, c.fleetsync);
        std::vector<std::string> ids;
        REQUIRE(std::string(decoder.id()) == "");
        for (size_t i = 0; i < audio.samples.size(); i += 50) {
            if (decoder.update(audio.samples.data() + i,
                               std::min<size_t>(50, audio.samples.size() - i)))
                ids.push_back(decoder.id());
        }
        REQUIRE(ids == c.ids);
    }
}

TEST_CASE("MSK caller IDs in noise and off in speed", "[msk]")
{
    static constexpr int COUNT = 100;

    for (double baud : { 1199.0, 1200.0, 1201.0 }) {
        Audio audio;
        audio.baud = baud;
        // Noise as strong as the signal in the 4 kHz of the audio; 4 dB less
        // for FleetSync, whose errors are not corrected
        audio.noise = audio.level / std::sqrt(2.0);
        Audio clearer = audio;
        clearer.noise *= 0.6;
        for (int i = 0; i < COUNT; i++) {
            audio.silence(300);
            audio.mdc(MDC);
            clearer.silence(300);
            clearer.fleetsync(FS);
        }
        audio.silence(200);
        clearer.silence(200);

        Receiver receiver;
        receiver.take(audio);
        receiver.take(clearer);
        CHECK(receiver.mdc.size() >= (COUNT * 95 / 100));
        CHECK(receiver.fs.size() >= (COUNT * 90 / 100));
        for (const struct mdc1200Packet &packet : receiver.mdc)
            REQUIRE(packet.unit == 0x1234);
    }
}

TEST_CASE("MSK receiver finds no ID in noise and tones", "[msk]")
{
    Audio audio;
    audio.noise = 6000.0;
    audio.silence(RATE * 60);
    audio.noise = 0.0;
    audio.silence(RATE);
    for (int i = 0; i < 20000; i++)
        audio.tone(i & 1);
    for (int i = 0; i < 20000; i++)
        audio.tone(audio.rng() & 1);

    Receiver receiver;
    receiver.take(audio);
    INFO("frames: " << receiver.frames);
    REQUIRE(receiver.mdc.empty());
    REQUIRE(receiver.fs.empty());
    REQUIRE(receiver.frames < 10);
}

TEST_CASE("The own MDC1200 ID is received", "[msk][mdc]")
{
    REQUIRE(mdcTx_start("12a4", false, 0) == -EINVAL);
    REQUIRE(mdcTx_start("0000", false, 0) == -EINVAL);
    REQUIRE(mdcTx_start("123", false, 0) == -EINVAL);
    int16_t block[160];
    REQUIRE_FALSE(mdcTx_samples(block, 160));

    for (uint8_t delay = 0; delay < MDC_DELAY_NUM; delay++) {
        for (bool release : { false, true }) {
            Audio audio;
            REQUIRE(mdcTx_start("4711", release, delay) == 0);
            while (mdcTx_samples(block, 160))
                audio.samples.insert(audio.samples.end(), block, block + 160);
            mdcTx_stop();

            // Silence, 25 bytes at 1200 baud, 60 ms and up to a block
            const size_t ms = release ? 20 : (100 << delay);
            const size_t least = (ms + 60) * 8 + ((25 * 8 * 20) / 3);
            REQUIRE(audio.samples.size() >= least);
            REQUIRE(audio.samples.size() <= (least + 161));
            for (size_t i = 0; i < (ms * 8); i++)
                REQUIRE(audio.samples[i] == 0);
            for (size_t i = audio.samples.size() - 480;
                 i < audio.samples.size(); i++)
                REQUIRE(audio.samples[i] == 0);

            Receiver receiver;
            receiver.take(audio);
            REQUIRE(receiver.mdc.size() == 1);
            REQUIRE(receiver.mdc[0].unit == 0x4711);
            REQUIRE(receiver.mdc[0].op == MDC1200_OP_PTT_ID);
            REQUIRE(receiver.mdc[0].arg == (release ? 0x00 : 0x80));
        }
    }
}

/*
 * Hidden, for a check with another decoder: MSK_ID_OUT=file ./msk_id_test
 * "[.write]" writes 8 bit unsigned audio at 8 kHz.
 */
TEST_CASE("Write MSK audio", "[.write]")
{
    const char *path = getenv("MSK_ID_OUT");
    REQUIRE(path != NULL);

    Audio audio;
    audio.level = 20000.0;
    for (uint16_t i = 0; i < 5; i++) {
        audio.silence(4000);
        audio.mdc({ (uint16_t)(0x1234 + (0x1111 * i)), MDC1200_OP_PTT_ID,
                    (uint8_t)((i & 1) ? 0x80 : 0x00) });
        audio.silence(4000);
        audio.fleetsync({ 0x02, 0x00, (uint16_t)(100 + (i * 50)),
                          (uint16_t)(1234 + (i * 900)), 4321 });
    }
    int16_t block[160];
    REQUIRE(mdcTx_start("4711", false, 0) == 0);
    while (mdcTx_samples(block, 160))
        audio.samples.insert(audio.samples.end(), block, block + 160);
    mdcTx_stop();
    audio.silence(8192);

    FILE *file = fopen(path, "wb");
    REQUIRE(file != NULL);
    for (int16_t sample : audio.samples)
        fputc((sample / 256) + 128, file);
    fclose(file);
}
