/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <new>
#include <cstddef>
#include <cstring>
#include <algorithm>
#include "protocols/M17/Modulator.hpp"
#include "protocols/M17/Utils.hpp"
#include "protocols/M17/DSP.hpp"

/*
 * The emulator writes the baseband to a file, unless CONFIG_M17_TX_STREAM asks
 * for the audio stream the radios have: tests/platform/m17_net_tool.cpp
 */
#if defined(PLATFORM_LINUX) && !defined(CONFIG_M17_TX_STREAM)
#define BASEBAND_TO_FILE
#include <stdio.h>
#endif

using namespace M17;


Modulator::Modulator() : fastShaper(nullptr), outPath(-1), rrcGain(RRC_GAIN), invPhase(false),
    chipPath(false)
{

}

Modulator::~Modulator()
{
    terminate();
}

void Modulator::init()
{
    #ifdef CONFIG_M17_CHIP
    if(chipPath)
    {
        symbolOut.init();
        txRunning = false;
        return;
    }
    #endif

    /*
     * Allocate a chunk of memory to contain two complete buffers for baseband
     * audio.
     */

    baseband_buffer = std::make_unique< int16_t[] >(2 * FRAME_SAMPLES);
    rrcFilter       = std::make_unique< RrcFilter48k >(rrc_taps_48k);
    idleBuffer      = baseband_buffer.get();
    txRunning       = false;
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
    rrcGain = RRC_GAIN * static_cast< float >(hz) / DEVIATION_HZ;
}

void Modulator::terminate()
{
    #ifdef CONFIG_M17_CHIP
    if(chipPath)
    {
        symbolOut.terminate();
        txRunning = false;
        return;
    }
    #endif

    // Terminate an ongoing stream, if present
    if(txRunning)
    {
        audioStream_terminate(outStream);
        txRunning = false;
    }

    // Always ensure that outgoing audio path is closed
    audioPath_release(outPath);

    // Deallocate memory.
    baseband_buffer.reset();
    rrcFilter.reset();
}

bool Modulator::start()
{
    if(txRunning)
        return true;

    #ifdef CONFIG_M17_CHIP
    if(chipPath)
    {
        txRunning = symbolOut.start();
        return txRunning;
    }
    #endif

    #ifndef BASEBAND_TO_FILE
    outPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if(outPath < 0)
        return false;

    outStream = audioStream_start(outPath, baseband_buffer.get(),
                                  2*FRAME_SAMPLES, TX_SAMPLE_RATE,
                                  STREAM_OUTPUT | BUF_CIRC_DOUBLE);

    if(outStream < 0)
        return false;

    idleBuffer = outputStream_getIdleBuffer(outStream);
    #endif

    txRunning = true;

    return true;
}

void Modulator::sendPreamble(const bool bert, const size_t frames)
{
    // Fill symbol buffer with preamble, made of alternated +3 and -3 symbols
    const int8_t first = bert ? -3 : +3;
    for(size_t i = 0; i < symbols.size(); i += 2)
    {
        symbols[i]     = first;
        symbols[i + 1] = -first;
    }

    for (size_t frame = 0; frame < frames; frame++)
        sendSymbols();
}

void Modulator::sendFrame(const frame_t& frame)
{
    auto it = symbols.begin();
    for(size_t i = 0; i < frame.size(); i++)
    {
        auto sym = byteToSymbols(frame[i]);
        it       = std::copy(sym.begin(), sym.end(), it);
    }

    sendSymbols();
}

void Modulator::sendFastFrame()
{
    // Nothing after the sync word: the shaper adds it
    symbols.fill(0);
    auto it = symbols.begin();
    for(size_t i = 0; i < PACKET_SYNC_WORD.size(); i++)
    {
        auto sym = byteToSymbols(PACKET_SYNC_WORD[i]);
        it       = std::copy(sym.begin(), sym.end(), it);
    }

    sendSymbols();
}

void Modulator::setFastShaper(FastShaper *shaper)
{
    fastShaper = shaper;
}

void Modulator::stop()
{
    if(txRunning == false)
        return;

    #ifdef CONFIG_M17_CHIP
    if(chipPath)
    {
        symbolOut.stop();
        txRunning = false;
        return;
    }
    #endif

    audioStream_stop(outStream);
    txRunning  = false;
    idleBuffer = baseband_buffer.get();
    audioPath_release(outPath);

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
    #endif
    #ifdef CONFIG_TX_LOW_SHELF
    lowShelf.reset();
    #endif
}

void Modulator::invertPhase(const bool status)
{
    invPhase = status;
}


void Modulator::sendSymbols()
{
    #ifdef CONFIG_M17_CHIP
    if(chipPath)
    {
        // Inverted for the write only: the preamble sends it four times
        if(invPhase)
        {
            for(auto& sym : symbols)
                sym = -sym;
        }

        symbolOut.write(symbols.data(), symbols.size());

        if(invPhase)
        {
            for(auto& sym : symbols)
                sym = -sym;
        }

        return;
    }
    #endif

    symbolsToBaseband();
    sendBaseband();
}

void Modulator::symbolsToBaseband()
{
    // An outer fast symbol peaks as high as one of the sync word
    const float fastGain = 3.0f * rrcGain
                         * rrc_taps_48k[rrc_taps_48k.size() / 2];

    memset(idleBuffer, 0x00, FRAME_SAMPLES * sizeof(stream_sample_t));

    for(size_t i = 0; i < symbols.size(); i++)
    {
        idleBuffer[i * 10] = symbols[i];
    }

    for(size_t i = 0; i < FRAME_SAMPLES; i++)
    {
        float elem    = static_cast< float >(idleBuffer[i]);
        elem          = rrcFilter->operator()(elem * rrcGain) - RRC_OFFSET;
        if(fastShaper != nullptr)
            elem     += fastShaper->next() * fastGain;
        #ifdef CONFIG_TX_LOW_SHELF
        elem          = lowShelf(elem);
        #endif
        #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
        elem          = pwmComp(elem);
        #endif
        if(invPhase) elem = 0.0f - elem;    // Invert signal phase
        elem          = std::min(std::max(elem, -32767.0f), 32767.0f);
        idleBuffer[i] = static_cast< int16_t >(elem);
    }
}

#ifndef BASEBAND_TO_FILE
void Modulator::sendBaseband()
{
    if(txRunning == false) return;
    if(audioPath_getStatus(outPath) != PATH_OPEN) return;

    // Transmission is ongoing, syncronise with stream end before proceeding
    outputStream_sync(outStream, true);
    idleBuffer = outputStream_getIdleBuffer(outStream);
}
#else
void Modulator::sendBaseband()
{
    FILE *outfile = fopen("/tmp/m17_output.raw", "ab");

    for(size_t i = 0; i < FRAME_SAMPLES; i++)
    {
        auto s = idleBuffer[i];
        fwrite(&s, sizeof(s), 1, outfile);
    }

    fclose(outfile);
}
#endif
