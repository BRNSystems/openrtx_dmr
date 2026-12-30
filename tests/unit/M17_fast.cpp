/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

#include "core/fir.hpp"
#include "protocols/M17/DSP.hpp"
#include "protocols/M17/Demodulator.hpp"
#include "protocols/M17/FastCodec.hpp"
#include "protocols/M17/FastShaper.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "M17Signal.hpp"

using namespace M17;

static constexpr float GAIN = 3000.0f; ///< Of a unit symbol of M17.

static std::vector<uint8_t> someData(const size_t size)
{
    std::mt19937 rng(size);
    std::vector<uint8_t> data(size);
    for (uint8_t &byte : data)
        byte = rng();
    return data;
}

static const FastFormat &formatOf(const int speed)
{
    const FastFormat *format =
        FastFormat::get(static_cast<enum m17Speed>(speed));
    REQUIRE(format != nullptr);
    return *format;
}

/**
 * Baseband at 48 kHz of a whole transmission with one packet.
 *
 * @param format: of the packet frames.
 * @param packet: the packet.
 * @return the samples.
 */
static std::vector<float> transmission(const FastFormat &format,
                                       const std::vector<PacketChunk> &chunks)
{
    // Preamble and link setup frame, end of transmission
    std::vector<frame_t> around = M17Signal::smsFrames(1, 'x');
    std::vector<int8_t> symbols = M17Signal::m17Symbols({ around[0] });
    const size_t start = symbols.size() / FRAME_SYMBOLS;

    const size_t frames = chunks.size();
    for (size_t i = 0; i < frames; i++) {
        M17Signal::appendFrame(symbols, around[1]);
        std::fill(symbols.end() - (FRAME_SYMBOLS - SYNCWORD_SYMBOLS),
                  symbols.end(), 0);
    }
    M17Signal::appendFrame(symbols, around[2]);
    symbols.insert(symbols.end(), FRAME_SYMBOLS, 0);

    auto codec = std::make_unique<FastCodec>();
    auto shaper = std::make_unique<FastShaper>();
    shaper->setFormat(format);

    Fir<std::tuple_size<decltype(rrc_taps_48k)>::value> rrc(rrc_taps_48k);
    const float scale = 3.0f * GAIN * rrc_taps_48k[rrc_taps_48k.size() / 2];
    std::vector<float> out;
    std::array<int8_t, FastFormat::MAX_SYMBOLS> fast;

    for (size_t i = 0; i < symbols.size(); i++) {
        if ((i % FRAME_SYMBOLS) == 0) {
            const size_t frame = i / FRAME_SYMBOLS;
            if ((frame >= start) && (frame < (start + frames))) {
                codec->encode(format, chunks[frame - start], fast.data());
                shaper->load(fast.data());
            } else {
                shaper->unload();
            }
        }

        for (size_t s = 0; s < 10; s++) {
            const float pulse = (s == 0) ? (symbols[i] * GAIN) : 0.0f;
            out.push_back(rrc(pulse) + (shaper->next() * scale));
        }
    }

    return out;
}

/**
 * As transmission(), in the packet frames of the M17 specification.
 */
static std::vector<float> normalTransmission(const Packet &packet)
{
    std::vector<frame_t> around = M17Signal::smsFrames(1, 'x');
    std::vector<frame_t> frames = { around[0] };
    FrameEncoder encoder;
    for (size_t i = 0; i < packet.frames(); i++) {
        PacketFrame frame;
        packet.getFrame(i, frame);
        frames.emplace_back();
        encoder.encodePacketFrame(frame, frames.back());
    }
    frames.push_back(around[2]);

    std::vector<int8_t> symbols = M17Signal::m17Symbols(frames);
    symbols.insert(symbols.end(), FRAME_SYMBOLS, 0);

    Fir<std::tuple_size<decltype(rrc_taps_48k)>::value> rrc(rrc_taps_48k);
    std::vector<float> out;
    for (int8_t symbol : symbols) {
        for (size_t s = 0; s < 10; s++)
            out.push_back(rrc((s == 0) ? (symbol * GAIN) : 0.0f));
    }

    return out;
}

/**
 * Frequency modulate, add noise, filter as a receiver does, demodulate.
 *
 * @param baseband: at 48 kHz.
 * @param cn0: carrier to noise density in dBHz.
 * @param seed: of the noise.
 * @return the baseband received, with half the noise of a second before it.
 */
static std::vector<float> overFm(const std::vector<float> &baseband,
                                 const float cn0, const uint32_t seed)
{
    static constexpr size_t OVER = 4;
    static constexpr float RATE = 48000.0f * OVER;
    static constexpr float HERTZ = 2400.0f / (3.0f * GAIN * 0.3594529f);
    static constexpr size_t TAPS = 161;
    static constexpr float PASS = 11000.0f; ///< Half of the bandwidth.
    static constexpr float PI = 3.14159265f;

    std::vector<float> taps(TAPS);
    float sum = 0.0f;
    for (size_t i = 0; i < TAPS; i++) {
        const float t = static_cast<float>(i) - (TAPS / 2);
        const float x = 2.0f * PASS / RATE * t;
        const float sinc = (t == 0.0f) ? 1.0f : (sinf(PI * x) / (PI * x));
        taps[i] = sinc * (0.54f - (0.46f * cosf(2 * PI * i / (TAPS - 1))));
        sum += taps[i];
    }

    std::mt19937 rng(seed);
    std::normal_distribution<float> noise(
        0.0f, sqrtf(powf(10.0f, -cn0 / 10.0f) * RATE / 2.0f));
    std::vector<float> re;
    std::vector<float> im;
    double phase = 0.0;
    for (size_t i = 0; i < (baseband.size() * OVER); i++) {
        phase += 2.0 * PI * baseband[i / OVER] * HERTZ / RATE;
        re.push_back(cos(phase) + noise(rng));
        im.push_back(sin(phase) + noise(rng));
    }

    // Only the samples used: the discriminator takes the phase over 48 kHz
    std::vector<float> out;
    float lastRe = 1.0f;
    float lastIm = 0.0f;
    float turned = 0.0f;
    for (size_t i = TAPS; i < re.size(); i++) {
        float r = 0.0f;
        float q = 0.0f;
        for (size_t t = 0; t < TAPS; t++) {
            r += re[i - t] * taps[t];
            q += im[i - t] * taps[t];
        }
        turned += atan2f((q * lastRe) - (r * lastIm),
                         (r * lastRe) + (q * lastIm));
        lastRe = r;
        lastIm = q;
        if ((i % OVER) == 0) {
            out.push_back(turned * (48000.0f / (2.0f * PI)) / HERTZ);
            turned = 0.0f;
        }
    }

    return out;
}

/**
 * Append the frames of a packet of so many bytes.
 */
static void addChunks(std::vector<PacketChunk> &chunks,
                      const FastFormat &format, const size_t size)
{
    const std::vector<uint8_t> data = someData(size);
    Packet packet;
    packet.build(PacketProtocol::IPV4, data.data(), data.size());
    for (size_t i = 0; i < packet.frames(format.data); i++) {
        chunks.emplace_back();
        packet.getChunk(i, format.data, chunks.back());
    }
}

static std::vector<float> transmission(const FastFormat &format,
                                       const Packet &packet)
{
    std::vector<PacketChunk> chunks(packet.frames(format.data));
    for (size_t i = 0; i < chunks.size(); i++)
        packet.getChunk(i, format.data, chunks[i]);

    return transmission(format, chunks);
}

/**
 * Receive a transmission of transmission().
 *
 * @param baseband: at 48 kHz, every other sample is used.
 * @param format: of the packet frames.
 * @param packet: filled.
 * @return true if a packet came whole.
 */
static size_t receive(const std::vector<float> &baseband,
                      const FastFormat &format, Packet &packet,
                      std::vector<size_t> *sizes = nullptr)
{
    auto demodulator = std::make_unique<Demodulator>();
    auto decoder = std::make_unique<FrameDecoder>();
    auto codec = std::make_unique<FastCodec>();
    auto shaper = std::make_unique<FastShaper>();
    std::vector<int16_t> samples(FastShaper::FRAME_SAMPLES);
    std::array<float, FastFormat::MAX_SYMBOLS> symbols;

    demodulator->init();
    shaper->setFormat(format);
    packet.reset();

    // Time for the demodulator to start
    std::vector<float> all(4800, 0.0f);
    all.insert(all.end(), baseband.begin(), baseband.end());

    for (size_t i = 0; i < all.size(); i += 2) {
        const float value = std::min(std::max(all[i], -32767.0f), 32767.0f);
        if (!demodulator->sample(static_cast<int16_t>(value)))
            continue;

        const frame_t &frame = demodulator->getFrame();
        const FrameType type = decoder->decodeFrame(frame);
        if (type == FrameType::LINK_SETUP)
            demodulator->holdTiming();
        if (type != FrameType::PACKET)
            continue;

        PacketChunk chunk;
        demodulator->getFrameBaseband(samples.data());
        if (!shaper->find(samples.data(), symbols.data()))
            continue;
        codec->decode(format, symbols.data(), chunk);
        if (!packet.addChunk(chunk, format.data))
            continue;
        if (sizes == nullptr)
            return 1;
        sizes->push_back(packet.size());
    }

    return (sizes != nullptr) ? sizes->size() : 0;
}

/**
 * Decode the frame just received; without its symbol levels if HARD is set in
 * the environment, to compare the sweeps below.
 */
static FrameType decodeLast(FrameDecoder &decoder, Demodulator &demodulator)
{
    static const bool hard = (getenv("HARD") != nullptr);
    const frame_t &frame = demodulator.getFrame();
    return hard ? decoder.decodeFrame(frame) :
                  decoder.decodeFrame(frame, demodulator.getSymbols());
}

/**
 * As receive(), of normalTransmission().
 */
static bool receiveNormal(const std::vector<float> &baseband, Packet &packet)
{
    auto demodulator = std::make_unique<Demodulator>();
    auto decoder = std::make_unique<FrameDecoder>();
    demodulator->init();

    std::vector<float> all(4800, 0.0f);
    all.insert(all.end(), baseband.begin(), baseband.end());

    for (size_t i = 0; i < all.size(); i += 2) {
        const float value = std::min(std::max(all[i], -32767.0f), 32767.0f);
        if (demodulator->sample(static_cast<int16_t>(value))
            && (decodeLast(*decoder, *demodulator) == FrameType::PACKET)
            && packet.addFrame(decoder->getPacketFrame()))
            return true;
    }

    return false;
}

TEST_CASE("Fast frames are coded and decoded", "[m17][fast]")
{
    auto codec = std::make_unique<FastCodec>();
    std::array<int8_t, FastFormat::MAX_SYMBOLS> symbols;
    std::array<float, FastFormat::MAX_SYMBOLS> received;

    for (int speed = 1; speed < M17_SPEED_NUM; speed++) {
        const FastFormat &format = formatOf(speed);
        CAPTURE(speed);

        PacketChunk chunk;
        const std::vector<uint8_t> data = someData(format.data);
        std::copy(data.begin(), data.end(), chunk.data.begin());
        chunk.counter = format.data;
        chunk.last = true;
        codec->encode(format, chunk, symbols.data());

        // Some symbols are taken for their neighbours
        std::copy_n(symbols.begin(), format.symbols, received.begin());
        for (size_t i = 5; i < format.symbols; i += 37)
            received[i] += (received[i] > 0) ? -1.5f : 1.5f;

        PacketChunk back;
        codec->decode(format, received.data(), back);
        REQUIRE(back.last);
        REQUIRE(back.counter == format.data);
        REQUIRE(std::equal(data.begin(), data.end(), back.data.begin()));
    }
}

TEST_CASE("Packets in fast frames are received", "[m17][fast]")
{
    for (int speed = 1; speed < M17_SPEED_NUM; speed++) {
        const FastFormat &format = formatOf(speed);

        for (size_t size : { 1, 84, 503, 800 }) {
            CAPTURE(speed, size);
            const std::vector<uint8_t> data = someData(size);
            Packet sent;
            REQUIRE(sent.build(PacketProtocol::IPV4, data.data(), size));

            Packet packet;
            REQUIRE(receive(transmission(format, sent), format, packet));
            REQUIRE(packet.is(PacketProtocol::IPV4));
            REQUIRE(packet.size() == size);
            REQUIRE(memcmp(packet.data(), data.data(), size) == 0);
        }
    }
}

TEST_CASE("Fast frames get through a noisy FM channel", "[m17][fast]")
{
    // 6 dB more than needed, see docs/specs/m17-fast.md
    static constexpr float CN0[] = { 0, 56, 60, 60, 61, 67, 71 };

    for (int speed = 1; speed < M17_SPEED_NUM; speed++) {
        const FastFormat &format = formatOf(speed);
        CAPTURE(speed);
        const std::vector<uint8_t> data = someData(200);
        Packet sent;
        REQUIRE(sent.build(PacketProtocol::IPV4, data.data(), data.size()));

        Packet packet;
        REQUIRE(receive(overFm(transmission(format, sent), CN0[speed], speed),
                        format, packet));
    }
}

TEST_CASE("Packets that follow each other are all received", "[m17][fast]")
{
    // As long as they get, and clocks 20 ppm apart
    static constexpr double DRIFT = 20e-6;

    for (int speed = 1; speed < M17_SPEED_NUM; speed++) {
        const FastFormat &format = formatOf(speed);
        CAPTURE(speed);
        std::vector<PacketChunk> chunks;
        std::vector<size_t> sizes;
        for (size_t i = 0; chunks.size() < 50; i++) {
            sizes.push_back((i % 3) ? 40 : 500);
            addChunks(chunks, format, sizes.back());
        }

        const std::vector<float> sent = transmission(format, chunks);
        std::vector<float> received(sent.size() - 1);
        for (size_t i = 0; i < received.size(); i++) {
            const double at = i * (1.0 - DRIFT);
            const size_t n = at;
            received[i] = sent[n] + ((at - n) * (sent[n + 1] - sent[n]));
        }

        Packet packet;
        std::vector<size_t> got;
        receive(received, format, packet, &got);
        REQUIRE(got == sizes);
    }
}

TEST_CASE("A lost frame costs only its own packet", "[m17][fast]")
{
    const FastFormat &format = formatOf(M17_SPEED_12000_8);
    std::vector<PacketChunk> chunks;
    std::vector<size_t> owner;
    const std::vector<size_t> sizes = { 500, 40, 200, 40, 40, 500 };
    for (size_t i = 0; i < sizes.size(); i++) {
        addChunks(chunks, format, sizes[i]);
        owner.resize(chunks.size(), i);
    }

    for (size_t lost = 0; lost < chunks.size(); lost++) {
        CAPTURE(lost);
        std::vector<size_t> expected = sizes;
        expected.erase(expected.begin() + owner[lost]);

        Packet packet;
        std::vector<size_t> got;
        for (size_t i = 0; i < chunks.size(); i++) {
            if ((i != lost) && packet.addChunk(chunks[i], format.data))
                got.push_back(packet.size());
        }
        REQUIRE(got == expected);
    }
}

TEST_CASE("Unsure symbols are corrected by the sure ones", "[m17]")
{
    static constexpr int8_t SURE_UNIT = SYMBOL_UNIT;

    const std::vector<frame_t> frames = M17Signal::voiceFrames(1);
    FrameDecoder clean;
    clean.reset();
    REQUIRE(clean.decodeFrame(frames[1]) == FrameType::STREAM);

    // Every other inner symbol after the sync word has the wrong sign, but
    // barely
    std::vector<int8_t> sent;
    M17Signal::appendFrame(sent, frames[1]);
    frame_t frame = frames[1];
    symbols_t levels;
    size_t inner = 0;
    for (size_t i = 0; i < FRAME_SYMBOLS; i++) {
        levels[i] = sent[i] * SURE_UNIT;
        if ((i >= SYNCWORD_SYMBOLS) && (std::abs(sent[i]) == 1)
            && ((inner++ % 2) == 0)) {
            levels[i] = (sent[i] > 0) ? -1 : 1;
            setSymbol(frame, i, static_cast<int8_t>(levels[i]));
        }
    }

    FrameDecoder hard;
    hard.reset();
    REQUIRE(hard.decodeFrame(frame) == FrameType::STREAM);
    StreamFrame got = hard.getStreamFrame();
    StreamFrame expected = clean.getStreamFrame();
    REQUIRE(memcmp(got.data(), expected.data(), sizeof(payload_t)) != 0);

    FrameDecoder soft;
    soft.reset();
    REQUIRE(soft.decodeFrame(frame, levels) == FrameType::STREAM);
    got = soft.getStreamFrame();
    REQUIRE(memcmp(got.data(), expected.data(), sizeof(payload_t)) == 0);
}

/**
 * Share of packets of 200 bytes received at a signal strength.
 *
 * @param speed: enum m17Speed.
 * @param baseband: of the transmission.
 * @param cn0: carrier to noise density in dBHz.
 * @return percent.
 */
static int share(const int speed, const std::vector<float> &baseband,
                 const float cn0)
{
    static constexpr uint32_t TRIES = 20;
    int good = 0;

    for (uint32_t seed = 0; seed < TRIES; seed++) {
        const std::vector<float> received = overFm(baseband, cn0, seed);
        Packet packet;
        good += (speed == M17_SPEED_NORMAL) ?
                    receiveNormal(received, packet) :
                    receive(received, formatOf(speed), packet);
    }

    return (good * 100) / TRIES;
}

/*
 * Not a test: prints how strong a signal each speed needs, for the table in
 * docs/specs/m17-fast.md. SPEED=n m17_fast_test "[.sweep]"
 */
TEST_CASE("Sweep of the signal strength", "[.sweep]")
{
    const char *only = getenv("SPEED");
    for (int speed = 0; speed < M17_SPEED_NUM; speed++) {
        if ((only != nullptr) && (atoi(only) != speed))
            continue;
        const std::vector<uint8_t> data = someData(200);
        Packet sent;
        sent.build(PacketProtocol::IPV4, data.data(), data.size());
        const std::vector<float> baseband =
            (speed == M17_SPEED_NORMAL) ? normalTransmission(sent) :
                                          transmission(formatOf(speed), sent);

        printf("%d:", speed);
        const char *strength = getenv("CN0");
        const int first = (strength != nullptr) ? atoi(strength) : 45;
        const int last = (strength != nullptr) ? first : 67;
        for (int cn0 = first; cn0 <= last; cn0++)
            printf(" %d=%d%%", cn0, share(speed, baseband, cn0));
        printf("\n");
    }
}

/*
 * Not a test: prints for each signal strength what becomes of the frames of
 * voice transmissions: heard right, dropped, heard wrong, and link setups
 * received, in percent. CN0=n m17_fast_test "[.voicesweep]"
 */
TEST_CASE("Sweep of voice", "[.voicesweep]")
{
    static constexpr size_t FRAMES = 50;
    static constexpr uint32_t TRIES = 12;
    const char *only = getenv("CN0");

    const std::vector<frame_t> frames = M17Signal::voiceFrames(FRAMES);
    std::vector<int8_t> symbols = M17Signal::m17Symbols(frames);
    symbols.insert(symbols.end(), FRAME_SYMBOLS, 0);

    std::vector<StreamFrame> sent;
    for (size_t i = 1; i <= FRAMES; i++) {
        FrameDecoder decoder;
        decoder.reset();
        REQUIRE(decoder.decodeFrame(frames[i]) == FrameType::STREAM);
        sent.push_back(decoder.getStreamFrame());
    }

    Fir<std::tuple_size<decltype(rrc_taps_48k)>::value> rrc(rrc_taps_48k);
    std::vector<float> baseband;
    for (int8_t symbol : symbols) {
        for (size_t s = 0; s < 10; s++)
            baseband.push_back(rrc((s == 0) ? (symbol * GAIN) : 0.0f));
    }

    for (int cn0 = 42; cn0 <= 52; cn0++) {
        if ((only != nullptr) && (atoi(only) != cn0))
            continue;

        size_t right = 0;
        size_t dropped = 0;
        size_t wrong = 0;
        size_t setups = 0;
        for (uint32_t seed = 0; seed < TRIES; seed++) {
            const std::vector<float> received = overFm(baseband, cn0, seed);
            auto demodulator = std::make_unique<Demodulator>();
            auto decoder = std::make_unique<FrameDecoder>();
            demodulator->init();
            decoder->reset();

            StreamFrame last;
            bool setup = false;
            for (size_t i = 0; i < received.size(); i += 2) {
                const float value = std::min(std::max(received[i], -32767.0f),
                                             32767.0f);
                if (!demodulator->sample(static_cast<int16_t>(value)))
                    continue;

                const FrameType type = decodeLast(*decoder, *demodulator);
                if (type == FrameType::LINK_SETUP) {
                    LinkSetupFrame lsf = decoder->getLsf();
                    setup |= lsf.valid();
                }
                if (type != FrameType::STREAM)
                    continue;

                const StreamFrame now = decoder->getStreamFrame();
                bool known = false;
                for (const StreamFrame &frame : sent)
                    known |= memcmp(&frame, &now, sizeof(now)) == 0;

                if (memcmp(&last, &now, sizeof(now)) == 0)
                    dropped++;
                else if (known)
                    right++;
                else
                    wrong++;
                last = now;
            }
            setups += setup ? 1 : 0;
        }

        const size_t all = FRAMES * TRIES;
        printf("%d: right %zu dropped %zu wrong %zu setup %zu\n", cn0,
               (right * 1000) / all, (dropped * 1000) / all,
               (wrong * 1000) / all, (setups * 100) / TRIES);
    }
}
