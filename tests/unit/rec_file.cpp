/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>

#include "core/rec_file.h"
#include "core/recorder.h"
#include "core/state.h"
#include "rtx/rtx.h"

static struct recHeader dmrHeader()
{
    struct recHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.frequency = 438500000;
    hdr.srcId = 2300123;
    hdr.dstId = 9;
    hdr.start = { 26, 12, 23, 15, 30, 7 };
    hdr.format = REC_FORMAT_AMBE;
    hdr.mode = OPMODE_DMR;
    hdr.flags = REC_FLAG_RX;
    return hdr;
}

TEST_CASE("Recording header round trip", "[recorder][file]")
{
    uint8_t buf[REC_HEADER_MAX];
    struct recHeader hdr = dmrHeader();
    strcpy(hdr.callsign, "OM0ABC");

    recFile_writeHeader(&hdr, buf);
    REQUIRE(memcmp(buf, "ORVR", 4) == 0);
    REQUIRE(buf[4] == REC_FILE_VERSION);
    REQUIRE(buf[5] == REC_HEADER_SIZE);
    REQUIRE(buf[7] == 9);
    REQUIRE(buf[8] == REC_FRAME_MS);
    // Little-endian frequency at offset 20
    REQUIRE(buf[20] == (438500000 & 0xFF));
    REQUIRE(buf[23] == (438500000 >> 24));

    struct recHeader back;
    REQUIRE(recFile_parseHeader(buf, sizeof(buf), &back) == 0);
    REQUIRE(back.frequency == hdr.frequency);
    REQUIRE(back.srcId == hdr.srcId);
    REQUIRE(back.dstId == hdr.dstId);
    REQUIRE(back.format == REC_FORMAT_AMBE);
    REQUIRE(back.mode == OPMODE_DMR);
    REQUIRE(back.flags == REC_FLAG_RX);
    REQUIRE(back.headerSize == REC_HEADER_SIZE);
    REQUIRE(back.start.year == 26);
    REQUIRE(back.start.second == 7);
    REQUIRE(strcmp(back.callsign, "OM0ABC") == 0);
}

TEST_CASE("Recording header refusals", "[recorder][file]")
{
    uint8_t buf[REC_HEADER_MAX];
    struct recHeader hdr = dmrHeader();
    struct recHeader back;

    recFile_writeHeader(&hdr, buf);

    SECTION("Short")
    {
        REQUIRE(recFile_parseHeader(buf, REC_HEADER_SIZE - 1, &back)
                == -EINVAL);
    }

    SECTION("Magic")
    {
        buf[0] = 'X';
        REQUIRE(recFile_parseHeader(buf, sizeof(buf), &back) == -EINVAL);
    }

    SECTION("Version 0")
    {
        buf[4] = 0;
        REQUIRE(recFile_parseHeader(buf, sizeof(buf), &back) == -EINVAL);
    }

    SECTION("Unknown format")
    {
        buf[6] = 7;
        REQUIRE(recFile_parseHeader(buf, sizeof(buf), &back) == -EINVAL);
    }

    SECTION("Frame size not the format's")
    {
        buf[7] = 8;
        REQUIRE(recFile_parseHeader(buf, sizeof(buf), &back) == -EINVAL);
    }

    SECTION("A later version with a longer header plays")
    {
        buf[4] = 2;
        buf[5] = 64;
        REQUIRE(recFile_parseHeader(buf, sizeof(buf), &back) == 0);
        REQUIRE(back.headerSize == 64);
    }
}

TEST_CASE("Recording frame count", "[recorder][file]")
{
    struct recHeader hdr = dmrHeader();
    hdr.headerSize = REC_HEADER_SIZE;

    REQUIRE(recFile_frameSize(REC_FORMAT_CODEC2) == 8);
    REQUIRE(recFile_frameSize(REC_FORMAT_AMBE) == 9);
    REQUIRE(recFile_frameSize(0) == 0);
    REQUIRE(recFile_frameCount(&hdr, REC_HEADER_SIZE) == 0);
    REQUIRE(recFile_frameCount(&hdr, REC_HEADER_SIZE + 9 * 50) == 50);
    // A frame cut by a power cut is not counted
    REQUIRE(recFile_frameCount(&hdr, REC_HEADER_SIZE + 9 * 50 + 4) == 50);
}

TEST_CASE("Recording file names", "[recorder][file]")
{
    char name[REC_NAME_SIZE];
    struct recHeader hdr = dmrHeader();

    recFile_name(&hdr, 0, name);
    REQUIRE(strcmp(name, "2026-12-23_1530_dmr.amb") == 0);

    recFile_name(&hdr, 2, name);
    REQUIRE(strcmp(name, "2026-12-23_1530_dmr_2.amb") == 0);

    hdr.format = REC_FORMAT_CODEC2;
    hdr.mode = OPMODE_M17;
    recFile_name(&hdr, 0, name);
    REQUIRE(strcmp(name, "2026-12-23_1530_m17.c2") == 0);

    hdr.mode = OPMODE_DMR2;
    recFile_name(&hdr, REC_NAME_SUFFIX_MAX, name);
    REQUIRE(strcmp(name, "2026-12-23_1530_dmr2_99.c2") == 0);

    hdr.mode = 0;
    hdr.flags = REC_FLAG_MIC | REC_FLAG_MANUAL;
    recFile_name(&hdr, 0, name);
    REQUIRE(strcmp(name, "2026-12-23_1530_mic.c2") == 0);

    // A clock not set
    memset(&hdr.start, 0, sizeof(hdr.start));
    hdr.mode = OPMODE_FM;
    hdr.flags = REC_FLAG_RX;
    recFile_name(&hdr, 0, name);
    REQUIRE(strcmp(name, "2000-00-00_0000_fm.c2") == 0);

    // Fields out of range still fit
    memset(&hdr.start, 0xFF, sizeof(hdr.start));
    recFile_name(&hdr, 99, name);
    REQUIRE(strlen(name) < REC_NAME_SIZE);

    REQUIRE(recFile_isRecording("2026-12-23_1530_dmr.amb"));
    REQUIRE(recFile_isRecording("x.c2"));
    REQUIRE_FALSE(recFile_isRecording("notes.txt"));
    REQUIRE_FALSE(recFile_isRecording("c2"));
}

static uint32_t u32At(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

TEST_CASE("Recording as WAV", "[recorder][file][wav]")
{
    uint8_t buf[REC_HEADER_MAX];
    struct recHeader hdr = dmrHeader();
    hdr.format = REC_FORMAT_PCM;
    hdr.mode = OPMODE_FM;
    hdr.dataBytes = 3200;

    SECTION("16-bit PCM: RIFF layout and round trip")
    {
        const size_t size = recFile_writeHeader(&hdr, buf);
        REQUIRE(size == 100);
        REQUIRE(memcmp(buf, "RIFF", 4) == 0);
        REQUIRE(u32At(buf + 4) == size - 8 + 3200);
        REQUIRE(memcmp(buf + 8, "WAVEfmt ", 8) == 0);
        REQUIRE(u32At(buf + 16) == 16);
        REQUIRE(buf[20] == 1);         // PCM
        REQUIRE(u32At(buf + 24) == 8000);
        REQUIRE(u32At(buf + 28) == 16000);
        REQUIRE(buf[34] == 16);
        REQUIRE(memcmp(buf + 36, "orvr", 4) == 0);
        REQUIRE(memcmp(buf + 44, "ORVR", 4) == 0);
        REQUIRE(memcmp(buf + 92, "data", 4) == 0);
        REQUIRE(u32At(buf + 96) == 3200);

        struct recHeader back;
        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE(back.format == REC_FORMAT_PCM);
        REQUIRE(back.headerSize == size);
        REQUIRE(back.dataBytes == 3200);
        REQUIRE(back.frequency == hdr.frequency);
        REQUIRE(back.mode == OPMODE_FM);
        REQUIRE(recFile_frameCount(&back, size + 3200) == 10);
        // Bytes past the data chunk are not frames
        REQUIRE(recFile_frameCount(&back, size + 4000) == 10);

        // The sizes written again at a commit
        uint8_t riff[4], data[4];
        back.dataBytes = 6400;
        recFile_wavSizes(&back, riff, data);
        REQUIRE(u32At(riff) == size - 8 + 6400);
        REQUIRE(u32At(data) == 6400);

        char name[REC_NAME_SIZE];
        recFile_name(&hdr, 0, name);
        REQUIRE(strcmp(name, "2026-12-23_1530_fm.wav") == 0);
        REQUIRE(recFile_isRecording(name));
    }

    SECTION("mu-law")
    {
        hdr.format = REC_FORMAT_ULAW;
        const size_t size = recFile_writeHeader(&hdr, buf);
        REQUIRE(size == 102);
        REQUIRE(buf[20] == 7);
        REQUIRE(buf[34] == 8);

        struct recHeader back;
        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE(back.format == REC_FORMAT_ULAW);
        REQUIRE(recFile_frameSize(back.format) == 160);
    }

    SECTION("A WAV from a PC, without the orvr chunk")
    {
        static const uint8_t pc[] = {
            'R', 'I', 'F', 'F', 46, 0, 0, 0, 'W', 'A', 'V', 'E',
            'L', 'I', 'S', 'T', 3, 0, 0, 0, 'a', 'b', 'c', 0,
            'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0,
            0x40, 0x1F, 0, 0, 0x80, 0x3E, 0, 0, 2, 0, 16, 0,
            'd', 'a', 't', 'a', 0, 0, 0, 0,
        };
        struct recHeader back;
        REQUIRE(recFile_parseHeader(pc, sizeof(pc), &back) == 0);
        REQUIRE(back.format == REC_FORMAT_PCM);
        REQUIRE(back.headerSize == sizeof(pc));
        REQUIRE(back.mode == 0);
        REQUIRE(back.rate == 8000);
        // Data size 0, as a stream: up to the end of the file
        REQUIRE(recFile_frameCount(&back, sizeof(pc) + 640) == 2);

        uint8_t stereo[sizeof(pc)];
        memcpy(stereo, pc, sizeof(pc));
        stereo[34] = 2;
        REQUIRE(recFile_parseHeader(stereo, sizeof(stereo), &back)
                == -EINVAL);
        memcpy(stereo, pc, sizeof(pc));
        stereo[36] = 0x44; // 44100 Hz
        stereo[37] = 0xAC;
        REQUIRE(recFile_parseHeader(stereo, sizeof(stereo), &back)
                == -EPROTONOSUPPORT);
        // The data chunk past what was read
        REQUIRE(recFile_parseHeader(pc, 40, &back) == -EINVAL);
    }
}

TEST_CASE("Recording as WAV at 16 kHz", "[recorder][file][wav]")
{
    uint8_t buf[REC_HEADER_MAX];
    struct recHeader hdr = dmrHeader();
    hdr.format = REC_FORMAT_PCM;
    hdr.mode = OPMODE_FM;
    hdr.dataBytes = 3200;

    SECTION("The fmt chunk carries the rate and byte rate")
    {
        hdr.rate = REC_RATE_16K;
        const size_t size = recFile_writeHeader(&hdr, buf);
        REQUIRE(size == 100);
        REQUIRE(u32At(buf + 24) == 16000);
        REQUIRE(u32At(buf + 28) == 32000);
        REQUIRE(buf[32] == 2); // Block align

        struct recHeader back;
        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE(back.rate == REC_RATE_16K);
        REQUIRE(back.format == REC_FORMAT_PCM);
        // A frame is 160 samples at either rate
        REQUIRE(recFile_frameCount(&back, size + 3200) == 10);
    }

    SECTION("mu-law at 16 kHz")
    {
        hdr.format = REC_FORMAT_ULAW;
        hdr.rate = REC_RATE_16K;
        const size_t size = recFile_writeHeader(&hdr, buf);
        REQUIRE(u32At(buf + 24) == 16000);
        REQUIRE(u32At(buf + 28) == 16000);

        struct recHeader back;
        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE(back.rate == REC_RATE_16K);
    }

    SECTION("No rate in the header means 8 kHz")
    {
        hdr.rate = 0;
        const size_t size = recFile_writeHeader(&hdr, buf);
        REQUIRE(u32At(buf + 24) == 8000);

        struct recHeader back;
        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE(back.rate == REC_RATE_8K);
    }

    SECTION("Other rates are refused, as such")
    {
        hdr.rate = REC_RATE_16K;
        const size_t size = recFile_writeHeader(&hdr, buf);
        const uint32_t rates[] = { 11025, 22050, 32000, 44100, 48000, 12000 };
        for (const uint32_t hz : rates) {
            buf[24] = (uint8_t)hz;
            buf[25] = (uint8_t)(hz >> 8);
            buf[26] = (uint8_t)(hz >> 16);
            buf[27] = (uint8_t)(hz >> 24);
            struct recHeader back;
            INFO("rate " << hz);
            REQUIRE(recFile_parseHeader(buf, size, &back)
                    == -EPROTONOSUPPORT);
        }
    }

    SECTION("A recorder header file is 8 kHz")
    {
        hdr.format = REC_FORMAT_CODEC2;
        recFile_writeHeader(&hdr, buf);
        struct recHeader back;
        back.rate = 1;
        REQUIRE(recFile_parseHeader(buf, sizeof(buf), &back) == 0);
        REQUIRE(back.rate == REC_RATE_8K);
    }
}

TEST_CASE("G.711 mu-law", "[recorder][file][wav]")
{
    REQUIRE(recFile_ulawEncode(0) == 0xFF);
    REQUIRE(recFile_ulawDecode(0xFF) == 0);
    REQUIRE(recFile_ulawEncode(32767) == 0x80);
    REQUIRE(recFile_ulawEncode(-32768) == 0x00);
    REQUIRE(recFile_ulawDecode(0x80) == 32124);
    REQUIRE(recFile_ulawDecode(0x00) == -32124);

    // Every code decodes and encodes back to itself (but -0, 0x7F)
    for (int c = 0; c < 256; c++) {
        if (c == 0x7F)
            continue;
        REQUIRE(recFile_ulawEncode(recFile_ulawDecode((uint8_t)c)) == c);
    }

    // The error stays within the step of the segment
    for (int v = -32000; v <= 32000; v += 7) {
        const int back = recFile_ulawDecode(recFile_ulawEncode((int16_t)v));
        const int err = (back > v) ? back - v : v - back;
        REQUIRE(err <= ((v < 0 ? -v : v) / 16) + 8);
    }
}

TEST_CASE("Recording as IMA ADPCM WAV", "[recorder][file][wav]")
{
    uint8_t buf[REC_HEADER_MAX];
    struct recHeader hdr = dmrHeader();
    hdr.format = REC_FORMAT_ADPCM;
    hdr.mode = OPMODE_FM;
    hdr.dataBytes = 10 * 84;
    hdr.samples = 10 * 161;

    REQUIRE(recFile_isWav(REC_FORMAT_ADPCM));
    REQUIRE(recFile_frameSize(REC_FORMAT_ADPCM) == 84);

    SECTION("fmt and fact chunks")
    {
        hdr.rate = REC_RATE_8K;
        const size_t size = recFile_writeHeader(&hdr, buf);
        REQUIRE(size == 116);
        REQUIRE(memcmp(buf + 12, "fmt ", 4) == 0);
        REQUIRE(u32At(buf + 16) == 20);
        REQUIRE(buf[20] == 0x11); // Format tag
        REQUIRE(buf[22] == 1);    // Mono
        REQUIRE(u32At(buf + 24) == 8000);
        REQUIRE(u32At(buf + 28) == 8000 * 84 / 161);
        REQUIRE(buf[32] == 84);  // Block align
        REQUIRE(buf[34] == 4);   // Bits a sample
        REQUIRE(buf[36] == 2);   // cbSize
        REQUIRE(buf[38] == 161); // Samples a block
        REQUIRE(memcmp(buf + 40, "fact", 4) == 0);
        REQUIRE(u32At(buf + 44) == 4);
        REQUIRE(u32At(buf + REC_WAV_FACT_OFS) == 10 * 161);
        REQUIRE(memcmp(buf + 108, "data", 4) == 0);
        REQUIRE(u32At(buf + 112) == 840);
        REQUIRE(u32At(buf + REC_WAV_RIFF_OFS) == 116 - 8 + 840);

        struct recHeader back;
        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE(back.format == REC_FORMAT_ADPCM);
        REQUIRE(back.rate == REC_RATE_8K);
        REQUIRE(back.headerSize == 116);
        REQUIRE(back.frequency == hdr.frequency);
        REQUIRE(recFile_frameCount(&back, size + 840) == 10);
    }

    SECTION("The sizes patched at the end")
    {
        hdr.rate = REC_RATE_16K;
        const size_t size = recFile_writeHeader(&hdr, buf);
        hdr.headerSize = (uint16_t)size;
        hdr.dataBytes = 84 * 1000 + 50;
        hdr.samples = 1000 * 161;
        uint8_t riff[4];
        uint8_t data[4];
        uint8_t fact[4];
        recFile_wavSizes(&hdr, riff, data);
        REQUIRE(recFile_wavFact(&hdr, fact));
        REQUIRE(u32At(fact) == 1000 * 161);
        REQUIRE(u32At(data) == 84 * 1000 + 50);
        REQUIRE(u32At(buf + 28) == 16000 * 84 / 161);

        hdr.format = REC_FORMAT_PCM;
        REQUIRE_FALSE(recFile_wavFact(&hdr, fact));
    }

    SECTION("Other block sizes are refused, as such")
    {
        const size_t size = recFile_writeHeader(&hdr, buf);
        struct recHeader back;

        buf[32] = 0; // Block align 256, as sox writes
        buf[33] = 1;
        REQUIRE(recFile_parseHeader(buf, size, &back) == -EPROTONOSUPPORT);
        buf[32] = 84;
        buf[33] = 0;
        buf[38] = 0xF9; // 505 samples a block
        buf[39] = 0x01;
        REQUIRE(recFile_parseHeader(buf, size, &back) == -EPROTONOSUPPORT);
        buf[38] = 161;
        buf[39] = 0;
        buf[34] = 3; // 3-bit ADPCM
        REQUIRE(recFile_parseHeader(buf, size, &back) == -EINVAL);
    }

    SECTION("Incomplete ADPCM format extension is refused")
    {
        const size_t size = recFile_writeHeader(&hdr, buf);
        struct recHeader back;

        buf[36] = 0;
        REQUIRE(recFile_parseHeader(buf, size, &back) == -EINVAL);
    }

    SECTION("Fact carries the exact sample count")
    {
        hdr.dataBytes = 2 * 84;
        hdr.samples = 161 + 23;
        const size_t size = recFile_writeHeader(&hdr, buf);
        struct recHeader back;

        REQUIRE(u32At(buf + REC_WAV_FACT_OFS) == hdr.samples);
        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE(back.hasSamples);
        REQUIRE(recFile_adpcmSamples(&back) == hdr.samples);

        memcpy(buf + 40, "JUNK", 4);
        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE_FALSE(back.hasSamples);
        REQUIRE(recFile_adpcmSamples(&back) == 2 * 161);
    }

    SECTION("Empty and invalid fact counts")
    {
        hdr.dataBytes = 0;
        hdr.samples = 0;
        const size_t size = recFile_writeHeader(&hdr, buf);
        struct recHeader back;

        REQUIRE(recFile_parseHeader(buf, size, &back) == 0);
        REQUIRE(back.hasSamples);
        REQUIRE(recFile_adpcmSamples(&back) == 0);
        buf[REC_WAV_FACT_OFS] = 1;
        REQUIRE(recFile_parseHeader(buf, size, &back) == -EINVAL);
    }

    SECTION("Named .wav")
    {
        char name[REC_NAME_SIZE];
        recFile_name(&hdr, 0, name);
        REQUIRE(strcmp(name + strlen(name) - 4, ".wav") == 0);
    }
}

TEST_CASE("Recording format preserves legacy mu-law settings", "[recorder]")
{
    state.settings.recMemoFormat = REC_CHOICE_ULAW;
    state.settings.recFmFormat = REC_CHOICE_WAV;
    state.settings.recWavFormat = REC_WAV_ADPCM;
    REQUIRE(recorder_rawFormat(true) == REC_FORMAT_ULAW);
    REQUIRE(recorder_rawFormat(false) == REC_FORMAT_ADPCM);

    state.settings.recWavFormat = REC_WAV_PCM;
    REQUIRE(recorder_rawFormat(true) == REC_FORMAT_ULAW);
    REQUIRE(recorder_rawFormat(false) == REC_FORMAT_PCM);
}
