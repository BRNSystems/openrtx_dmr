/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * M17 test signal tool: writes the 24 kHz baseband of an SMS or a voice
 * stream, as signed 16-bit samples, for an SDR to frequency modulate and
 * send to a radio (scripts/sdr_test.py m17-tx).
 *
 * Build:   meson compile -C build_linux m17_signal_tool
 * Run:     ./build_linux/m17_signal_tool [-f SRC] [-t DST] -s TEXT out.raw
 *          ./build_linux/m17_signal_tool [-f SRC] [-t DST] -v FRAMES out.raw
 *
 * A unit symbol is 1000 in the output, so +-3 symbols peak near 3000 after
 * the RRC filter.
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <getopt.h>
#include <vector>
#include "core/crc.h"
#include "protocols/M17/Callsign.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/LinkSetupFrame.hpp"
#include "protocols/M17/PacketFrame.hpp"
#include "M17Signal.hpp"

using namespace M17;

static constexpr uint8_t SMS_TYPE = 0x05;   ///< M17 packet type of an SMS.
static constexpr float UNIT = 1000.0f;      ///< Amplitude of a unit symbol.
static constexpr size_t TAIL_SYMBOLS = 480; ///< 100 ms of silence after.

static void printHelp()
{
    puts("Usage: m17_signal_tool [options] out.raw");
    puts("  -f SRC     source callsign (default N0CALL)");
    puts("  -t DST     destination callsign (default ALL)");
    puts("  -s TEXT    an SMS with this text");
    puts("  -v FRAMES  a voice stream of this many 40 ms frames");
    puts("  -h         this help");
}

static LinkSetupFrame linkSetup(const char *src, const char *dst,
                                const uint8_t dataMode, const uint8_t dataType)
{
    LinkSetupFrame lsf;
    streamType_t type;

    lsf.clear();
    lsf.setSource(Callsign(src));
    lsf.setDestination(Callsign(dst));
    type.value = 0;
    type.fields.dataMode = dataMode;
    type.fields.dataType = dataType;
    lsf.setType(type);

    return lsf;
}

/*
 * Frames of an SMS: LSF, packet frames of the type, text, NUL and CRC, EOT.
 */
static std::vector<frame_t> smsFrames(LinkSetupFrame lsf,
                                      const char *text)
{
    const size_t dataSize = PacketFrame::DATA_SIZE;
    std::vector<uint8_t> packet(1, SMS_TYPE);
    const size_t len = strlen(text);

    packet.insert(packet.end(), text, text + len);
    packet.push_back(0x00);
    const uint16_t crc = crc_m17(packet.data(), packet.size());
    packet.push_back(crc >> 8);
    packet.push_back(crc & 0xFF);

    const size_t numFrames = (packet.size() + dataSize - 1) / dataSize;
    const size_t lastBytes = packet.size() - ((numFrames - 1) * dataSize);
    packet.resize(numFrames * dataSize, 0x00);

    FrameEncoder encoder;
    std::vector<frame_t> frames(1);
    encoder.encodeLsf(lsf, frames.back());
    for (size_t i = 0; i < numFrames; i++) {
        const bool last = (i + 1) == numFrames;
        PacketFrame pf;
        std::memcpy(pf.data(), &packet[i * dataSize], dataSize);
        pf.setEof(last);
        pf.setCounter(last ? lastBytes : i);
        frames.emplace_back();
        encoder.encodePacketFrame(pf, frames.back());
    }

    frames.emplace_back();
    encoder.encodeEotFrame(frames.back());
    return frames;
}

int main(int argc, char *argv[])
{
    const char *src = "N0CALL";
    const char *dst = "ALL";
    const char *text = nullptr;
    size_t voice = 0;
    int opt;

    while ((opt = getopt(argc, argv, "f:t:s:v:h")) != -1) {
        switch (opt) {
            case 'f':
                src = optarg;
                break;
            case 't':
                dst = optarg;
                break;
            case 's':
                text = optarg;
                break;
            case 'v':
                voice = strtoul(optarg, nullptr, 10);
                break;
            default:
                printHelp();
                return (opt == 'h') ? 0 : -1;
        }
    }

    if ((optind >= argc) || ((text == nullptr) == (voice == 0))) {
        puts("Error: give an output file and one of -s or -v");
        printHelp();
        return -1;
    }

    std::vector<frame_t> frames;
    if (text != nullptr) {
        frames = smsFrames(linkSetup(src, dst, DATAMODE_PACKET, DATATYPE_DATA),
                           text);
    } else {
        // M17Signal's voice frames carry its own callsigns
        frames = M17Signal::voiceFrames(voice);
    }

    std::vector<int8_t> symbols = M17Signal::m17Symbols(frames);
    symbols.insert(symbols.end(), TAIL_SYMBOLS, 0);
    const std::vector<int16_t> baseband =
        M17Signal::rrcBaseband(symbols, UNIT);

    FILE *out = fopen(argv[optind], "wb");
    if (out == nullptr) {
        puts("Error: cannot open the output file");
        return -1;
    }
    fwrite(baseband.data(), sizeof(int16_t), baseband.size(), out);
    fclose(out);

    printf("%zu frames, %zu samples at 24 kHz\n", frames.size(),
           baseband.size());
    return 0;
}
