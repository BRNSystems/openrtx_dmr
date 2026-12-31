/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/YSF/Modulator.hpp"
#include "protocols/M17/Utils.hpp"
#include <algorithm>

using namespace YSF;

/*
 * Preamble: alternating +3 and -3, as MMDVM sends it (YSFTX.cpp,
 * YSF_START_SYNC 0x77).
 */
static constexpr uint8_t PREAMBLE_BYTE = 0x77;

Modulator::Modulator()
    : idleBuffer(nullptr)
    , outStream(-1)
    , outPath(-1)
    , rrc(RRC_TAPS_48K)
    , rrcGain(RRC_GAIN)
    , txRunning(false)
    , invPhase(false)
    , chipPath(false)
{
}

Modulator::~Modulator()
{
    terminate();
}

void Modulator::init()
{
#ifdef CONFIG_YSF_CHIP
    if (chipPath) {
        symbolOut.init();
        txRunning = false;
        return;
    }
#endif

    basebandBuffer = std::make_unique<int16_t[]>(2 * HALF_SAMPLES);
    idleBuffer = basebandBuffer.get();
    txRunning = false;
    rrc.reset();
#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
#endif
#ifdef CONFIG_TX_LOW_SHELF
    lowShelf.reset();
#endif
}

void Modulator::setChipPath(const bool chip)
{
    chipPath = chip;
}

void Modulator::setDeviation(const uint16_t hz)
{
    rrcGain = RRC_GAIN * static_cast<float>(hz) / DEVIATION_HZ;
}

void Modulator::terminate()
{
#ifdef CONFIG_YSF_CHIP
    if (chipPath) {
        symbolOut.terminate();
        txRunning = false;
        return;
    }
#endif

    if (txRunning) {
        audioStream_terminate(outStream);
        txRunning = false;
    }

    audioPath_release(outPath);
    outPath = -1;
    basebandBuffer.reset();
}

bool Modulator::start()
{
    if (txRunning)
        return true;

#ifdef CONFIG_YSF_CHIP
    if (chipPath) {
        txRunning = symbolOut.start();
        return txRunning;
    }
#endif

    outPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (outPath < 0)
        return false;

    outStream = audioStream_start(outPath, basebandBuffer.get(),
                                  2 * HALF_SAMPLES, TX_SAMPLE_RATE,
                                  STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (outStream < 0) {
        audioPath_release(outPath);
        outPath = -1;
        return false;
    }

    idleBuffer = outputStream_getIdleBuffer(outStream);
    txRunning = true;
    return true;
}

void Modulator::sendPreamble(const size_t frames)
{
    frame_t frame;
    frame.fill(PREAMBLE_BYTE);

    for (size_t i = 0; i < frames; i++)
        sendFrame(frame);
}

void Modulator::sendFrame(const frame_t &frame)
{
    const size_t halfBytes = FRAME_BYTES / 2;

    for (size_t half = 0; half < 2; half++) {
        auto it = symbols.begin();
        for (size_t i = 0; i < halfBytes; i++) {
            auto sym = M17::byteToSymbols(frame[(half * halfBytes) + i]);
            it = std::copy(sym.begin(), sym.end(), it);
        }

        sendHalf();
    }
}

void Modulator::stop()
{
    if (txRunning == false)
        return;

#ifdef CONFIG_YSF_CHIP
    if (chipPath) {
        symbolOut.stop();
        txRunning = false;
        return;
    }
#endif

    audioStream_stop(outStream);
    txRunning = false;
    idleBuffer = basebandBuffer.get();
    audioPath_release(outPath);
    outPath = -1;
    rrc.reset();
#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
#endif
#ifdef CONFIG_TX_LOW_SHELF
    lowShelf.reset();
#endif
}

void Modulator::invertPhase(const bool invert)
{
    invPhase = invert;
}

void Modulator::sendHalf()
{
#ifdef CONFIG_YSF_CHIP
    if (chipPath) {
        if (invPhase) {
            for (auto &sym : symbols)
                sym = -sym;
        }

        symbolOut.write(symbols.data(), symbols.size());
        return;
    }
#endif

    if ((txRunning == false) || (audioPath_getStatus(outPath) != PATH_OPEN))
        return;

    for (size_t i = 0; i < HALF_SAMPLES; i++) {
        const size_t phase = i % SAMPLES_PER_SYMBOL;
        if (phase == 0)
            rrc.input(symbols[i / SAMPLES_PER_SYMBOL] * rrcGain);

        float out = rrc.output(phase);
#ifdef CONFIG_TX_LOW_SHELF
        out = lowShelf(out);
#endif
#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
        out = pwmComp(out);
#endif
        if (invPhase)
            out = -out;

        // Roll-off 0.2 rings more than the 0.5 of M17: never wrap round
        if (out > INT16_MAX)
            out = INT16_MAX;
        if (out < INT16_MIN)
            out = INT16_MIN;

        idleBuffer[i] = static_cast<int16_t>(out);
    }

    // Wait for the other half to be sent, then fill it next
    outputStream_sync(outStream, true);
    idleBuffer = outputStream_getIdleBuffer(outStream);
}
